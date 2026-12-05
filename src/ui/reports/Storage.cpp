#include "Storage.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <utility>
#if PROTOMATE_REPORT_FILEX
#include "runtime/libc/filesystem.hpp"

// These are FileX descriptors even in the native simulator.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _open(const char*, int, ...);
extern "C" int _read(int, char*, int);
extern "C" int _write(int, const char*, int);
extern "C" int _fsync(int);
extern "C" int _close(int);
extern "C" int _mkdir(const char*, mode_t);
extern "C" int _rename(const char*, const char*);
extern "C" int _unlink(const char*);
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)
#endif

namespace ui::reports::storage
{
#if PROTOMATE_REPORT_FILEX
    namespace
    {
        class Descriptor
        {
          public:
            Descriptor(const char* path, int flags)
              // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
              : fd{ _open(path, flags, S_IRUSR | S_IWUSR) }
            {
            }
            Descriptor(const Descriptor&) = delete;
            Descriptor& operator=(const Descriptor&) = delete;
            ~Descriptor()
            {
                if (fd >= 0) {
                    static_cast<void>(_close(fd));
                }
            }
            int close() { return _close(std::exchange(fd, -1)) == 0 ? 0 : errno; }
            int fd;
        };
    }

    int ensure_directory()
    {
        if (_mkdir(DIRECTORY, S_IRWXU) == 0) {
            return 0;
        }
        if (errno != EEXIST) {
            return errno;
        }
        runtime::filex::EntryInformation info{};
        const int error{ runtime::filex::information(DIRECTORY, info) };
        constexpr unsigned fat_directory{ 0x10U };
        return error != 0 ? error : ((info.attributes & fat_directory) != 0U ? 0 : ENOTDIR);
    }

    auto read(const char* path, std::size_t limit) -> std::expected<std::string, int>
    {
        runtime::filex::EntryInformation info{};
        if (const auto error{ runtime::filex::information(path, info) }; error != 0) {
            return std::unexpected{ error };
        }
        if (info.size > limit) {
            return std::unexpected{ EFBIG };
        }
        Descriptor file{ path, O_RDONLY };
        if (file.fd < 0) {
            return std::unexpected{ errno };
        }
        std::string text{};
        text.reserve(info.size);
        std::array<char, 256> buffer{};
        for (;;) {
            const int count{ _read(file.fd, buffer.data(), static_cast<int>(buffer.size())) };
            if (count < 0) {
                return std::unexpected{ errno };
            }
            if (count == 0) {
                return text;
            }
            if (static_cast<std::size_t>(count) > limit - text.size()) {
                return std::unexpected{ EFBIG };
            }
            text.append(buffer.data(), static_cast<std::size_t>(count));
        }
    }

    int write(const char* path, std::string_view text, bool exclusive)
    {
        Descriptor file{ path, O_WRONLY | O_CREAT | (exclusive ? O_EXCL : O_TRUNC) };
        if (file.fd < 0) {
            return errno;
        }
        while (!text.empty()) {
            const int count{ _write(file.fd, text.data(), static_cast<int>(text.size())) };
            if (count < 0) {
                return errno;
            }
            if (count == 0) {
                return EIO;
            }
            text.remove_prefix(static_cast<std::size_t>(count));
        }
        if (_fsync(file.fd) < 0) {
            return errno;
        }
        return file.close();
    }

    int publish(const char* from, const char* to, bool replace)
    {
        return replace ? (_rename(from, to) == 0 ? 0 : errno) : runtime::filex::rename_if_absent(from, to);
    }

    int remove(const char* path) { return _unlink(path) == 0 ? 0 : errno; }

    auto free_space(std::uint64_t& allocation_unit) -> std::expected<std::uint64_t, int>
    {
        std::uint64_t bytes{};
        const int error{ runtime::filex::available_space(DIRECTORY, bytes, &allocation_unit) };
        if (error != 0) {
            return std::unexpected{ error };
        }
        return bytes;
    }

    int visit(Visitor callback, void* context)
    {
        return runtime::filex::visit_directory(DIRECTORY, callback, context);
    }
#else
    int ensure_directory() { return ENODEV; }
    auto read(const char*, std::size_t) -> std::expected<std::string, int>
    {
        return std::unexpected{ ENODEV };
    }
    int write(const char*, std::string_view, bool) { return ENODEV; }
    int publish(const char*, const char*, bool) { return ENODEV; }
    int remove(const char*) { return ENODEV; }
    auto free_space(std::uint64_t&) -> std::expected<std::uint64_t, int> { return std::unexpected{ ENODEV }; }
    int visit(Visitor, void*) { return ENODEV; }
#endif
}
