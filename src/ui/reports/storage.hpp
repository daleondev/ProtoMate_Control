#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>

namespace ui::reports::storage
{
    using Visitor =
      std::function_ref<int(std::string_view name, std::uint64_t size, bool directory) noexcept>;

    inline constexpr char DIRECTORY[]{ "/flash/reports" };
    inline constexpr std::size_t MAX_DOCUMENT{ 16UZ * 1024 };
    [[nodiscard]] int ensure_directory();
    [[nodiscard]] auto read(const char* path, std::size_t limit) -> std::expected<std::string, int>;
    [[nodiscard]] int write(const char* path, std::string_view text, bool exclusive);
    [[nodiscard]] int publish(const char* from, const char* to, bool replace);
    [[nodiscard]] int remove(const char* path);
    [[nodiscard]] auto free_space(std::uint64_t& allocation_unit) -> std::expected<std::uint64_t, int>;
    [[nodiscard]] int visit(Visitor callback);
}
