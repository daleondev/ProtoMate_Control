#include "diagnostics.hpp"

#include <algorithm>
#include <cstddef>
#include <malloc.h>
#include <tx_api.h>
#include <tx_thread.h>

#if defined(__linux__)
#include "tx_thread_stack_info.hpp"
#if __has_include(<sanitizer/allocator_interface.h>)
#include <sanitizer/allocator_interface.h>
#else
// GCC's sanitizer runtime exports these APIs without installing LLVM's allocator header.
extern "C" {
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
std::size_t __sanitizer_get_current_allocated_bytes();
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
std::size_t __sanitizer_get_heap_size();
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
std::size_t __sanitizer_get_free_bytes();
}
#endif
#else
extern "C" {
// Required newlib/linker ABI symbol. NOLINTNEXTLINE(bugprone-reserved-identifier)
extern std::byte __HeapBase;
// Required newlib/linker ABI symbol. NOLINTNEXTLINE(bugprone-reserved-identifier)
extern std::byte __HeapLimit;
}
#endif

namespace runtime::diagnostics
{
    HeapInfo heap() noexcept
    {
        HeapInfo result{};
        result.allocator = LOCAL_ALLOCATOR;
#if defined(__linux__)
        if constexpr (LOCAL_ALLOCATOR == Allocator::Sanitizer) {
            result.reserved = __sanitizer_get_heap_size();
            result.used = __sanitizer_get_current_allocated_bytes();
            result.available = __sanitizer_get_free_bytes();
            return result;
        }
        const auto info{ ::mallinfo2() };
        result.reserved = info.arena + info.hblkhd;
        result.used = info.uordblks + info.hblkhd;
        result.available = info.fordblks;
#else
        const auto info{ ::mallinfo() };
        // These linker symbols denote addresses, not an array object.
        // Inspect linker/ThreadX stack addresses; numerical bounds are checked before use.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto base{ reinterpret_cast<std::uintptr_t>(&__HeapBase) };
        // Inspect linker/ThreadX stack addresses; numerical bounds are checked before use.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto limit{ reinterpret_cast<std::uintptr_t>(&__HeapLimit) };
        result.capacity = limit >= base ? limit - base : 0U;
        result.reserved = info.arena;
        result.used = info.uordblks;
        result.available =
          info.fordblks + (result.reserved < result.capacity ? result.capacity - result.reserved : 0U);
#endif
        result.releasable = info.keepcost;
        result.free_blocks = info.ordblks;
        result.mapped_regions = info.hblks;
        result.mapped_bytes = info.hblkhd;
        return result;
    }

    namespace
    {
        void copy_thread(TX_THREAD& thread, ThreadInfo& result)
        {
#if defined(__linux__)
            _tx_linux_thread_stack_refresh(&thread);
#endif
            if (const auto* name{ thread.tx_thread_name }; name != nullptr) {
                std::size_t length{};
                while (length + 1 < result.name.size() && name[length] != '\0') {
                    result.name[length] = name[length];
                    ++length;
                }
                if (length + 1 == result.name.size() && name[length] != '\0') {
                    result.name[length - 1] = '~';
                }
            }
            result.prio = thread.tx_thread_priority;
            result.stack_size = static_cast<std::uint32_t>(thread.tx_thread_stack_size);
            // Inspect linker/ThreadX stack addresses; numerical bounds are checked before use.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            const auto top{ reinterpret_cast<std::uintptr_t>(thread.tx_thread_stack_end) + 1U };
            // Inspect linker/ThreadX stack addresses; numerical bounds are checked before use.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            auto current{ reinterpret_cast<std::uintptr_t>(thread.tx_thread_stack_ptr) };
#if defined(__arm__) || defined(__thumb__)
            // The running thread's saved pointer describes its last context switch.
            if (&thread == _tx_thread_current_ptr) {
                asm volatile("mrs %0, psp" : "=r"(current));
            }
#endif
            const auto used{ [top, size = result.stack_size](std::uintptr_t pointer) {
                return static_cast<std::uint32_t>(
                  pointer < top ? std::min<std::uintptr_t>(top - pointer, size) : 0U);
            } };
            result.current_stack_usage = used(current);
            result.peak_stack_usage = result.current_stack_usage;
#if defined(TX_ENABLE_STACK_CHECKING)
            // Inspect linker/ThreadX stack addresses; numerical bounds are checked before use.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            auto peak{ reinterpret_cast<std::uintptr_t>(thread.tx_thread_stack_highest_ptr) };
            // Inspect linker/ThreadX stack addresses; numerical bounds are checked before use.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            const auto bottom{ reinterpret_cast<std::uintptr_t>(thread.tx_thread_stack_start) };
            if (current >= bottom && current < top && (peak == 0U || current < peak)) {
                // Inspect linker/ThreadX stack addresses; numerical bounds are checked before use.
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
                thread.tx_thread_stack_highest_ptr = reinterpret_cast<void*>(current);
                peak = current;
            }
            if (peak != 0U) {
                result.peak_stack_usage = std::max(result.peak_stack_usage, used(peak));
            }
#endif
        }

    }

    std::string_view current_thread_name() noexcept
    {
        const auto* thread{ tx_thread_identify() };
        return thread && thread->tx_thread_name ? std::string_view{ thread->tx_thread_name }
                                                : std::string_view{};
    }

    std::uint32_t visit_stacks(
      std::size_t limit,
      std::function_ref<void(std::uintptr_t, const ThreadInfo&) noexcept> visitor) noexcept
    {
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
        const auto total{ static_cast<std::uint32_t>(_tx_thread_created_count) };
        auto* thread{ _tx_thread_created_ptr };
        const auto count{ std::min<std::size_t>(total, limit) };
        for (std::size_t i{}; thread && i < count; ++i) {
            ThreadInfo entry{};
            copy_thread(*thread, entry);
            // The profiler uses the native thread address as its opaque identifier.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            visitor(reinterpret_cast<std::uintptr_t>(thread), entry);
            thread = thread->tx_thread_created_next;
        }
        TX_RESTORE
        return total;
    }
}
