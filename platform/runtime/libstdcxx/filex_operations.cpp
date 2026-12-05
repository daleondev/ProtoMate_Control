#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif

#ifdef __linux__
#include "linux/filex_bindings.hpp"
#else
#include <cstdlib>
// GCC's fs_ops.cc checks this feature macro to use the realpath supplied by FileX on Newlib.
// NOLINTNEXTLINE(bugprone-reserved-identifier,cppcoreguidelines-macro-usage,readability-identifier-naming)
#define _GLIBCXX_USE_REALPATH 1
#endif

#include "libc/filesystem.hpp"

#include <array>
#include <cstring>
#include <utility>

// Use the upstream filesystem algorithms over the controller ABI. GCC's copy
// helper uses host sendfile and stdio_filebuf, neither of which accepts FileX
// descriptors. Supply its narrowly scoped byte-copy helper below.
#define NEED_DO_SPACE
// NOLINTNEXTLINE(bugprone-suspicious-include)
#include "vendor/gcc-16/c++17/fs_ops.cc"

// Newlib descriptor ABI, used on both controller targets.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _open(const char*, int, ...);
extern "C" int _read(int, char*, int);
extern "C" int _write(int, const char*, int);
extern "C" int _close(int);
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)

namespace
{
    class CopyDescriptor
    {
      public:
        CopyDescriptor(const char* path, int flags)
          // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
          : m_fd{ _open(path, flags, S_IRUSR | S_IWUSR) }
        {
        }
        CopyDescriptor(const CopyDescriptor&) = delete;
        CopyDescriptor& operator=(const CopyDescriptor&) = delete;
        CopyDescriptor(CopyDescriptor&&) = delete;
        CopyDescriptor& operator=(CopyDescriptor&&) = delete;
        ~CopyDescriptor()
        {
            if (m_fd >= 0) {
                static_cast<void>(_close(m_fd));
            }
        }
        [[nodiscard]] int get() const { return m_fd; }
        [[nodiscard]] int close() { return _close(std::exchange(m_fd, -1)); }

        [[nodiscard]] int copyTo(const CopyDescriptor& output) const
        {
            constexpr std::size_t chunk_bytes{ 512 };
            std::array<char, chunk_bytes> bytes{};
            for (;;) {
                const int count{ _read(m_fd, bytes.data(), static_cast<int>(bytes.size())) };
                if (count <= 0) {
                    return count < 0 ? errno : 0;
                }
                for (int position{}; position < count;) {
                    const int written{ _write(output.get(), bytes.data() + position, count - position) };
                    if (written <= 0) {
                        return written < 0 ? errno : EIO;
                    }
                    position += written;
                }
            }
        }

      private:
        int m_fd;
    };

    // Source and destination follow the order used by std::filesystem::copy_file.
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
    int copy_contents(const char* from, const char* to, int creation)
    {
        CopyDescriptor input{ from, O_RDONLY };
        if (input.get() < 0) {
            return errno;
        }
        CopyDescriptor output{ to, O_WRONLY | O_CREAT | creation };
        if (output.get() < 0) {
            return errno;
        }
        if (const int error{ input.copyTo(output) }; error != 0) {
            return error;
        }
        if (output.close() < 0 || input.close() < 0) {
            return errno;
        }
        return 0;
    }

    bool can_replace(const char* from,
                     const struct stat& source,
                     const char* to,
                     const struct stat& destination,
                     fs::copy_options_existing_file options,
                     std::error_code& ec)
    {
        if (!S_ISREG(destination.st_mode)) {
            ec = std::make_error_code(std::errc::invalid_argument);
            return false;
        }
        if (fs::equiv_files(from, source, to, destination, ec)) {
            ec = std::make_error_code(std::errc::file_exists);
            return false;
        }
        if (ec || options.skip || (options.update && source.st_mtime <= destination.st_mtime)) {
            return false;
        }
        if (!options.overwrite && !options.update) {
            ec = std::make_error_code(std::errc::file_exists);
            return false;
        }
        return true;
    }
}

bool fs::equiv_files(const char_type* first,
                     const stat_type& /*first_info*/,
                     const char_type* second,
                     const stat_type& /*second_info*/,
                     error_code& ec)
{
    // FAT short names and case variants identify the same directory entry. Newlib
    // has only 16-bit inode numbers, so comparing hash-derived st_ino can collide.
    std::array<char, runtime::filex::MAXIMUM_PATH> left{};
    std::array<char, runtime::filex::MAXIMUM_PATH> right{};
    int error{ runtime::filex::weakly_canonical_path(first, left) };
    if (error == 0) {
        error = runtime::filex::weakly_canonical_path(second, right);
    }
    if (error != 0) {
        ec.assign(error, generic_category());
        return false;
    }
    return std::strcmp(left.data(), right.data()) == 0;
}

bool fs::do_copy_file(const char_type* from,
                      const char_type* to,
                      copy_options_existing_file options,
                      stat_type* from_st,
                      stat_type* to_st,
                      error_code& ec) noexcept
{
    ec.clear();
    struct stat source_info{};
    if (from_st == nullptr) {
        if (::stat(from, &source_info) != 0) {
            ec.assign(errno, generic_category());
            return false;
        }
        from_st = &source_info;
    }
    if (!S_ISREG(from_st->st_mode)) {
        ec = make_error_code(errc::invalid_argument);
        return false;
    }

    struct stat destination_info{};
    if (to_st == nullptr) {
        if (::stat(to, &destination_info) == 0) {
            to_st = &destination_info;
        }
        else if (!is_not_found_errno(errno)) {
            ec.assign(errno, generic_category());
            return false;
        }
    }
    else if (to_st == from_st) {
        // fs::copy supplies this sentinel after it has already checked the target.
        to_st = nullptr;
    }
    if (to_st != nullptr && !can_replace(from, *from_st, to, *to_st, options, ec)) {
        return false;
    }
    const int error{ copy_contents(from, to, to_st == nullptr ? O_EXCL : O_TRUNC) };
    if (options.skip && error == EEXIST) {
        return false;
    }
    if (error != 0) {
        ec.assign(error, generic_category());
        return false;
    }
    return true;
}
