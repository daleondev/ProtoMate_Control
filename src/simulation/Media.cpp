#include "Media.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <experimental/scope>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <utility>
namespace simulation
{
    namespace
    {
        constexpr std::size_t BLOCK_BYTES{ 512 }, ERASE_BYTES{ 4096 };
        constexpr std::byte ERASED{ 0xFF };
        struct ImageFormat
        {
            std::size_t bytes{};
            std::byte blank{};
        };
        constexpr std::array FORMATS{ ImageFormat{ .bytes = 16UZ * 1024UZ * 1024UZ, .blank = ERASED },
                                      ImageFormat{ .bytes = 64UZ * 1024UZ * 1024UZ, .blank = {} } };
        void lock_image(int fd)
        {
            if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
                throw std::runtime_error{ "simulator image is already in use" };
            }
        }

        int open_existing_image(const std::filesystem::path& path, std::size_t size)
        {
            // POSIX open retains its variadic signature without O_CREAT.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
            const int fd{ ::open(path.c_str(), O_RDWR | O_CLOEXEC) };
            if (fd < 0) {
                if (errno == ENOENT) {
                    return -1;
                }
                throw std::system_error{ errno, std::generic_category(), "open simulator media" };
            }
            auto cleanup{ std::experimental::scope_exit{ [fd] { close(fd); } } };
            lock_image(fd);
            struct stat st{};
            if (fstat(fd, &st) || !std::cmp_equal(st.st_size, size)) {
                throw std::runtime_error{ "incorrect simulator image size" };
            }
            cleanup.release();
            return fd;
        }

        void initialize_image(int fd, ImageFormat format)
        {
            std::array<std::byte, ERASE_BYTES> block{};
            block.fill(format.blank);
            for (std::size_t offset{}; offset < format.bytes; offset += block.size()) {
                if (pwrite(fd, block.data(), block.size(), static_cast<off_t>(offset)) !=
                    static_cast<ssize_t>(block.size())) {
                    throw std::runtime_error{ "initialize simulator media" };
                }
            }
        }

        int publish_unnamed_image(int fd, const std::filesystem::path& path)
        {
            if (linkat(fd, "", AT_FDCWD, path.c_str(), AT_EMPTY_PATH) == 0) {
                return 0;
            }
            // Older kernels require a capability to link an unnamed inode directly.
            if (errno != ENOENT && errno != EPERM) {
                return -1;
            }
            const auto descriptor{ "/proc/self/fd/" + std::to_string(fd) };
            return linkat(AT_FDCWD, descriptor.c_str(), AT_FDCWD, path.c_str(), AT_SYMLINK_FOLLOW);
        }

        // The name is installed only after data is complete, flushed and exclusively locked.
        // Both publication operations fail with EEXIST if another creator won the race.
        int create_image(const std::filesystem::path& path, unsigned device)
        {
            const auto directory{ path.empty() ? std::filesystem::temp_directory_path()
                                               : path.parent_path() };
            auto name{ (directory / ".protomate-media-XXXXXX").string() };
            // O_TMPFILE takes its creation mode through the POSIX variadic ABI.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
            int fd{ ::open(directory.c_str(), O_TMPFILE | O_RDWR | O_CLOEXEC, S_IRUSR | S_IWUSR) };
            const bool named{ fd < 0 };
            if (named) {
                // Older filesystems do not support unnamed temporary files.
                fd = mkostemp(name.data(), O_CLOEXEC);
            }
            if (fd < 0) {
                throw std::system_error{ errno, std::generic_category(), "create simulator media" };
            }
            auto cleanup{ std::experimental::scope_exit{ [fd] { close(fd); } } };
            auto unlink_staging{ std::experimental::scope_exit{ [&] {
                if (named) {
                    unlink(name.c_str());
                }
            } } };
            if (named && path.empty()) {
                if (unlink(name.c_str()) != 0) {
                    throw std::system_error{ errno,
                                             std::generic_category(),
                                             "unlink temporary simulator media" };
                }
                unlink_staging.release();
            }
            lock_image(fd);
            initialize_image(fd, FORMATS[device]);
            if (!path.empty()) {
                if (fsync(fd) != 0) {
                    throw std::system_error{ errno, std::generic_category(), "flush new simulator media" };
                }
                const int published{
                    named ? renameat2(AT_FDCWD, name.c_str(), AT_FDCWD, path.c_str(), RENAME_NOREPLACE)
                          : publish_unnamed_image(fd, path)
                };
                if (published != 0) {
                    if (errno == EEXIST) {
                        return -1;
                    }
                    throw std::system_error{ errno, std::generic_category(), "publish simulator media" };
                }
                unlink_staging.release();
            }
            cleanup.release();
            return fd;
        }
        bool can_program(int fd, std::uint64_t offset, std::span<const std::byte> bytes)
        {
            const auto count{ bytes.size() };

            std::array<std::byte, PAYLOAD_BYTES> original{};
            if (pread(fd, original.data(), count, static_cast<off_t>(offset)) !=
                static_cast<ssize_t>(count)) {
                return false;
            }
            for (std::size_t i{}; i < count; ++i) {
                if ((original[i] & bytes[i]) != bytes[i]) {
                    return false;
                }
            }
            return true;
        }
    }
    Media::Media(std::filesystem::path directory)
      : m_directory{ std::move(directory) }
    {
    }
    Media::~Media()
    {
        for (int fd : m_fd) {
            if (fd >= 0) {
                fsync(fd);
                close(fd);
            }
        }
    }
    void Media::open(unsigned device)
    {
        if (m_fd[device] >= 0) {
            return;
        }
        std::filesystem::path path{};
        if (!m_directory.empty()) {
            std::filesystem::create_directories(m_directory);
            path = m_directory / (device == 0 ? "flash.img" : "sd.img");
            m_fd[device] = open_existing_image(path, FORMATS[device].bytes);
            if (m_fd[device] >= 0) {
                return;
            }
        }
        m_fd[device] = create_image(path, device);
        if (m_fd[device] >= 0) {
            m_created[device] = true;
            return;
        }
        m_fd[device] = open_existing_image(path, FORMATS[device].bytes);
        if (m_fd[device] < 0) {
            throw std::system_error{ ENOENT, std::generic_category(), "reopen simulator media" };
        }
    }
    void Media::write(const Packet& q, Packet& r)
    {
        const auto device{ q.arguments[0] };
        const auto offset{ q.arguments[1] };
        const auto count{ q.arguments[2] };
        auto bytes{ q.data };
        if (q.operation == Operation::MediaErase) {
            bytes.fill(ERASED);
        }
        else {
            if (q.size != count) {
                r.status = EINVAL;
                return;
            }
            if (!device && !can_program(m_fd[device], offset, std::span{ bytes }.first(count))) {
                r.status = EIO;
                return;
            }
        }
        if (pwrite(m_fd[device], bytes.data(), count, static_cast<off_t>(offset)) !=
            static_cast<ssize_t>(count)) {
            r.status = EIO;
        }
    }
    void Media::execute(const Packet& q, Packet& r)
    {
        const auto device{ q.arguments[0] };
        const auto offset{ q.arguments[1] };
        const auto count{ q.arguments[2] };
        if (device > 1) {
            r.status = EINVAL;
            return;
        }
        open(static_cast<unsigned>(device));
        if (q.operation == Operation::MediaInfo) {
            r.arguments = {
                FORMATS[device].bytes, m_created[device], BLOCK_BYTES, device ? BLOCK_BYTES : ERASE_BYTES
            };
            return;
        }
        if (q.operation == Operation::MediaFlush) {
            if (fsync(m_fd[device])) {
                r.status = EIO;
            }
            return;
        }
        if (count > PAYLOAD_BYTES || offset > FORMATS[device].bytes ||
            count > FORMATS[device].bytes - offset) {
            r.status = EINVAL;
            return;
        }
        if (q.operation == Operation::MediaRead) {
            if (pread(m_fd[device], r.data.data(), count, static_cast<off_t>(offset)) !=
                static_cast<ssize_t>(count)) {
                r.status = EIO;
            }
            else {
                r.size = static_cast<std::uint32_t>(count);
            }
        }
        else {
            write(q, r);
        }
    }
}
