#include "FileStream.hpp"

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <system_error>
#include <utility>

#if PROTOMATE_CLI_FILEX
// Use the runtime's FileX descriptors on both the simulator and the board.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _open(const char*, int, ...);
extern "C" int _close(int);
extern "C" int _read(int, char*, int);
extern "C" int _write(int, const char*, int);
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)
#endif

namespace ui::cli::filesystem
{
#if PROTOMATE_CLI_FILEX
    namespace detail
    {
        FileBuffer::FileBuffer(const std::filesystem::path& path, int flags)
          // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
          : m_descriptor{ _open(path.c_str(), flags, S_IRUSR | S_IWUSR) }
        {
            if (isOpen() && flags != O_RDONLY) {
                setp(m_bytes.data(), m_bytes.data() + m_bytes.size());
            }
        }

        FileBuffer::~FileBuffer()
        {
            if (isOpen()) {
                static_cast<void>(close());
            }
        }

        auto FileBuffer::underflow() -> int_type
        {
            const int count{ _read(m_descriptor, m_bytes.data(), static_cast<int>(m_bytes.size())) };
            if (count < 0) {
                m_error = errno;
                throw std::system_error{ m_error, std::generic_category() };
            }
            if (count == 0) {
                return traits_type::eof();
            }
            setg(m_bytes.data(), m_bytes.data(), m_bytes.data() + count);
            return traits_type::to_int_type(*gptr());
        }

        int FileBuffer::sync()
        {
            if (m_error != 0) {
                errno = m_error;
                return -1;
            }
            for (const char* start{ pbase() }; start != pptr();) {
                const int written{ _write(m_descriptor, start, static_cast<int>(pptr() - start)) };
                if (written <= 0) {
                    m_error = written == 0 ? EIO : errno;
                    errno = m_error;
                    return -1;
                }
                start += written;
            }
            if (pbase() != nullptr) {
                setp(m_bytes.data(), m_bytes.data() + m_bytes.size());
            }
            return 0;
        }

        auto FileBuffer::overflow(int_type character) -> int_type
        {
            if (pbase() == nullptr || sync() != 0) {
                return traits_type::eof();
            }
            return traits_type::eq_int_type(character, traits_type::eof())
                     ? traits_type::not_eof(character)
                     : sputc(traits_type::to_char_type(character));
        }

        int FileBuffer::close()
        {
            const int flushed{ sync() };
            const int closed{ _close(std::exchange(m_descriptor, -1)) };
            setp(nullptr, nullptr);
            setg(nullptr, nullptr, nullptr);
            if (flushed != 0) {
                errno = m_error;
                return -1;
            }
            return closed;
        }
    }

    template<class Stream>
    FileStream<Stream>::FileStream(const std::filesystem::path& path, int flags)
      : Stream{ nullptr }
      , m_buffer{ path, flags }
    {
        this->rdbuf(&m_buffer);
        if (!isOpen()) {
            this->setstate(std::ios::failbit);
        }
    }

    template<class Stream>
    bool FileStream<Stream>::isOpen() const
    {
        return m_buffer.isOpen();
    }

    template<class Stream>
    void FileStream<Stream>::close()
    {
        if (m_buffer.close() != 0) {
            this->setstate(std::ios::badbit);
        }
    }

#else
    template<class Stream>
    FileStream<Stream>::FileStream(const std::filesystem::path&, int)
      : Stream{ nullptr }
    {
        errno = ENODEV;
    }
    template<class Stream>
    bool FileStream<Stream>::isOpen() const
    {
        return false;
    }
    template<class Stream>
    void FileStream<Stream>::close()
    {
        this->setstate(std::ios::badbit);
    }
#endif

    template class FileStream<std::istream>;
    template class FileStream<std::ostream>;

    InputFile::InputFile(const std::filesystem::path& path)
      : FileStream{ path, O_RDONLY }
    {
    }

    OutputFile::OutputFile(const std::filesystem::path& path, bool append, bool exclusive)
      : FileStream{ path, O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC) | (exclusive ? O_EXCL : 0) }
    {
    }
}
