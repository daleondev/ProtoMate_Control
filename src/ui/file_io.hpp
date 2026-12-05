#pragma once

#include <array>
#include <cerrno>
#include <expected>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace ui
{
    // Configuration and reports come from editable media. Bound the allocation even
    // when a file grows after its size was checked.
    inline auto read_text_file(const std::filesystem::path& path, std::size_t limit)
      -> std::expected<std::string, int>
    {
        std::error_code error{};
        const auto size{ std::filesystem::file_size(path, error) };
        if (error || size > limit) {
            return std::unexpected{ error ? error.value() : EFBIG };
        }
        std::ifstream file{};
        file.rdbuf()->pubsetbuf(nullptr, 0); // Bulk reads use the caller's chunk.
        file.open(path, std::ios::binary);
        if (!file) {
            return std::unexpected{ errno ? errno : EIO };
        }
        std::string text{};
        text.reserve(static_cast<std::size_t>(size));
        constexpr std::size_t chunk_bytes{ 256 };
        std::array<char, chunk_bytes> chunk{};
        while (file.read(chunk.data(), chunk.size()) || file.gcount() > 0) {
            const auto count{ static_cast<std::size_t>(file.gcount()) };
            if (count > limit - text.size()) {
                return std::unexpected{ EFBIG };
            }
            text.append(chunk.data(), count);
        }
        if (file.bad() || !file.eof()) {
            return std::unexpected{ errno ? errno : EIO };
        }
        return text;
    }

    inline int write_text_file(const std::filesystem::path& path,
                               std::string_view text,
                               bool exclusive = false)
    {
        const auto mode{ exclusive ? std::ios::noreplace : std::ios::trunc };
        std::ofstream file{};
        file.rdbuf()->pubsetbuf(nullptr, 0); // The document already occupies one contiguous buffer.
        file.open(path, std::ios::binary | mode);
        if (!file) {
            return errno ? errno : EIO;
        }
        if (!file.write(text.data(), static_cast<std::streamsize>(text.size()))) {
            return errno ? errno : EIO;
        }
        // The runtime's writable close commits both FileX contents and directory metadata.
        file.close();
        return file ? 0 : (errno ? errno : EIO);
    }
}
