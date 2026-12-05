#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

namespace runtime::diagnostics
{
    inline constexpr std::size_t THREAD_NAME_BYTES{ 32 };
    enum class Allocator : std::uint8_t
    {
        Newlib,
        Glibc,
        Sanitizer
    };

#if defined(__linux__)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
    inline constexpr auto LOCAL_ALLOCATOR{ Allocator::Sanitizer };
#else
    inline constexpr auto LOCAL_ALLOCATOR{ Allocator::Glibc };
#endif
#else
    inline constexpr auto LOCAL_ALLOCATOR{ Allocator::Newlib };
#endif

    struct HeapInfo
    {
        std::uint64_t capacity{}; // Zero means a dynamically sized host heap.
        std::uint64_t reserved{};
        std::uint64_t used{};
        std::uint64_t available{};
        std::uint64_t releasable{};
        std::uint64_t free_blocks{};
        std::uint64_t mapped_regions{};
        std::uint64_t mapped_bytes{};
        Allocator allocator{};
    };

    struct ThreadInfo
    {
        std::array<char, THREAD_NAME_BYTES> name{}; // NUL-terminated; overlong names end in '~'.
        std::uint32_t prio{};
        std::uint32_t stack_size{};
        std::uint32_t current_stack_usage{};
        std::uint32_t peak_stack_usage{};
    };

    [[nodiscard]] HeapInfo heap() noexcept;
    // The returned name belongs to the calling thread.
    [[nodiscard]] std::string_view current_thread_name() noexcept;

    // The callback runs with the scheduler locked. It must not block, allocate, or retain the entry.
    // Returns the total registered thread count, including entries past the caller's limit.
    [[nodiscard]] std::uint32_t visit_stacks(
      std::size_t limit,
      std::function_ref<void(std::uintptr_t, const ThreadInfo&) noexcept> visitor) noexcept;
}
