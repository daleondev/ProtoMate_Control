#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <istream>
#include <ostream>
#include <streambuf>

namespace ui::cli::filesystem
{
#if PROTOMATE_CLI_FILEX
    namespace detail
    {
        class FileBuffer final : public std::streambuf
        {
          public:
            FileBuffer(const std::filesystem::path& path, int flags);
            FileBuffer(const FileBuffer&) = delete;
            FileBuffer& operator=(const FileBuffer&) = delete;
            FileBuffer(FileBuffer&&) = delete;
            FileBuffer& operator=(FileBuffer&&) = delete;
            ~FileBuffer() override;
            [[nodiscard]] bool isOpen() const { return m_descriptor >= 0; }
            [[nodiscard]] int close();

          private:
            int_type underflow() override;
            int_type overflow(int_type character) override;
            int sync() override;

            static constexpr std::size_t BUFFER_BYTES{ 256 };
            std::array<char, BUFFER_BYTES> m_bytes{};
            int m_descriptor{ -1 };
            int m_error{};
        };
    }

#endif

    template<class Stream>
    class FileStream : public Stream
    {
      public:
        [[nodiscard]] bool isOpen() const;
        void close();

      protected:
        FileStream(const std::filesystem::path& path, int flags);

      private:
#if PROTOMATE_CLI_FILEX
        detail::FileBuffer m_buffer;
#endif
    };

    class InputFile final : public FileStream<std::istream>
    {
      public:
        explicit InputFile(const std::filesystem::path& path);
    };

    class OutputFile final : public FileStream<std::ostream>
    {
      public:
        OutputFile(const std::filesystem::path& path, bool append, bool exclusive = false);
    };
}
