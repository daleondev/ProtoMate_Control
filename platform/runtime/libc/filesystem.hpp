#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace runtime::filex
{
    constexpr std::size_t MAXIMUM_PATH{ 256U };
    constexpr std::size_t MAXIMUM_OPEN_FILES{ 16U };
    constexpr std::size_t MAXIMUM_OPEN_DIRECTORIES{ 8U };

    struct EntryInformation
    {
        std::uint64_t size{};
        std::uint32_t attributes{};
        std::uint16_t year{};
        std::uint8_t month{};
        std::uint8_t day{};
        std::uint8_t hour{};
        std::uint8_t minute{};
        std::uint8_t second{};
    };

    [[nodiscard]] auto initialized() noexcept -> bool;
    [[nodiscard]] auto normalize_path(const char* path, std::span<char, MAXIMUM_PATH> output) noexcept -> int;
    // Expand existing FileX names (including FAT short aliases) and retain any missing suffix.
    [[nodiscard]] auto weakly_canonical_path(const char* path, std::span<char, MAXIMUM_PATH> output) noexcept
      -> int;
    [[nodiscard]] auto information(const char* path, EntryInformation& result) noexcept -> int;
    // Called with the registry locked; return an errno to stop. The name is valid only in the callback.
    using EntryVisitor = int (*)(void*, std::string_view, std::uint64_t size, bool directory) noexcept;
    [[nodiscard]] auto visit_directory(const char* path, EntryVisitor visit, void* context) noexcept -> int;
    // Returns EEXIST when the destination already has a directory entry.
    [[nodiscard]] auto rename_if_absent(const char* from, const char* to) noexcept -> int;
    [[nodiscard]] auto available_space(std::uint64_t& bytes) noexcept -> int;
    [[nodiscard]] auto available_space(const char* path,
                                       std::uint64_t& bytes,
                                       std::uint64_t* allocation_unit = nullptr) noexcept -> int;
    [[nodiscard]] auto current_path(std::span<char, MAXIMUM_PATH> output) noexcept -> int;
    [[nodiscard]] auto set_current_path(const char* path) noexcept -> int;
}

extern "C" void runtime_filex_initialize();
