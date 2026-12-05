#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>

namespace runtime::filesystem
{
    // Controller operations with requirements beyond std::filesystem. All return zero or an errno.
    inline constexpr std::size_t MAXIMUM_PATH{ 256 };
    // Reject traversal above the mounted namespace and retain the controller's path length bound.
    [[nodiscard]] int normalize_path(const char* path, std::span<char, MAXIMUM_PATH> output) noexcept;
    // These checks and mutations take place under the same volume lock.
    [[nodiscard]] int rename_if_absent(const char* from, const char* to) noexcept;
    [[nodiscard]] int remove_file(const char* path) noexcept;
    // Rotation budgets need the allocation unit as well as the available byte count.
    [[nodiscard]] int available_space(const char* path,
                                      std::uint64_t& bytes,
                                      std::uint64_t* allocation_unit = nullptr) noexcept;

    using EntryVisitor =
      std::function_ref<int(std::string_view name, std::uint64_t size, bool directory) noexcept>;
    // Visits entries one at a time under the volume lock. The callback may return an errno to stop.
    [[nodiscard]] int visit_directory(const char* path, EntryVisitor visit) noexcept;
}
