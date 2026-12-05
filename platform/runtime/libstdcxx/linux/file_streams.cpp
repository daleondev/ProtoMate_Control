// The host libstdc++ opens paths on the host kernel. Instantiate the controller's
// standard streams against FileX, retaining glibc FILE interoperability for the
// GNU filebuf extension. These symbols are private to the controller image.
#include "libc/filesystem.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

// Newlib descriptor ABI used by the simulator's FileX driver.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _open(const char*, int, ...);
extern "C" int _close(int);
extern "C" int _read(int, char*, int);
extern "C" int _write(int, const char*, int);
extern "C" off_t _lseek(int, off_t, int);
extern "C" int _fstat(int, struct stat*);
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)

namespace
{
    // One cookie per already-owned FileX descriptor. Only the owning stream uses
    // a cookie. Standard stream operations locate their controller descriptor by FILE*.
    struct Cookie
    {
        std::atomic<std::FILE*> stream{};
        int descriptor{};
    };
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
    std::array<Cookie, runtime::filex::MAXIMUM_OPEN_FILES> cookies{};

    int controller_descriptor(std::FILE* file)
    {
        for (auto& cookie : cookies) {
            if (cookie.stream.load(std::memory_order_acquire) == file) {
                return cookie.descriptor;
            }
        }
        return -1;
    }

    int length(std::size_t count) { return static_cast<int>(std::min<std::size_t>(count, INT_MAX)); }
    ssize_t read_cookie(void* owner, char* data, std::size_t count)
    {
        return _read(static_cast<Cookie*>(owner)->descriptor, data, length(count));
    }
    ssize_t write_cookie(void* owner, const char* data, std::size_t count)
    {
        const auto written{ _write(static_cast<Cookie*>(owner)->descriptor, data, length(count)) };
        return std::max(written, 0); // glibc cookie writers signal errors with zero.
    }
    int seek_cookie(void* owner, off64_t* offset, int origin)
    {
        const auto position{ _lseek(static_cast<Cookie*>(owner)->descriptor, *offset, origin) };
        if (position < 0) {
            return -1;
        }
        *offset = position;
        return 0;
    }
    int close_cookie(void* owner)
    {
        auto& cookie{ *static_cast<Cookie*>(owner) };
        cookie.stream.store(nullptr, std::memory_order_release);
        return _close(cookie.descriptor);
    }

    struct Mode
    {
        std::ios::openmode mode{};
        int flags{};
        const char* stdio{};
    };
    using std::ios;
    constexpr std::array MODES{
        Mode{ .mode = ios::in, .flags = O_RDONLY, .stdio = "r" },
        Mode{ .mode = ios::out, .flags = O_WRONLY | O_CREAT | O_TRUNC, .stdio = "w" },
        Mode{ .mode = ios::out | ios::trunc, .flags = O_WRONLY | O_CREAT | O_TRUNC, .stdio = "w" },
        Mode{ .mode = ios::app, .flags = O_WRONLY | O_CREAT | O_APPEND, .stdio = "a" },
        Mode{ .mode = ios::out | ios::app, .flags = O_WRONLY | O_CREAT | O_APPEND, .stdio = "a" },
        Mode{ .mode = ios::in | ios::out, .flags = O_RDWR, .stdio = "r+" },
        Mode{ .mode = ios::in | ios::app, .flags = O_RDWR | O_CREAT | O_APPEND, .stdio = "a+" },
        Mode{ .mode = ios::in | ios::out | ios::app, .flags = O_RDWR | O_CREAT | O_APPEND, .stdio = "a+" },
        Mode{ .mode = ios::in | ios::out | ios::trunc, .flags = O_RDWR | O_CREAT | O_TRUNC, .stdio = "w+" },
        Mode{ .mode = ios::out | ios::noreplace, .flags = O_WRONLY | O_CREAT | O_EXCL, .stdio = "w" },
        Mode{ .mode = ios::out | ios::trunc | ios::noreplace,
              .flags = O_WRONLY | O_CREAT | O_EXCL,
              .stdio = "w" },
        Mode{ .mode = ios::in | ios::out | ios::trunc | ios::noreplace,
              .flags = O_RDWR | O_CREAT | O_EXCL,
              .stdio = "w+" },
    };
}

namespace std
{
    __basic_file<char>* __basic_file<char>::open(const char* name, ios_base::openmode mode, int prot)
    {
        if (is_open()) {
            return nullptr;
        }
        const auto* selected{ ranges::find(MODES, mode & ~(ios::ate | ios::binary), &Mode::mode) };
        if (selected == MODES.end()) {
            errno = EINVAL;
            return nullptr;
        }
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
        const int descriptor{ _open(name, selected->flags, prot) };
        if (descriptor < 0) {
            return nullptr;
        }
        auto& cookie{ cookies.at(static_cast<size_t>(descriptor - (STDERR_FILENO + 1))) };
        cookie.descriptor = descriptor;
        const cookie_io_functions_t callbacks{ read_cookie, write_cookie, seek_cookie, close_cookie };
        _M_cfile = fopencookie(&cookie, selected->stdio, callbacks);
        if (!_M_cfile) {
            const int error{ errno };
            static_cast<void>(_close(descriptor));
            errno = error;
            return nullptr;
        }
        // The standard filebuf above this layer already buffers data.
        setvbuf(_M_cfile, nullptr, _IONBF, 0);
        _M_cfile_created = true;
        cookie.stream.store(_M_cfile, memory_order_release);
        return this;
    }

    int __basic_file<char>::native_handle() const noexcept
    {
        if (!_M_cfile) {
            return -1;
        }
        const int descriptor{ controller_descriptor(_M_cfile) };
        return descriptor >= 0 ? descriptor : fileno(_M_cfile);
    }

    // The GNU filebuf ABI requires a non-const fd() member.
    // NOLINTNEXTLINE(readability-make-member-function-const)
    int __basic_file<char>::fd() noexcept { return native_handle(); }

    streamsize __basic_file<char>::xsgetn(char* s, streamsize n)
    {
        const int descriptor{ controller_descriptor(_M_cfile) };
        if (descriptor >= 0) {
            return _read(descriptor, s, length(static_cast<size_t>(n)));
        }
        const auto received{ fread(s, 1, static_cast<size_t>(n), _M_cfile) };
        return received == 0 && ferror(_M_cfile) ? -1 : static_cast<streamsize>(received);
    }
    streamsize __basic_file<char>::xsputn(const char* s, streamsize n)
    {
        const int descriptor{ controller_descriptor(_M_cfile) };
        if (descriptor >= 0) {
            streamsize written{};
            while (written < n) {
                const int amount{ _write(descriptor, s + written, length(static_cast<size_t>(n - written))) };
                if (amount <= 0) {
                    break;
                }
                written += amount;
            }
            return written;
        }
        return static_cast<streamsize>(fwrite(s, 1, static_cast<size_t>(n), _M_cfile));
    }
    streamsize __basic_file<char>::xsputn_2(const char* s1, streamsize n1, const char* s2, streamsize n2)
    {
        const auto written{ xsputn(s1, n1) };
        return written == n1 ? written + xsputn(s2, n2) : written;
    }
    streamoff __basic_file<char>::seekoff(streamoff off, ios_base::seekdir way) noexcept
    {
        const int descriptor{ controller_descriptor(_M_cfile) };
        if (descriptor >= 0) {
            return _lseek(descriptor, off, way);
        }
        return fseeko(_M_cfile, off, way) == 0 ? ftello(_M_cfile) : -1;
    }
    streamsize __basic_file<char>::showmanyc()
    {
        const int descriptor{ controller_descriptor(_M_cfile) };
        struct stat info{};
        if (descriptor >= 0 && _fstat(descriptor, &info) == 0) {
            const auto position{ _lseek(descriptor, 0, SEEK_CUR) };
            return position < 0 ? 0 : max<streamsize>(0, info.st_size - position);
        }
        return 0;
    }

    template class basic_filebuf<char>;
    template class basic_ifstream<char>;
    template class basic_ofstream<char>;
    template class basic_fstream<char>;
    template class basic_filebuf<wchar_t>;
    template class basic_ifstream<wchar_t>;
    template class basic_ofstream<wchar_t>;
    template class basic_fstream<wchar_t>;
}
