#pragma once

#include <cerrno>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace runtime::filex::detail
{
    // FileX has one directory cursor per medium. An open POSIX directory
    // stream owns its snapshot so other streams can iterate independently.
    class DirectorySnapshot
    {
      public:
        struct Entry
        {
            std::string_view name;
            bool directory;
        };

        [[nodiscard]] int append(std::string_view name, bool directory) noexcept
        {
            // Records hold a type byte, the name and a NUL. Growing the buffer
            // once leaves the previous snapshot intact on allocation failure.
            const auto start{ m_entries.size() };
            constexpr std::size_t overhead{ 2 };
            if (m_entries.max_size() - start < overhead ||
                name.size() > m_entries.max_size() - start - overhead) {
                return ENOMEM;
            }
            try {
                m_entries.resize(start + name.size() + overhead);
            } catch (...) {
                return ENOMEM;
            }
            m_entries[start] = static_cast<char>(directory);
            name.copy(m_entries.data() + start + 1U, name.size());
            return 0;
        }

        [[nodiscard]] std::optional<Entry> next() noexcept
        {
            if (m_offset == m_entries.size()) {
                return std::nullopt;
            }
            const auto* record{ m_entries.data() + m_offset };
            const std::string_view name{ record + 1 };
            m_offset += name.size() + 2U;
            ++m_position;
            return Entry{ .name = name, .directory = *record != 0 };
        }

        [[nodiscard]] long position() const noexcept { return m_position; }

        void seek(long index) noexcept
        {
            if (index < 0) {
                index = 0;
            }
            if (index < m_position) {
                m_position = 0;
                m_offset = 0;
            }
            while (m_position < index && next()) {
            }
            m_position = index;
        }

      private:
        std::vector<char> m_entries;
        std::size_t m_offset{};
        long m_position{};
    };
}
