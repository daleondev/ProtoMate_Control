#include "libc/filesystem.hpp"
#include "DirectorySnapshot.hpp"
#include "storage_media.hpp"

#include "hal/drivers/factory/rtc.hpp"
#include "hal/hal.hpp"

#include <fx_api.h>
#include <tx_api.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <ranges>
#include <span>
#include <string_view>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>
#include <utility>
#include <utime.h>

#if defined(HAL_PLATFORM_STM32)
#include <reent.h>
#endif

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _write(int file, const char* buffer, int length);

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int __io_putchar(int character) __attribute__((weak));
// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int __io_getchar() __attribute__((weak));

// Opaque directory handle supplied to the controller standard library.
// NOLINTNEXTLINE(readability-identifier-naming)
struct runtime_filex_directory_stream
{
    bool allocated{};
    runtime::filex::detail::DirectorySnapshot snapshot;
    dirent entry{};
};

namespace
{
    using namespace runtime::filex;

    constexpr ULONG SECTOR_SIZE{ 512U };
    constexpr int FIRST_FILE_DESCRIPTOR{ 3 };
    constexpr mode_t READ_ONLY_PERMISSIONS{ 0444 };
    constexpr mode_t READ_WRITE_PERMISSIONS{ 0666 };
    constexpr mode_t DIRECTORY_SEARCH_PERMISSIONS{ 0111 };
    constexpr std::uint32_t FNV_OFFSET_BASIS{ 2166136261U };
    constexpr std::uint32_t FNV_PRIME{ 16777619U };
    constexpr std::uint32_t RENAME_BACKUP_ATTEMPTS{ 256U };
    constexpr std::uint32_t HEX_DIGIT_MASK{ 0xFU };
    constexpr int FAT_FIRST_YEAR{ 1980 };
    constexpr int FAT_YEAR_LIMIT{ 2108 };
    constexpr unsigned FAT_YEAR_SHIFT{ 9U }, FAT_MONTH_SHIFT{ 5U };
    constexpr unsigned FAT_HOUR_SHIFT{ 11U }, FAT_MINUTE_SHIFT{ 5U };

    // M7 owns persistent storage. The M4 still provides the Newlib
    // console and returns ENODEV for ordinary filesystem calls.
#if defined(CORE_CM4)
    constexpr bool HAS_LOCAL_STORAGE{ false };
#else
    constexpr bool HAS_LOCAL_STORAGE{ true };
#endif

    struct ResolvedPath
    {
        FX_MEDIA* media{};
        runtime::storage::Volume volume{ runtime::storage::Volume::Flash };
        char* local{}; // Borrows the caller's normalized path until the FileX call returns.
        bool virtual_root{};
        bool mount_root{};
    };

    struct FileDescriptor
    {
        FX_FILE file{};
        std::array<char, MAXIMUM_PATH> path{};
        std::uint64_t position{};
        FX_MEDIA* media{};
        bool readable{};
        bool writable{};
        bool append{};
        bool flush_on_close{};
        [[nodiscard]] bool isOpen() const noexcept { return file.fx_file_id == FX_FILE_ID; }
        [[nodiscard]] bool isOpenFor(UINT mode) const noexcept
        {
            return isOpen() && file.fx_file_open_mode == mode;
        }
    };

    // NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
    std::array<TX_MUTEX, HAS_LOCAL_STORAGE ? 1U : 0U> registry_mutex_storage{};
    std::array<FileDescriptor, HAS_LOCAL_STORAGE ? MAXIMUM_OPEN_FILES : 0U> descriptors{};
    std::array<runtime_filex_directory_stream, HAS_LOCAL_STORAGE ? MAXIMUM_OPEN_DIRECTORIES : 0U>
      directories{};
    std::array<char, HAS_LOCAL_STORAGE ? MAXIMUM_PATH : 1U> current_directory{};
    enum class InitializationState : std::uint8_t
    {
        NotAttempted,
        Ready,
        Unavailable
    };
    InitializationState filesystem_state{ InitializationState::NotAttempted };
    std::uint32_t rename_backup_sequence{};
    // NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

    class RegistryGuard
    {
      public:
        RegistryGuard() noexcept
        {
            if constexpr (!HAS_LOCAL_STORAGE) {
                m_error = ENODEV;
                return;
            }
            else {
                if (filesystem_state != InitializationState::Ready) {
                    m_error = ENODEV;
                    return;
                }
                const UINT status{ tx_mutex_get(&registry_mutex_storage[0], TX_WAIT_FOREVER) };
                m_locked = status == TX_SUCCESS;
                if (!m_locked) {
                    m_error = status == TX_WAIT_ABORTED ? EINTR : EIO;
                }
            }
        }

        RegistryGuard(const RegistryGuard&) = delete;
        RegistryGuard& operator=(const RegistryGuard&) = delete;
        RegistryGuard(RegistryGuard&&) = delete;
        RegistryGuard& operator=(RegistryGuard&&) = delete;

        ~RegistryGuard()
        {
            if constexpr (HAS_LOCAL_STORAGE) {
                if (m_locked && tx_mutex_put(&registry_mutex_storage[0]) != TX_SUCCESS) {
                    Error_Handler();
                }
            }
        }

        [[nodiscard]] explicit operator bool() const noexcept { return m_locked; }
        [[nodiscard]] auto error() const noexcept -> int { return m_error; }

      private:
        bool m_locked{};
        int m_error{};
    };

    [[nodiscard]] auto filex_errno(UINT status) noexcept -> int
    {
        switch (status) {
            case FX_SUCCESS:
                return 0;
            case FX_NOT_FOUND:
            case FX_NOT_OPEN:
            case FX_MEDIA_NOT_OPEN:
                return ENOENT;
            case FX_ALREADY_CREATED:
                return EEXIST;
            case FX_INVALID_NAME:
            case FX_INVALID_PATH:
            case FX_INVALID_OPTION:
            case FX_PTR_ERROR:
                return EINVAL;
            case FX_NOT_A_FILE:
                return EISDIR;
            case FX_NOT_DIRECTORY:
                return ENOTDIR;
            case FX_DIR_NOT_EMPTY:
                return ENOTEMPTY;
            case FX_NO_MORE_SPACE:
            case FX_NOT_ENOUGH_MEMORY:
                return ENOSPC;
            case FX_ACCESS_ERROR:
            case FX_WRITE_PROTECT:
                return EACCES;
            case FX_END_OF_FILE:
            case FX_NO_MORE_ENTRIES:
                return 0;
            case FX_NOT_IMPLEMENTED:
                return ENOTSUP;
            default:
                return EIO;
        }
    }

    auto reset_default_directory(FX_MEDIA* media) -> UINT
    {
        auto root{ std::to_array("/") };
        return fx_directory_default_set(media, root.data());
    }

    [[nodiscard]] auto flush_media_unlocked(FX_MEDIA* media) noexcept -> int
    {
        return media == nullptr ? EIO : filex_errno(fx_media_flush(media));
    }

    [[nodiscard]] auto usable() noexcept -> bool
    {
#if defined(HAL_PLATFORM_STM32)
        if (__get_IPSR() != 0U) {
            errno = EPERM;
            return false;
        }
#endif
        if (!HAS_LOCAL_STORAGE || filesystem_state != InitializationState::Ready) {
            errno = ENODEV;
            return false;
        }
        return true;
    }

    [[nodiscard]] char* copy_current_path(char* buffer, std::size_t size) noexcept
    {
        if (!usable()) {
            return nullptr;
        }
        const RegistryGuard guard{};
        if (!guard) {
            errno = guard.error();
            return nullptr;
        }
        const auto length{ std::strlen(current_directory.data()) + 1U };
        if ((buffer != nullptr || size != 0U) && size < length) {
            errno = ERANGE;
            return nullptr;
        }
        if (buffer == nullptr) {
            // getcwd(nullptr, size) transfers a malloc-owned buffer to the caller.
            // NOLINTNEXTLINE(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
            buffer = static_cast<char*>(std::malloc(size == 0U ? length : size));
            if (buffer == nullptr) {
                errno = ENOMEM;
                return nullptr;
            }
        }
        std::memcpy(buffer, current_directory.data(), length);
        return buffer;
    }

    [[nodiscard]] int expand_path(const char* path, std::span<char, MAXIMUM_PATH> output) noexcept
    {
        if (path == nullptr || *path == '\0') {
            return ENOENT;
        }
        const bool relative{ *path != '/' && *path != '\\' };
        const auto cwd_length{ relative ? std::strlen(current_directory.data()) : 0U };
        const auto prefix_length{ cwd_length + (cwd_length > 1U ? 1U : 0U) };
        const auto path_length{ std::strlen(path) };
        if (prefix_length >= output.size() || path_length >= output.size() - prefix_length) {
            return ENAMETOOLONG;
        }
        // The input may alias the output. Copy the suffix before its prefix.
        std::memmove(output.data() + prefix_length, path, path_length + 1U);
        if (relative) {
            std::memcpy(output.data(), current_directory.data(), cwd_length);
            if (cwd_length > 1U) {
                output[cwd_length] = '/';
            }
        }
        return 0;
    }

    [[nodiscard]] auto normalize_path_unlocked(const char* path,
                                               std::span<char, MAXIMUM_PATH> output) noexcept -> int
    {
        if (const int error{ expand_path(path, output) }; error != 0) {
            return error;
        }
        // Consume an absolute path in place. Normalized components never
        // extend past the source cursor, including when removing dot segments.
        output[0] = '/';
        std::size_t length{ 1U };
        const char* cursor{ output.data() };
        while (*cursor != '\0') {
            while (*cursor == '/' || *cursor == '\\') {
                ++cursor;
            }
            const char* const start{ cursor };
            while (*cursor != '\0' && *cursor != '/' && *cursor != '\\') {
                ++cursor;
            }
            const std::string_view component{ start, cursor };
            if (component.empty() || component == ".") {
                continue;
            }
            if (component == "..") {
                if (length == 1U) {
                    return EACCES;
                }
                const std::string_view normalized{ output.data(), length };
                length = std::max<std::size_t>(1, normalized.rfind('/'));
                continue;
            }
            if (length > 1U) {
                output[length++] = '/';
            }
            std::memmove(output.data() + length, component.data(), component.size());
            length += component.size();
        }
        output[length] = '\0';
        return 0;
    }

    [[nodiscard]] constexpr auto fold_ascii_case(char character) noexcept -> unsigned char
    {
        const auto value{ static_cast<unsigned char>(character) };
        return value >= static_cast<unsigned char>('a') && value <= static_cast<unsigned char>('z')
                 ? static_cast<unsigned char>(value - static_cast<unsigned char>('a') +
                                              static_cast<unsigned char>('A'))
                 : value;
    }

    [[nodiscard]] auto path_has_prefix(const char* path,
                                       const char* prefix,
                                       bool include_descendants) noexcept -> bool
    {
        const std::size_t prefix_length{ std::strlen(prefix) };
        for (std::size_t index{}; index < prefix_length; ++index) {
            if (fold_ascii_case(path[index]) != fold_ascii_case(prefix[index])) {
                return false;
            }
        }
        return path[prefix_length] == '\0' || (include_descendants && path[prefix_length] == '/');
    }

    [[nodiscard]] auto paths_equal(const char* first, const char* second) noexcept -> bool
    {
        return path_has_prefix(first, second, false);
    }

    [[nodiscard]] constexpr auto mount_name(runtime::storage::Volume volume) noexcept -> const char*
    {
        return volume == runtime::storage::Volume::Flash ? "/flash" : "/sd";
    }

    [[nodiscard]] auto resolve_normalized_path(char* normalized, ResolvedPath& result) noexcept -> int
    {
        result = {};
        if (std::strcmp(normalized, "/") == 0) {
            result.virtual_root = true;
            result.local = normalized;
            return 0;
        }

        for (const runtime::storage::Volume volume :
             { runtime::storage::Volume::Flash, runtime::storage::Volume::Sd }) {
            const char* const prefix{ mount_name(volume) };
            if (!path_has_prefix(normalized, prefix, true)) {
                continue;
            }
            if (!runtime::storage::mounted(volume)) {
                return ENODEV;
            }
            result.media = runtime::storage::media(volume);
            result.volume = volume;
            const std::size_t prefix_length{ std::strlen(prefix) };
            result.mount_root = normalized[prefix_length] == '\0';
            // FileX accepts a writable pointer even though these path arguments are read-only.
            static auto root{ std::to_array("/") };
            result.local = result.mount_root ? root.data() : normalized + prefix_length;
            return 0;
        }
        return ENOENT;
    }

    [[nodiscard]] auto resolve_path_unlocked(const char* path,
                                             std::span<char, MAXIMUM_PATH> normalized,
                                             ResolvedPath& result) noexcept -> int
    {
        const int error{ normalize_path_unlocked(path, normalized) };
        return error == 0 ? resolve_normalized_path(normalized.data(), result) : error;
    }

    enum class PathSpelling : std::uint8_t
    {
        Stored,
        RequestedLeaf
    };

    auto copy_canonical_path(const ResolvedPath& resolved,
                             std::span<char, MAXIMUM_PATH> output,
                             bool allow_missing,
                             PathSpelling spelling) noexcept -> int
    {
        const std::string_view mount{ resolved.virtual_root ? "/" : mount_name(resolved.volume) };
        std::memcpy(output.data(), mount.data(), mount.size() + 1U);
        // Both the virtual root and a volume root have the local path "/".
        if (std::strcmp(resolved.local, "/") == 0) {
            return 0;
        }

        // Resolve each prefix through FileX. An 8.3 alias may expand in any parent directory.
        std::size_t length{ mount.size() };
        for (char* component{ resolved.local + 1 }; component != nullptr;) {
            char* next{ std::strchr(component, '/') };
            if (next != nullptr) {
                *next = '\0';
            }
            if (length + 1U >= output.size()) {
                return ENAMETOOLONG;
            }
            output[length++] = '/';
            const UINT status{ fx_directory_long_name_get_extended(
              resolved.media,
              resolved.local,
              output.data() + length,
              static_cast<UINT>(output.size() - length)) };
            // A case-only rename must retain the spelling requested by the caller.
            if (status == FX_SUCCESS && spelling == PathSpelling::RequestedLeaf && next == nullptr &&
                paths_equal(output.data() + length, component)) {
                std::memcpy(output.data() + length, component, std::strlen(component) + 1U);
            }
            if (next != nullptr) {
                *next = '/';
            }
            if (status == FX_NOT_FOUND && allow_missing) {
                const auto remaining{ std::strlen(component) };
                if (remaining >= output.size() - length) {
                    return ENAMETOOLONG;
                }
                std::memcpy(output.data() + length, component, remaining + 1U);
                return 0;
            }
            if (status != FX_SUCCESS) {
                return status == FX_BUFFER_ERROR ? ENAMETOOLONG : filex_errno(status);
            }
            length += std::strlen(output.data() + length);
            component = next != nullptr ? next + 1 : nullptr;
        }
        return 0;
    }

    // The descriptor registry and current directory use the same path for a FAT
    // entry whether it was named by its long filename or its 8.3 alias.
    auto resolve_tracked_path_unlocked(const char* path,
                                       std::span<char, MAXIMUM_PATH> output,
                                       ResolvedPath& resolved,
                                       PathSpelling spelling = PathSpelling::Stored,
                                       bool allow_missing = true) noexcept -> int
    {
        std::array<char, MAXIMUM_PATH> normalized{};
        if (const int error{ resolve_path_unlocked(path, normalized, resolved) }; error != 0) {
            return error;
        }
        const int error{ copy_canonical_path(resolved, output, allow_missing, spelling) };
        // A mount root already points to the fixed "/" string. Other local paths
        // start at the same mount offset in the caller's canonical buffer.
        if (!resolved.mount_root) {
            resolved.local = output.data() + (resolved.local - normalized.data());
        }
        return error;
    }

    [[nodiscard]] auto migrated_path_length(const char* path,
                                            const char* old_prefix,
                                            const char* new_prefix,
                                            bool include_descendants) noexcept -> std::size_t
    {
        if (!path_has_prefix(path, old_prefix, include_descendants)) {
            return std::strlen(path);
        }
        return std::strlen(new_prefix) + std::strlen(path + std::strlen(old_prefix));
    }

    template<std::size_t Size>
    auto migrate_path(std::array<char, Size>& path,
                      const char* old_prefix,
                      const char* new_prefix,
                      bool include_descendants) noexcept -> void
    {
        if (!path_has_prefix(path.data(), old_prefix, include_descendants)) {
            return;
        }
        const std::size_t old_length{ std::strlen(old_prefix) };
        const std::size_t new_length{ std::strlen(new_prefix) };
        const char* const suffix{ path.data() + old_length };
        const std::size_t suffix_length{ std::strlen(suffix) };
        std::memmove(path.data() + new_length, suffix, suffix_length + 1U);
        std::memcpy(path.data(), new_prefix, new_length);
    }

    [[nodiscard]] auto information_unlocked(const ResolvedPath& resolved, EntryInformation& result) noexcept
      -> int
    {
        if (resolved.virtual_root || resolved.mount_root) {
            result = EntryInformation{ .attributes = FX_DIRECTORY };
            return 0;
        }

        UINT attributes{};
        ULONG size{};
        UINT year{};
        UINT month{};
        UINT day{};
        UINT hour{};
        UINT minute{};
        UINT second{};
        const UINT status{ fx_directory_information_get(
          resolved.media, resolved.local, &attributes, &size, &year, &month, &day, &hour, &minute, &second) };
        if (status != FX_SUCCESS) {
            return filex_errno(status);
        }
        result = EntryInformation{
            .size = size,
            .attributes = attributes,
            .year = static_cast<std::uint16_t>(year),
            .month = static_cast<std::uint8_t>(month),
            .day = static_cast<std::uint8_t>(day),
            .hour = static_cast<std::uint8_t>(hour),
            .minute = static_cast<std::uint8_t>(minute),
            .second = static_cast<std::uint8_t>(second),
        };
        return 0;
    }

    [[nodiscard]] auto information_unlocked(const char* path, EntryInformation& result) noexcept -> int
    {
        std::array<char, MAXIMUM_PATH> normalized{};
        ResolvedPath resolved{};
        const int error{ resolve_path_unlocked(path, normalized, resolved) };
        return error != 0 ? error : information_unlocked(resolved, result);
    }

    [[nodiscard]] auto rename_entry_unlocked(bool directory, char* old_path, char* new_path) noexcept -> int
    {
        ResolvedPath old_resolved{};
        ResolvedPath new_resolved{};
        int error{ resolve_normalized_path(old_path, old_resolved) };
        if (error == 0) {
            error = resolve_normalized_path(new_path, new_resolved);
        }
        if (error != 0) {
            return error;
        }
        if (old_resolved.media != new_resolved.media) {
            return EXDEV;
        }
        const UINT status{ directory
                             ? fx_directory_rename(old_resolved.media, old_resolved.local, new_resolved.local)
                             : fx_file_rename(old_resolved.media, old_resolved.local, new_resolved.local) };
        return filex_errno(status);
    }

    [[nodiscard]] auto delete_entry_unlocked(bool directory, char* path) noexcept -> int
    {
        ResolvedPath resolved{};
        const int error{ resolve_normalized_path(path, resolved) };
        if (error != 0) {
            return error;
        }
        return filex_errno(directory ? fx_directory_delete(resolved.media, resolved.local)
                                     : fx_file_delete(resolved.media, resolved.local));
    }

    [[nodiscard]] auto visit_directory_unlocked(ResolvedPath& resolved, EntryVisitor visit) noexcept -> int
    {
        if (resolved.virtual_root) {
            for (const auto volume : { runtime::storage::Volume::Flash, runtime::storage::Volume::Sd }) {
                if (runtime::storage::mounted(volume)) {
                    const std::string_view mount{ mount_name(volume) };
                    if (const int error{ visit(mount.substr(1), 0U, true) }; error != 0) {
                        return error;
                    }
                }
            }
            return 0;
        }
        UINT status{ fx_directory_default_set(resolved.media, resolved.local) };
        int error{ filex_errno(status) };
        if (error == 0) {
            std::array<char, MAXIMUM_PATH> name{};
            UINT attributes{};
            ULONG size{};
            auto find{ fx_directory_first_full_entry_find };
            for (;;) {
                status = find(resolved.media,
                              name.data(),
                              &attributes,
                              &size,
                              nullptr,
                              nullptr,
                              nullptr,
                              nullptr,
                              nullptr,
                              nullptr);
                if (status != FX_SUCCESS) {
                    error = filex_errno(status);
                    break;
                }
                std::string_view entry{ name.data() };
                if (entry != "." && entry != ".." && (attributes & FX_VOLUME) == 0U) {
                    error = visit(entry, size, (attributes & FX_DIRECTORY) != 0U);
                    if (error != 0) {
                        break;
                    }
                }
                find = fx_directory_next_full_entry_find;
            }
        }
        const int reset_error{ filex_errno(reset_default_directory(resolved.media)) };
        return error != 0 ? error : reset_error;
    }

    [[nodiscard]] auto require_empty_directory_unlocked(char* path) noexcept -> int
    {
        ResolvedPath resolved{};
        const int error{ resolve_normalized_path(path, resolved) };
        if (error != 0) {
            return error;
        }
        return visit_directory_unlocked(
          resolved, [](std::string_view, std::uint64_t, bool) noexcept { return ENOTEMPTY; });
    }

    [[nodiscard]] auto find_rename_backup_unlocked(runtime::storage::Volume volume,
                                                   std::span<char, MAXIMUM_PATH> output) noexcept -> int
    {
        constexpr std::array<char, 16U> hexadecimal{ '0', '1', '2', '3', '4', '5', '6', '7',
                                                     '8', '9', 'A', 'B', 'C', 'D', 'E', 'F' };
        constexpr std::size_t digit_count{ 5U };
        constexpr std::uint32_t sequence_mask{ 0xF'FFFFU };

        // FileX has no replace-existing rename operation. Reserve a short
        // root entry so the old destination can be restored if the source
        // rename fails. The registry mutex serializes candidate allocation.
        for (std::uint32_t attempt{}; attempt < RENAME_BACKUP_ATTEMPTS; ++attempt) {
            const char* const prefix{ mount_name(volume) };
            const std::size_t prefix_length{ std::strlen(prefix) };
            constexpr std::string_view backup_suffix{ "/FXR00000.TMP" };
            static_assert((backup_suffix.size() + 1U) + sizeof("/flash") <= MAXIMUM_PATH);
            std::memcpy(output.data(), prefix, prefix_length);
            std::memcpy(output.data() + prefix_length, backup_suffix.data(), (backup_suffix.size() + 1U));
            const std::size_t digit_offset{ prefix_length + 4U };
            const std::uint32_t sequence{ rename_backup_sequence++ & sequence_mask };
            for (std::size_t digit{}; digit < digit_count; ++digit) {
                const std::size_t shift{ (digit_count - digit - 1U) * 4U };
                output[digit_offset + digit] = hexadecimal[(sequence >> shift) & HEX_DIGIT_MASK];
            }

            ResolvedPath resolved{};
            EntryInformation information{};
            int error{ resolve_normalized_path(output.data(), resolved) };
            if (error == 0) {
                error = information_unlocked(resolved, information);
            }
            if (error == ENOENT) {
                return 0;
            }
            if (error != 0) {
                return error;
            }
        }
        return ENOSPC;
    }

    [[nodiscard]] auto switch_mode(FileDescriptor& descriptor, UINT requested_mode) noexcept -> int
    {
        if (descriptor.isOpenFor(requested_mode)) {
            return 0;
        }
        if (descriptor.isOpen()) {
            const UINT close_status{ fx_file_close(&descriptor.file) };
            if (close_status != FX_SUCCESS) {
                return filex_errno(close_status);
            }
        }
        std::memset(&descriptor.file, 0, sizeof(descriptor.file));
        ResolvedPath resolved{};
        const int resolve_error{ resolve_normalized_path(descriptor.path.data(), resolved) };
        if (resolve_error != 0 || resolved.virtual_root || resolved.mount_root) {
            return resolve_error != 0 ? resolve_error : EISDIR;
        }
        if (requested_mode == FX_OPEN_FOR_READ &&
            std::ranges::any_of(descriptors, [&](const auto& candidate) {
            return candidate.isOpenFor(FX_OPEN_FOR_WRITE) &&
                   paths_equal(candidate.path.data(), descriptor.path.data());
        })) {
            // FileX opens from the cached directory entry, which can still
            // describe the file before another handle's completed writes.
            // Publish that writer's size and cluster chain before opening a
            // new reader; changing stat alone would leave reads at stale EOF.
            const int flush_error{ flush_media_unlocked(resolved.media) };
            if (flush_error != 0) {
                return flush_error;
            }
        }
        const UINT open_status{ // Forward through the Newlib variadic open ABI.
                                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
                                fx_file_open(resolved.media, &descriptor.file, resolved.local, requested_mode)
        };
        if (open_status != FX_SUCCESS) {
            return filex_errno(open_status);
        }
        const UINT seek_status{ fx_file_extended_seek(&descriptor.file, descriptor.position) };
        return filex_errno(seek_status);
    }

    [[nodiscard]] auto extend_with_zeroes(FX_FILE& file, std::uint64_t size) noexcept -> int
    {
        // FileX clamps seeks to EOF and does not provide sparse files. Keep
        // the POSIX offset separately and materialize a gap only on a write.
        if (size <= file.fx_file_current_file_size) {
            return 0;
        }
        int error{ filex_errno(fx_file_extended_seek(&file, file.fx_file_current_file_size)) };
        static constexpr std::array<std::byte, SECTOR_SIZE> zeroes{};
        while (error == 0 && file.fx_file_current_file_size < size) {
            const ULONG chunk{ static_cast<ULONG>(
              std::min<std::uint64_t>(size - file.fx_file_current_file_size, zeroes.size())) };
            // FileX only reads the write buffer; its API predates const-correctness.
            // NOLINTBEGIN(cppcoreguidelines-pro-type-const-cast)
            error = filex_errno(fx_file_write(&file, const_cast<std::byte*>(zeroes.data()), chunk));
            // NOLINTEND(cppcoreguidelines-pro-type-const-cast)
        }
        return error;
    }

    [[nodiscard]] auto descriptor_for(int file) noexcept -> FileDescriptor*
    {
        if (file < FIRST_FILE_DESCRIPTOR) {
            errno = EBADF;
            return nullptr;
        }
        const int index{ file - FIRST_FILE_DESCRIPTOR };
        if (std::cmp_greater_equal(index, descriptors.size()) || descriptors[index].media == nullptr) {
            errno = EBADF;
            return nullptr;
        }
        return &descriptors[index];
    }

    [[nodiscard]] auto directory_for(DIR* stream) noexcept -> runtime_filex_directory_stream*
    {
        if (stream == nullptr || directories.empty()) {
            return nullptr;
        }
        // Validate adapter-owned handle bounds before dereferencing.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto address{ reinterpret_cast<std::uintptr_t>(stream) };
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto base{ reinterpret_cast<std::uintptr_t>(directories.data()) };
        const std::size_t bytes{ directories.size() * sizeof(runtime_filex_directory_stream) };
        if (address < base || address >= base + bytes ||
            ((address - base) % sizeof(runtime_filex_directory_stream)) != 0U) {
            return nullptr;
        }
        auto& candidate{ directories[(address - base) / sizeof(runtime_filex_directory_stream)] };
        return candidate.allocated ? &candidate : nullptr;
    }

    auto fill_stat(const char* path, const EntryInformation& information, struct stat* value) noexcept -> void
    {
        std::memset(value, 0, sizeof(*value));
        const bool directory{ (information.attributes & FX_DIRECTORY) != 0U };
        value->st_mode =
          ((directory ? S_IFDIR : S_IFREG) |
           ((information.attributes & FX_READ_ONLY) != 0U ? READ_ONLY_PERMISSIONS : READ_WRITE_PERMISSIONS) |
           (directory ? DIRECTORY_SEARCH_PERMISSIONS : 0));
        value->st_nlink = 1;
        std::uint32_t inode{ FNV_OFFSET_BASIS };
        for (const auto* cursor{ path }; *cursor != '\0'; ++cursor) {
            inode = (inode ^ fold_ascii_case(*cursor)) * FNV_PRIME;
        }
        value->st_ino = inode;
        value->st_size = static_cast<off_t>(information.size);
        value->st_blksize = static_cast<blksize_t>(SECTOR_SIZE);
        value->st_blocks = static_cast<blkcnt_t>((information.size + SECTOR_SIZE - 1U) / SECTOR_SIZE);
        using namespace std::chrono;
        const year_month_day date{ year{ information.year },
                                   month{ information.month },
                                   day{ information.day } };
        if (date.ok()) {
            const sys_seconds timestamp{ sys_days{ date } + hours{ information.hour } +
                                         minutes{ information.minute } + seconds{ information.second } };
            value->st_mtime = static_cast<time_t>(timestamp.time_since_epoch().count());
            value->st_atime = value->st_mtime;
            value->st_ctime = value->st_mtime;
        }
    }

    [[maybe_unused]] void initialize_filex_clock() noexcept
    {
        try {
            const auto rtc{ hal::rtc::create() };
            if (!rtc) {
                return;
            }
            const auto timestamp{ rtc->getTime() };
            if (!timestamp || timestamp->seconds_since_epoch < 0) {
                return;
            }
            using namespace std::chrono;
            const sys_seconds point{ seconds{ timestamp->seconds_since_epoch } };
            const sys_days date{ floor<days>(point) };
            const year_month_day calendar{ date };
            const hh_mm_ss time{ point - date };
            const int year_value{ std::clamp(static_cast<int>(calendar.year()), 1980, 2107) };
            static_cast<void>(fx_system_date_set(static_cast<UINT>(year_value),
                                                 static_cast<UINT>(static_cast<unsigned>(calendar.month())),
                                                 static_cast<UINT>(static_cast<unsigned>(calendar.day()))));
            static_cast<void>(fx_system_time_set(static_cast<UINT>(time.hours().count()),
                                                 static_cast<UINT>(time.minutes().count()),
                                                 static_cast<UINT>(time.seconds().count() & ~1LL)));
        } catch (...) {
            return;
        }
    }
    auto read_console(char* buffer, int length) -> int
    {
        if (length == 0) {
            return 0;
        }
        if (__io_getchar == nullptr) {
            errno = ENOSYS;
            return -1;
        }
        for (int index{}; index < length; ++index) {
            const int character{ __io_getchar() };
            if (character < 0) {
                errno = EIO;
                return index == 0 ? -1 : index;
            }
            buffer[index] = static_cast<char>(character);
            if (character == '\n') {
                return index + 1;
            }
        }
        return length;
    }

    auto write_console(const char* buffer, int length) -> int
    {
        if (length == 0) {
            return 0;
        }
        if (__io_putchar == nullptr) {
            errno = ENOSYS;
            return -1;
        }
        for (int index{}; index < length; ++index) {
            if (__io_putchar(static_cast<unsigned char>(buffer[index])) < 0) {
                errno = EIO;
                return index == 0 ? -1 : index;
            }
        }
        return length;
    }

    void reset_descriptor(FileDescriptor& descriptor)
    {
        if (descriptor.isOpen()) {
            static_cast<void>(fx_file_close(&descriptor.file));
        }
        descriptor = {};
    }

    enum class ExistingDestination : std::uint8_t
    {
        Keep,
        Replace
    };

    struct RenameOperation
    {
        std::array<char, MAXIMUM_PATH> old_name{}, new_name{};
        ResolvedPath old_resolved{}, new_resolved{};
        bool directory{}, spelling_changed{}, same_destination{}, destination_exists{},
          destination_directory{};

        int prepare(const char* old_path, const char* new_path)
        {
            int error{ resolve_tracked_path_unlocked(
              old_path, old_name, old_resolved, PathSpelling::RequestedLeaf) };
            if (error != 0) {
                return error;
            }
            error =
              resolve_tracked_path_unlocked(new_path, new_name, new_resolved, PathSpelling::RequestedLeaf);
            if (error != 0) {
                return error;
            }
            EntryInformation info{};
            error = information_unlocked(old_resolved, info);
            if (error != 0) {
                return error;
            }
            if (old_resolved.virtual_root || old_resolved.mount_root || new_resolved.virtual_root ||
                new_resolved.mount_root) {
                return EBUSY;
            }
            if (old_resolved.media != new_resolved.media) {
                return EXDEV;
            }
            directory = (info.attributes & FX_DIRECTORY) != 0U;
            spelling_changed = std::strcmp(old_name.data(), new_name.data()) != 0;
            same_destination = paths_equal(old_name.data(), new_name.data());
            // FileX otherwise permits orphaning a directory by moving it below itself.
            if (directory && !same_destination && path_has_prefix(new_name.data(), old_name.data(), true)) {
                return EINVAL;
            }
            return validateMigratedPaths();
        }

        int validateMigratedPaths() const
        {
            const auto too_long{ [this](const auto& path) {
                return migrated_path_length(path.data(), old_name.data(), new_name.data(), directory) >=
                       MAXIMUM_PATH;
            } };
            for (const auto& descriptor : descriptors) {
                if (descriptor.media != nullptr && too_long(descriptor.path)) {
                    return ENAMETOOLONG;
                }
            }
            if (!directory) {
                return 0;
            }
            if (too_long(current_directory)) {
                return ENAMETOOLONG;
            }
            return 0;
        }

        int inspectDestination(ExistingDestination existing)
        {
            if (!spelling_changed) {
                return existing == ExistingDestination::Keep ? EEXIST : 0;
            }
            EntryInformation info{};
            const int error{ information_unlocked(new_resolved, info) };
            if (error == ENOENT) {
                return 0;
            }
            if (error != 0) {
                return error;
            }
            if (existing == ExistingDestination::Keep) {
                return EEXIST;
            }
            destination_exists = true;
            destination_directory = (info.attributes & FX_DIRECTORY) != 0U;
            if (directory != destination_directory) {
                return directory ? ENOTDIR : EISDIR;
            }
            if (same_destination) {
                return 0;
            }
            // FileX has no anonymous handles to preserve a replaced destination.
            const bool cwd_in_destination{ directory &&
                                           path_has_prefix(current_directory.data(), new_name.data(), true) };
            const bool open_destination{ std::ranges::any_of(descriptors, [this](const auto& descriptor) {
                return descriptor.media != nullptr &&
                       path_has_prefix(descriptor.path.data(), new_name.data(), destination_directory);
            }) };
            if (cwd_in_destination || open_destination) {
                return EBUSY;
            }
            return destination_directory ? require_empty_directory_unlocked(new_name.data()) : 0;
        }

        int flushSource() const
        {
            if (!spelling_changed) {
                return 0;
            }
            const bool open{ std::ranges::any_of(descriptors, [this](const auto& descriptor) {
                return descriptor.isOpen() &&
                       path_has_prefix(descriptor.path.data(), old_name.data(), directory);
            }) };
            // Publish modified size/cluster metadata before FileX copies it during rename.
            return open ? flush_media_unlocked(old_resolved.media) : 0;
        }

        void migrateHandles() const
        {
            for (auto& descriptor : descriptors) {
                if (descriptor.media != nullptr) {
                    migrate_path(descriptor.path, old_name.data(), new_name.data(), directory);
                }
            }
            if (!directory) {
                return;
            }
            migrate_path(current_directory, old_name.data(), new_name.data(), true);
        }

        [[gnu::noinline]] int commitWithBackup()
        {
            std::array<char, MAXIMUM_PATH> backup{};
            int error{ find_rename_backup_unlocked(old_resolved.volume, backup) };
            if (error != 0) {
                return error;
            }
            error = rename_entry_unlocked(destination_directory, new_name.data(), backup.data());
            if (error != 0) {
                return error;
            }
            if (spelling_changed) {
                error = rename_entry_unlocked(directory, old_name.data(), new_name.data());
                if (error != 0) {
                    // Preserve the original destination if the source move fails.
                    const int restore_error{ rename_entry_unlocked(
                      destination_directory, backup.data(), new_name.data()) };
                    return restore_error != 0 ? restore_error : error;
                }
            }
            const int cleanup_error{ delete_entry_unlocked(destination_directory, backup.data()) };
            if (spelling_changed) {
                migrateHandles();
            }
            if (cleanup_error != 0) {
                return cleanup_error;
            }
            return spelling_changed ? flush_media_unlocked(old_resolved.media) : 0;
        }

        int commit()
        {
            if (destination_exists && !same_destination) {
                return commitWithBackup();
            }
            if (spelling_changed) {
                const int error{ rename_entry_unlocked(directory, old_name.data(), new_name.data()) };
                if (error != 0) {
                    return error;
                }
                migrateHandles();
                return flush_media_unlocked(old_resolved.media);
            }
            return 0;
        }

        int execute(const char* old_path, const char* new_path, ExistingDestination existing)
        {
            int error{ prepare(old_path, new_path) };
            if (error != 0) {
                return error;
            }
            error = inspectDestination(existing);
            if (error != 0) {
                return error;
            }
            error = flushSource();
            return error != 0 ? error : commit();
        }
    };

    int rename_path(const char* from, const char* to, ExistingDestination existing)
    {
        if (!usable()) {
            return errno;
        }
        const RegistryGuard guard{};
        if (!guard) {
            return guard.error();
        }
        RenameOperation operation{};
        return operation.execute(from, to, existing);
    }

    auto canonical_path(const char* path, std::span<char, MAXIMUM_PATH> output, bool allow_missing) noexcept
      -> int
    {
        if (!usable()) {
            return errno;
        }
        const RegistryGuard guard{};
        if (!guard) {
            return guard.error();
        }
        ResolvedPath resolved{};
        return resolve_tracked_path_unlocked(path, output, resolved, PathSpelling::Stored, allow_missing);
    }

}

namespace runtime::filex
{
    auto initialized() noexcept -> bool { return filesystem_state == InitializationState::Ready; }

    auto weakly_canonical_path(const char* path, std::span<char, MAXIMUM_PATH> output) noexcept -> int
    {
        return canonical_path(path, output, true);
    }

    auto information(const char* path, EntryInformation& result) noexcept -> int
    {
        if (!usable()) {
            return errno;
        }
        const RegistryGuard guard{};
        return guard ? information_unlocked(path, result) : guard.error();
    }

    auto available_space(std::uint64_t& bytes) noexcept -> int { return available_space("/flash", bytes); }

    auto current_path(std::span<char, MAXIMUM_PATH> output) noexcept -> int
    {
        // A valid nonempty fixed-extent span supplies its own buffer. Only
        // getcwd(nullptr, size) takes the allocating path in copy_current_path.
        // NOLINTNEXTLINE(clang-analyzer-unix.Malloc)
        return copy_current_path(output.data(), output.size()) != nullptr ? 0 : errno;
    }

    auto set_current_path(const char* path) noexcept -> int
    {
        if (!usable()) {
            return errno;
        }
        const RegistryGuard guard{};
        if (!guard) {
            return guard.error();
        }
        std::array<char, MAXIMUM_PATH> normalized{};
        EntryInformation info{};
        ResolvedPath resolved{};
        int error{ resolve_tracked_path_unlocked(path, normalized, resolved) };
        if (error == 0) {
            error = information_unlocked(resolved, info);
        }
        if (error == 0 && (info.attributes & FX_DIRECTORY) == 0U) {
            error = ENOTDIR;
        }
        if (error == 0) {
            std::memcpy(current_directory.data(), normalized.data(), std::strlen(normalized.data()) + 1U);
        }
        return error;
    }
}

namespace runtime::filesystem
{
    auto normalize_path(const char* path, std::span<char, MAXIMUM_PATH> output) noexcept -> int
    {
        if (!usable()) {
            return errno;
        }
        const RegistryGuard guard{};
        return guard ? normalize_path_unlocked(path, output) : guard.error();
    }

    auto visit_directory(const char* path, EntryVisitor visit) noexcept -> int
    {
        if (!usable()) {
            return errno;
        }
        const RegistryGuard guard{};
        if (!guard) {
            return guard.error();
        }
        ResolvedPath resolved{};
        std::array<char, MAXIMUM_PATH> normalized{};
        const int error{ resolve_path_unlocked(path, normalized, resolved) };
        return error != 0 ? error : visit_directory_unlocked(resolved, visit);
    }

    auto rename_if_absent(const char* from, const char* to) noexcept -> int
    {
        return rename_path(from, to, ExistingDestination::Keep);
    }

    auto available_space(const char* path, std::uint64_t& bytes, std::uint64_t* allocation_unit) noexcept
      -> int
    {
        if (!usable()) {
            return errno;
        }
        const RegistryGuard guard{};
        ULONG64 available{};
        if (!guard) {
            bytes = 0U;
            return guard.error();
        }
        std::array<char, MAXIMUM_PATH> normalized{};
        ResolvedPath resolved{};
        const int resolve_error{ resolve_path_unlocked(path, normalized, resolved) };
        if (resolve_error != 0 || resolved.virtual_root) {
            bytes = 0U;
            return resolve_error != 0 ? resolve_error : EINVAL;
        }
        const UINT status{ fx_media_extended_space_available(resolved.media, &available) };
        if (allocation_unit != nullptr && status == FX_SUCCESS) {
            *allocation_unit = static_cast<std::uint64_t>(resolved.media->fx_media_bytes_per_sector) *
                               resolved.media->fx_media_sectors_per_cluster;
        }
        bytes = available;
        return filex_errno(status);
    }
}

extern "C" void runtime_filex_initialize()
{
    static auto registry_name{ std::to_array("FileX descriptor registry") };
    if (filesystem_state != InitializationState::NotAttempted) {
        return;
    }
    if constexpr (HAS_LOCAL_STORAGE) {
        fx_system_initialize();
        initialize_filex_clock();
        if (tx_mutex_create(&registry_mutex_storage[0], registry_name.data(), TX_INHERIT) != TX_SUCCESS) {
            Error_Handler();
        }
        if (runtime::storage::initialize()) {
            const char* const initial_directory{ runtime::storage::mounted(runtime::storage::Volume::Flash)
                                                   ? "/flash"
                                                   : "/sd" };
            std::memcpy(current_directory.data(), initial_directory, std::strlen(initial_directory) + 1U);
            filesystem_state = InitializationState::Ready;
            return;
        }
    }
    filesystem_state = InitializationState::Unavailable;
#if RUNTIME_STORAGE_REQUIRED
    hal::panic("Persistent storage required but no volume is available");
#else
    constexpr std::string_view warning{ "[storage] unavailable; file access disabled\n" };
    // Console descriptors bypass the filesystem guard. Reporting failure
    // is best effort and must not make optional storage fatal.
    static_cast<void>(_write(STDERR_FILENO, warning.data(), static_cast<int>(warning.size())));
#endif
}

#if defined(HAL_PLATFORM_STM32) || defined(HAL_PLATFORM_LINUX)
// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _open(const char* path, int flags, ...)
{
    if ((flags & O_ACCMODE) != O_RDONLY && (flags & O_ACCMODE) != O_WRONLY && (flags & O_ACCMODE) != O_RDWR) {
        errno = EINVAL;
        return -1;
    }
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    std::array<char, MAXIMUM_PATH> normalized{};
    ResolvedPath resolved{};
    int error{ resolve_tracked_path_unlocked(path, normalized, resolved) };
    if (error != 0) {
        errno = error;
        return -1;
    }
    if (resolved.virtual_root || resolved.mount_root) {
        errno = EISDIR;
        return -1;
    }

    auto* slot{ std::ranges::find_if(descriptors,
                                     [](const auto& descriptor) { return descriptor.media == nullptr; }) };
    if (slot == descriptors.end()) {
        errno = EMFILE;
        return -1;
    }

    EntryInformation info{};
    const int info_error{ information_unlocked(resolved, info) };
    if (info_error != 0 && info_error != ENOENT) {
        errno = info_error;
        return -1;
    }
    const bool exists{ info_error == 0 };
    if (exists && (info.attributes & FX_DIRECTORY) != 0U) {
        errno = EISDIR;
        return -1;
    }
    if (!exists && (flags & O_CREAT) == 0) {
        errno = info_error;
        return -1;
    }
    if (exists && (flags & O_CREAT) != 0 && (flags & O_EXCL) != 0) {
        errno = EEXIST;
        return -1;
    }
    if (!exists) {
        const UINT create_status{ fx_file_create(resolved.media, resolved.local) };
        if (create_status != FX_SUCCESS) {
            errno = filex_errno(create_status);
            return -1;
        }
        info = {};
    }

    *slot = FileDescriptor{};
    slot->media = resolved.media;
    slot->readable = (flags & O_ACCMODE) != O_WRONLY;
    slot->writable = (flags & O_ACCMODE) != O_RDONLY;
    slot->append = (flags & O_APPEND) != 0;
    slot->flush_on_close = !exists || slot->writable;
    std::memcpy(slot->path.data(), normalized.data(), std::strlen(normalized.data()) + 1U);
    slot->position = slot->append ? info.size : 0U;
    error = switch_mode(*slot, slot->writable ? FX_OPEN_FOR_WRITE : FX_OPEN_FOR_READ);
    if (error == 0 && slot->writable && (flags & O_TRUNC) != 0) {
        error = filex_errno(fx_file_extended_truncate_release(&slot->file, 0U));
        slot->position = 0U;
    }
    if (error != 0) {
        reset_descriptor(*slot);
        errno = error;
        return -1;
    }
    return FIRST_FILE_DESCRIPTOR + static_cast<int>(slot - descriptors.begin());
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _close(int file)
{
    if (file >= 0 && file <= 2) {
        return 0;
    }
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    FileDescriptor* const descriptor{ descriptor_for(file) };
    if (descriptor == nullptr) {
        return -1;
    }
    const bool flush_on_close{ descriptor->flush_on_close };
    FX_MEDIA* const media{ descriptor->media };
    const UINT status{ descriptor->isOpen() ? fx_file_close(&descriptor->file) : FX_SUCCESS };
    int error{ filex_errno(status) };
    if (error == 0 && flush_on_close) {
        // FileX file close updates directory metadata in its RAM cache, but it
        // does not make that cache durable. Flush before releasing the POSIX
        // descriptor so fclose/ofstream::close survives an immediate reset.
        error = flush_media_unlocked(media);
    }
    *descriptor = FileDescriptor{};
    if (error != 0) {
        errno = error;
        return -1;
    }
    return 0;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _read(int file, char* buffer, int length)
{
    if (length < 0 || (buffer == nullptr && length != 0)) {
        errno = length < 0 ? EINVAL : EFAULT;
        return -1;
    }
    if (file == STDIN_FILENO) {
        return read_console(buffer, length);
    }
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    FileDescriptor* const descriptor{ descriptor_for(file) };
    if (descriptor == nullptr || !descriptor->readable) {
        errno = descriptor == nullptr ? errno : EBADF;
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    int mode_error{ switch_mode(*descriptor, FX_OPEN_FOR_READ) };
    if (mode_error == 0 && descriptor->position >= descriptor->file.fx_file_current_file_size) {
        // Reading EOF must not replace a seek beyond EOF with FileX's
        // clamped physical offset.
        return 0;
    }
    if (mode_error == 0) {
        mode_error = filex_errno(fx_file_extended_seek(&descriptor->file, descriptor->position));
    }
    if (mode_error != 0) {
        errno = mode_error;
        return -1;
    }
    ULONG actual{};
    const UINT status{ fx_file_read(&descriptor->file, buffer, static_cast<ULONG>(length), &actual) };
    descriptor->position = descriptor->file.fx_file_current_file_offset;
    if (status != FX_SUCCESS && status != FX_END_OF_FILE) {
        errno = filex_errno(status);
        return -1;
    }
    return static_cast<int>(actual);
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _write(int file, const char* buffer, int length)
{
    if (length < 0 || (buffer == nullptr && length != 0)) {
        errno = length < 0 ? EINVAL : EFAULT;
        return -1;
    }
    if (file == STDOUT_FILENO || file == STDERR_FILENO) {
        return write_console(buffer, length);
    }
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    FileDescriptor* const descriptor{ descriptor_for(file) };
    if (descriptor == nullptr || !descriptor->writable) {
        errno = descriptor == nullptr ? errno : EBADF;
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    int error{ switch_mode(*descriptor, FX_OPEN_FOR_WRITE) };
    if (error == 0 && descriptor->append) {
        descriptor->position = descriptor->file.fx_file_current_file_size;
    }
    if (error == 0) {
        error = extend_with_zeroes(descriptor->file, descriptor->position);
    }
    if (error == 0) {
        error = filex_errno(fx_file_extended_seek(&descriptor->file, descriptor->position));
    }
    if (error != 0) {
        errno = error;
        return -1;
    }
    // FileX only reads the write buffer; its API predates const-correctness.
    // NOLINTBEGIN(cppcoreguidelines-pro-type-const-cast)
    const UINT status{ fx_file_write(
      &descriptor->file, const_cast<char*>(buffer), static_cast<ULONG>(length)) };
    // NOLINTEND(cppcoreguidelines-pro-type-const-cast)
    descriptor->position = descriptor->file.fx_file_current_file_offset;
    if (status != FX_SUCCESS) {
        errno = filex_errno(status);
        return -1;
    }
    return length;
}

// Descriptor/offset parameter types and ordering are fixed by Newlib.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters,bugprone-reserved-identifier,readability-identifier-naming)
extern "C" off_t _lseek(int file, off_t offset, int origin)
{
    if (!usable()) {
        return static_cast<off_t>(-1);
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return static_cast<off_t>(-1);
    }
    FileDescriptor* const descriptor{ descriptor_for(file) };
    if (descriptor == nullptr) {
        return static_cast<off_t>(-1);
    }
    if (!descriptor->isOpen()) {
        const int reopen_error{ switch_mode(*descriptor,
                                            descriptor->readable ? FX_OPEN_FOR_READ : FX_OPEN_FOR_WRITE) };
        if (reopen_error != 0) {
            errno = reopen_error;
            return static_cast<off_t>(-1);
        }
    }
    std::uint64_t base{};
    switch (origin) {
        case SEEK_SET:
            break;
        case SEEK_CUR:
            base = descriptor->position;
            break;
        case SEEK_END:
            base = descriptor->file.fx_file_current_file_size;
            break;
        default:
            errno = EINVAL;
            return static_cast<off_t>(-1);
    }
    constexpr std::uint64_t maximum_offset{ static_cast<std::uint64_t>(std::numeric_limits<off_t>::max()) };
    if (base > maximum_offset) {
        errno = EOVERFLOW;
        return static_cast<off_t>(-1);
    }

    std::uint64_t target{};
    if (offset >= 0) {
        const auto positive_offset{ static_cast<std::uint64_t>(offset) };
        if (positive_offset > maximum_offset - base) {
            errno = EOVERFLOW;
            return static_cast<off_t>(-1);
        }
        target = base + positive_offset;
    }
    else {
        const auto offset_value{ static_cast<std::int64_t>(offset) };
        const std::uint64_t magnitude{ static_cast<std::uint64_t>(-(offset_value + 1)) + 1U };
        if (magnitude > base) {
            errno = EINVAL;
            return static_cast<off_t>(-1);
        }
        target = base - magnitude;
    }

    const UINT status{ fx_file_extended_seek(&descriptor->file, static_cast<ULONG64>(target)) };
    if (status != FX_SUCCESS) {
        errno = filex_errno(status);
        return static_cast<off_t>(-1);
    }
    descriptor->position = target;
    return static_cast<off_t>(target);
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _fstat(int file, struct stat* value)
{
    if (value == nullptr) {
        errno = EFAULT;
        return -1;
    }
    if (file >= 0 && file <= 2) {
        std::memset(value, 0, sizeof(*value));
        value->st_mode = S_IFCHR | READ_WRITE_PERMISSIONS;
        return 0;
    }
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    FileDescriptor* const descriptor{ descriptor_for(file) };
    EntryInformation info{};
    const int error{ descriptor != nullptr ? information_unlocked(descriptor->path.data(), info) : EBADF };
    if (error != 0) {
        errno = error;
        return -1;
    }
    if (descriptor->isOpen()) {
        info.size = descriptor->file.fx_file_current_file_size;
    }
    fill_stat(descriptor->path.data(), info, value);
    return 0;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _stat(const char* path, struct stat* value)
{
    if (!usable() || value == nullptr) {
        errno = value == nullptr ? EFAULT : errno;
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    EntryInformation info{};
    ResolvedPath resolved{};
    std::array<char, MAXIMUM_PATH> normalized{};
    int error{ resolve_tracked_path_unlocked(path, normalized, resolved) };
    if (error == 0) {
        error = information_unlocked(resolved, info);
    }
    if (error != 0) {
        errno = error;
        return -1;
    }
    for (const auto& descriptor : descriptors) {
        if (descriptor.isOpen() && paths_equal(descriptor.path.data(), normalized.data())) {
            if (descriptor.isOpenFor(FX_OPEN_FOR_WRITE)) {
                // The writer is authoritative after both growth and shrink.
                // A reader may have opened against older directory metadata.
                info.size = descriptor.file.fx_file_current_file_size;
                break;
            }
            info.size = std::max<std::uint64_t>(info.size, descriptor.file.fx_file_current_file_size);
        }
    }
    fill_stat(normalized.data(), info, value);
    return 0;
}

auto runtime::filesystem::remove_file(const char* path) noexcept -> int
{
    if (!usable()) {
        return errno;
    }
    const RegistryGuard guard{};
    if (!guard) {
        return guard.error();
    }
    std::array<char, MAXIMUM_PATH> normalized{};
    ResolvedPath resolved{};
    EntryInformation info{};
    int error{ resolve_path_unlocked(path, normalized, resolved) };
    if (error == 0) {
        error = information_unlocked(resolved, info);
    }
    if (error == 0) {
        if ((info.attributes & FX_DIRECTORY) != 0U) {
            error = EISDIR;
        }
        else {
            error = resolved.virtual_root || resolved.mount_root
                      ? EBUSY
                      : filex_errno(fx_file_delete(resolved.media, resolved.local));
        }
    }
    if (error == 0) {
        error = flush_media_unlocked(resolved.media);
    }
    return error;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _unlink(const char* path)
{
    if (const int error{ runtime::filesystem::remove_file(path) }; error != 0) {
        errno = error;
        return -1;
    }
    return 0;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _rename(const char* old_path, const char* new_path)
{
    const int error{ rename_path(old_path, new_path, ExistingDestination::Replace) };
    if (error != 0) {
        errno = error;
        return -1;
    }
    return 0;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _mkdir(const char* path, mode_t /*unused*/)
{
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    std::array<char, MAXIMUM_PATH> normalized{};
    ResolvedPath resolved{};
    int error{ resolve_path_unlocked(path, normalized, resolved) };
    if (error == 0) {
        error = resolved.virtual_root || resolved.mount_root
                  ? EEXIST
                  : filex_errno(fx_directory_create(resolved.media, resolved.local));
    }
    if (error == 0) {
        error = flush_media_unlocked(resolved.media);
    }
    if (error != 0) {
        errno = error;
        return -1;
    }
    return 0;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _rmdir(const char* path)
{
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    std::array<char, MAXIMUM_PATH> normalized{};
    ResolvedPath resolved{};
    EntryInformation info{};
    int error{ resolve_tracked_path_unlocked(path, normalized, resolved) };
    if (error == 0) {
        error = information_unlocked(resolved, info);
    }
    if (error == 0) {
        if ((info.attributes & FX_DIRECTORY) == 0U) {
            error = ENOTDIR;
        }
        else if (resolved.virtual_root || resolved.mount_root ||
                 path_has_prefix(current_directory.data(), normalized.data(), true)) {
            // FileX does not track a process working directory. Removing it
            // here would leave the adapter's current_directory dangling.
            error = EBUSY;
        }
        else {
            error = filex_errno(fx_directory_delete(resolved.media, resolved.local));
        }
    }
    if (error == 0) {
        error = flush_media_unlocked(resolved.media);
    }
    if (error != 0) {
        errno = error;
        return -1;
    }
    return 0;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _chdir(const char* path)
{
    const int error{ runtime::filex::set_current_path(path) };
    if (error != 0) {
        errno = error;
        return -1;
    }
    return 0;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" char* _getcwd(char* buffer, std::size_t size)
{
    if (buffer == nullptr || size == 0U) {
        errno = EINVAL;
        return nullptr;
    }
    return copy_current_path(buffer, size);
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _fsync(int file)
{
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    FileDescriptor* const descriptor{ descriptor_for(file) };
    if (descriptor == nullptr) {
        return -1;
    }
    const UINT status{ fx_media_flush(descriptor->media) };
    if (status != FX_SUCCESS) {
        errno = filex_errno(status);
        return -1;
    }
    return 0;
}

// Descriptor/offset parameter types and ordering are fixed by Newlib.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters,bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _ftruncate(int file, off_t length)
{
    if (!usable() || length < 0) {
        errno = length < 0 ? EINVAL : errno;
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    FileDescriptor* const descriptor{ descriptor_for(file) };
    if (descriptor == nullptr || !descriptor->writable) {
        errno = descriptor == nullptr ? errno : EBADF;
        return -1;
    }
    int error{ switch_mode(*descriptor, FX_OPEN_FOR_WRITE) };
    if (error == 0) {
        const std::uint64_t original_size{ descriptor->file.fx_file_current_file_size };
        if (std::cmp_less(length, original_size)) {
            error =
              filex_errno(fx_file_extended_truncate_release(&descriptor->file, static_cast<ULONG64>(length)));
        }
        else if (std::cmp_greater(length, original_size)) {
            error = extend_with_zeroes(descriptor->file, static_cast<std::uint64_t>(length));
        }
    }
    if (error != 0) {
        errno = error;
        return -1;
    }
    // ftruncate changes the file size, never the descriptor's offset.
    const int seek_error{ filex_errno(fx_file_extended_seek(&descriptor->file, descriptor->position)) };
    if (seek_error != 0) {
        errno = seek_error;
        return -1;
    }
    return 0;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _truncate(const char* path, off_t length)
{
    // Forward through the Newlib variadic open ABI.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
    const int descriptor{ _open(path, O_WRONLY) };
    if (descriptor < 0) {
        return -1;
    }
    const int result{ _ftruncate(descriptor, length) };
    if (result == 0) {
        return _close(descriptor);
    }
    const int saved_errno{ errno };
    static_cast<void>(_close(descriptor));
    errno = saved_errno;
    return -1;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _utime(const char* path, const struct utimbuf* times)
{
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    std::array<char, MAXIMUM_PATH> normalized{};
    ResolvedPath resolved{};
    int error{ resolve_tracked_path_unlocked(path, normalized, resolved) };
    if (error == 0 && (resolved.virtual_root || resolved.mount_root)) {
        // FAT volume roots and our virtual root have no writable directory entry.
        error = EROFS;
    }
    EntryInformation information{};
    if (error == 0) {
        error = information_unlocked(resolved, information);
    }
    if (error != 0) {
        errno = error;
        return -1;
    }

    using namespace std::chrono;
    const sys_seconds timestamp{ times == nullptr ? floor<seconds>(system_clock::now())
                                                  : sys_seconds{ seconds{ times->modtime } } };
    // Validate before converting to year_month_day: arbitrary time_t values
    // can exceed chrono::year's range as well as FAT's 1980..2107 range.
    if (timestamp < sys_days{ year{ FAT_FIRST_YEAR } / January / 1 } ||
        timestamp >= sys_days{ year{ FAT_YEAR_LIMIT } / January / 1 }) {
        errno = EOVERFLOW;
        return -1;
    }
    const sys_days date{ floor<days>(timestamp) };
    const year_month_day calendar{ date };
    const hh_mm_ss time{ timestamp - date };
    const auto year_value{ static_cast<UINT>(static_cast<int>(calendar.year())) };
    const auto month_value{ static_cast<UINT>(static_cast<unsigned>(calendar.month())) };
    const auto day_value{ static_cast<UINT>(static_cast<unsigned>(calendar.day())) };
    const auto hour_value{ static_cast<UINT>(time.hours().count()) };
    const auto minute_value{ static_cast<UINT>(time.minutes().count()) };
    const auto second_value{ static_cast<UINT>(time.seconds().count()) };

    // A dirty writer would otherwise replace the requested timestamp with
    // FileX's current time on the next flush/close. Commit pending writes first.
    error = flush_media_unlocked(resolved.media);
    if (error == 0) {
        error = filex_errno(fx_file_date_time_set(resolved.media,
                                                  resolved.local,
                                                  year_value,
                                                  month_value,
                                                  day_value,
                                                  hour_value,
                                                  minute_value,
                                                  second_value));
    }
    if (error == 0) {
        // Keep open handles consistent with the directory entry. A later write
        // may update mtime normally, but merely closing must preserve this value.
        for (auto& descriptor : descriptors) {
            if (descriptor.isOpen() && paths_equal(descriptor.path.data(), normalized.data())) {
                auto& entry{ descriptor.file.fx_file_dir_entry };
                entry.fx_dir_entry_date = ((year_value - FAT_FIRST_YEAR) << FAT_YEAR_SHIFT) |
                                          (month_value << FAT_MONTH_SHIFT) | day_value;
                entry.fx_dir_entry_time =
                  (hour_value << FAT_HOUR_SHIFT) | (minute_value << FAT_MINUTE_SHIFT) | (second_value / 2U);
            }
        }
        error = flush_media_unlocked(resolved.media);
    }
    if (error != 0) {
        errno = error;
        return -1;
    }
    return 0;
}

extern "C" char* filex_getcwd(char* buffer, std::size_t size)
{
    if (buffer != nullptr && size == 0U) {
        errno = EINVAL;
        return nullptr;
    }
    return copy_current_path(buffer, size);
}

// POSIX realpath allocates its result when the caller passes a null output buffer.
extern "C" char* filex_realpath(const char* path, char* output)
{
    std::array<char, MAXIMUM_PATH> result{};
    if (const int error{ canonical_path(path, result, false) }; error != 0) {
        errno = error;
        return nullptr;
    }
    const auto length{ std::strlen(result.data()) + 1U };
    if (output == nullptr) {
        // NOLINTNEXTLINE(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
        output = static_cast<char*>(std::malloc(length));
        if (output == nullptr) {
            errno = ENOMEM;
            return nullptr;
        }
    }
    return static_cast<char*>(std::memcpy(output, result.data(), length));
}

extern "C" int filex_remove(const char* path)
{
    if (_unlink(path) == 0) {
        return 0;
    }
    return errno == EISDIR ? _rmdir(path) : -1;
}

extern "C" int filex_statvfs(const char* path, struct statvfs* value)
{
    if (value == nullptr) {
        errno = EFAULT;
        return -1;
    }
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    std::array<char, MAXIMUM_PATH> normalized{};
    ResolvedPath resolved{};
    int error{ resolve_path_unlocked(path, normalized, resolved) };
    if (error == 0) {
        EntryInformation information{};
        error = resolved.virtual_root ? EINVAL : information_unlocked(resolved, information);
    }
    ULONG64 available{};
    if (error == 0) {
        error = filex_errno(fx_media_extended_space_available(resolved.media, &available));
    }
    if (error != 0) {
        errno = error;
        return -1;
    }
    *value = {};
    value->f_bsize = SECTOR_SIZE;
    value->f_frsize = SECTOR_SIZE;
    value->f_blocks = resolved.media->fx_media_total_sectors;
    value->f_bfree = static_cast<fsblkcnt_t>(available / SECTOR_SIZE);
    value->f_bavail = value->f_bfree;
    value->f_namemax = MAXIMUM_PATH - 1U;
    return 0;
}

#if defined(HAL_PLATFORM_STM32)
namespace
{
    template<typename Result>
    auto copy_errno_to_reent(_reent* context, Result result) noexcept -> Result
    {
        if (result < 0 && context != nullptr) {
            context->_errno = errno;
        }
        return result;
    }
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _open_r(_reent* context, const char* path, int flags, int mode)
{
    // Forward through the Newlib variadic open ABI.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
    return copy_errno_to_reent(context, _open(path, flags, mode));
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _close_r(_reent* context, int file) { return copy_errno_to_reent(context, _close(file)); }

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" _ssize_t _read_r(_reent* context, int file, void* buffer, std::size_t length)
{
    if (length > static_cast<std::size_t>(INT_MAX)) {
        errno = EINVAL;
        return copy_errno_to_reent(context, -1);
    }
    return copy_errno_to_reent(context, _read(file, static_cast<char*>(buffer), static_cast<int>(length)));
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" _ssize_t _write_r(_reent* context, int file, const void* buffer, std::size_t length)
{
    if (length > static_cast<std::size_t>(INT_MAX)) {
        errno = EINVAL;
        return copy_errno_to_reent(context, -1);
    }
    return copy_errno_to_reent(context,
                               _write(file, static_cast<const char*>(buffer), static_cast<int>(length)));
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" _off_t _lseek_r(_reent* context, int file, _off_t offset, int origin)
{
    return static_cast<_off_t>(
      copy_errno_to_reent(context, _lseek(file, static_cast<off_t>(offset), origin)));
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _fstat_r(_reent* context, int file, struct stat* value)
{
    return copy_errno_to_reent(context, _fstat(file, value));
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _stat_r(_reent* context, const char* path, struct stat* value)
{
    return copy_errno_to_reent(context, _stat(path, value));
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _unlink_r(_reent* context, const char* path)
{
    return copy_errno_to_reent(context, _unlink(path));
}

// Match the parameter names in Newlib declarations.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _rename_r(_reent* context, const char* _old, const char* _new)
{
    return copy_errno_to_reent(context, _rename(_old, _new));
}
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)

extern "C" char* realpath(const char* path, char* resolved_path)
{
    return filex_realpath(path, resolved_path);
}
extern "C" int mkdir(const char* path, mode_t mode) { return _mkdir(path, mode); }
extern "C" int rmdir(const char* path) { return _rmdir(path); }
extern "C" int remove(const char* path) { return filex_remove(path); }
extern "C" int chdir(const char* path) { return _chdir(path); }
extern "C" int truncate(const char* path, off_t length) { return _truncate(path, length); }
// Match the parameter names in Newlib declarations.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int ftruncate(int __fd, off_t length) { return _ftruncate(__fd, length); }
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)
// Match the parameter names in Newlib declarations.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int fsync(int __fd) { return _fsync(__fd); }
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int utime(const char* path, const struct utimbuf* times) { return _utime(path, times); }

// Match the parameter names in Newlib declarations.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" char* getcwd(char* __buf, std::size_t __size) { return filex_getcwd(__buf, __size); }
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)

extern "C" long pathconf(const char* /*unused*/, int name)
{
    switch (name) {
#ifdef _PC_PATH_MAX
        case _PC_PATH_MAX:
            return MAXIMUM_PATH;
#endif
#ifdef _PC_NAME_MAX
        case _PC_NAME_MAX:
            return MAXIMUM_PATH - 1U;
#endif
        default:
            errno = EINVAL;
            return -1;
    }
}

extern "C" int statvfs(const char* path, struct statvfs* value) { return filex_statvfs(path, value); }

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _link(const char* /*unused*/, const char* /*unused*/)
{
    errno = ENOTSUP;
    return -1;
}

extern "C" int symlink(const char* /*unused*/, const char* /*unused*/)
{
    errno = ENOTSUP;
    return -1;
}

extern "C" ssize_t readlink(const char* /*unused*/, char* /*unused*/, std::size_t /*unused*/)
{
    errno = ENOTSUP;
    return -1;
}
#endif

#endif

#if defined(HAL_PLATFORM_STM32)
// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _isatty(int file) { return file >= 0 && file <= 2 ? 1 : 0; }
// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _getpid() { return 1; }
// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _kill(int /*unused*/, int /*unused*/)
{
    errno = EINVAL;
    return -1;
}
// Inherit Newlib's noreturn attribute from <unistd.h>.
// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" void _exit(int /*unused*/)
{
    while (true) {
    }
}

#endif

extern "C" DIR* filex_opendir(const char* path)
{
    if (!usable()) {
        return nullptr;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return nullptr;
    }
    EntryInformation info{};
    std::array<char, MAXIMUM_PATH> normalized{};
    ResolvedPath resolved{};
    int error{ resolve_path_unlocked(path, normalized, resolved) };
    if (error == 0) {
        error = information_unlocked(resolved, info);
    }
    if (error == 0 && (info.attributes & FX_DIRECTORY) == 0U) {
        error = ENOTDIR;
    }
    if (error != 0) {
        errno = error;
        return nullptr;
    }
    auto* slot{ std::ranges::find_if(directories,
                                     [](const auto& directory) { return !directory.allocated; }) };
    if (slot == directories.end()) {
        errno = EMFILE;
        return nullptr;
    }
    *slot = runtime_filex_directory_stream{};
    slot->allocated = true;
    error = visit_directory_unlocked(resolved,
                                     [slot](std::string_view name, std::uint64_t, bool directory) noexcept {
        return slot->snapshot.append(name, directory);
    });
    if (error != 0) {
        *slot = runtime_filex_directory_stream{};
        errno = error;
        return nullptr;
    }
    // libc owns the opaque DIR declaration. Only this adapter dereferences its handles.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    return reinterpret_cast<DIR*>(&*slot);
}

extern "C" dirent* filex_readdir(DIR* stream)
{
    if (!usable()) {
        return nullptr;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return nullptr;
    }
    auto* const directory{ directory_for(stream) };
    if (directory == nullptr) {
        errno = EBADF;
        return nullptr;
    }
    const auto item{ directory->snapshot.next() };
    if (!item) {
        return nullptr;
    }
    directory->entry.d_ino = static_cast<std::uint32_t>(directory->snapshot.position());
    directory->entry.d_reclen = sizeof(dirent);
    directory->entry.d_type = item->directory ? DT_DIR : DT_REG;
    static_assert(sizeof(dirent::d_name) >= FX_MAX_LONG_NAME_LEN);
    std::memcpy(std::data(directory->entry.d_name), item->name.data(), item->name.size() + 1U);
    return &directory->entry;
}

extern "C" int filex_closedir(DIR* stream)
{
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    auto* const directory{ directory_for(stream) };
    if (directory == nullptr) {
        errno = EBADF;
        return -1;
    }
    *directory = runtime_filex_directory_stream{};
    return 0;
}

#if defined(HAL_PLATFORM_STM32)
extern "C" DIR* opendir(const char* path) { return filex_opendir(path); }
extern "C" dirent* readdir(DIR* directory) { return filex_readdir(directory); }
extern "C" int closedir(DIR* directory) { return filex_closedir(directory); }

extern "C" void rewinddir(DIR* stream)
{
    if (!usable()) {
        return;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return;
    }
    auto* const directory{ directory_for(stream) };
    if (directory == nullptr) {
        errno = EBADF;
        return;
    }
    directory->snapshot.seek(0);
}
extern "C" long telldir(DIR* stream)
{
    if (!usable()) {
        return -1;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return -1;
    }
    auto* const directory{ directory_for(stream) };
    if (directory == nullptr) {
        errno = EBADF;
        return -1;
    }
    return directory->snapshot.position();
}
extern "C" void seekdir(DIR* stream, long position)
{
    if (!usable()) {
        return;
    }
    if (position < 0) {
        errno = EINVAL;
        return;
    }
    const RegistryGuard guard{};
    if (!guard) {
        errno = guard.error();
        return;
    }
    auto* const directory{ directory_for(stream) };
    if (directory == nullptr) {
        errno = EBADF;
        return;
    }
    directory->snapshot.seek(position);
}
extern "C" int dirfd(DIR* /*unused*/)
{
    errno = ENOTSUP;
    return -1;
}
#endif
