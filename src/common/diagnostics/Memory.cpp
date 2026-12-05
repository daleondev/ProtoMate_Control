#include "Memory.hpp"
#include "profiling/Trace.h"

#include <algorithm>
#include <cstddef>
#include <malloc.h>
#include <stdexcept>
#include <tx_api.h>
#include <tx_thread.h>

#if defined(PNM_PLATFORM_LINUX)
#include "hal/util/Core.hpp"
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

namespace diagnostics
{
    namespace
    {
        HeapInfo collect_heap()
        {
            HeapInfo result{};
            result.allocator = LOCAL_ALLOCATOR;
#if defined(PNM_PLATFORM_LINUX)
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
            result.capacity = limit - base;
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

        void copy_thread(TX_THREAD& thread, ThreadInfo& result)
        {
#if defined(PNM_PLATFORM_LINUX)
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

        void collect_stacks(StackInfo& result)
        {
            // Protect the created-thread list and copy names while their owners
            // cannot exit/delete them. No allocation, formatting or transport here.
            TX_INTERRUPT_SAVE_AREA
            TX_DISABLE
            result.total = static_cast<std::uint32_t>(_tx_thread_created_count);
            auto* thread{ _tx_thread_created_ptr };
            const auto count{ std::min<std::size_t>(result.total, result.threads.size()) };
            for (std::size_t index{}; thread != nullptr && index < count; ++index) {
                copy_thread(*thread, result.threads[index]);
                ++result.count;
                thread = thread->tx_thread_created_next;
            }
            TX_RESTORE
        }
    }

    MemorySnapshot collect_memory(MemoryQuery query)
    {
        MemorySnapshot result{};
        result.query = query;
#if defined(PNM_PLATFORM_LINUX)
        result.shared_runtime = hal::util::executing_core() == hal::util::Core::Host;
#endif
        switch (query) {
            case MemoryQuery::Heap:
                result.heap = collect_heap();
                break;
            case MemoryQuery::Stack:
                collect_stacks(result.stack);
                break;
            default:
                throw std::invalid_argument("Unknown memory diagnostic query");
        }
        return result;
    }

    void sample_profiling_memory()
    {
        const auto heap{ collect_heap() };
        profile_heap(static_cast<std::uint32_t>(heap.available), static_cast<std::uint32_t>(heap.used));
#if defined(PROTOMATE_PROFILING)
        if (profile_status().state != PROFILE_RECORDING) {
            return;
        }
        TX_INTERRUPT_SAVE_AREA
        TX_DISABLE
        auto* thread{ _tx_thread_created_ptr };
        const auto count{ _tx_thread_created_count };
        for (ULONG i = 0; thread != nullptr && i < count; ++i) {
            ThreadInfo entry{};
            copy_thread(*thread, entry);
            // Inspect linker/ThreadX stack addresses; numerical bounds are checked before use.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            profile_stack(reinterpret_cast<std::uintptr_t>(thread),
                          entry.name.data(),
                          entry.prio,
                          entry.stack_size,
                          entry.peak_stack_usage);
            thread = thread->tx_thread_created_next;
        }
        TX_RESTORE
#endif
    }
}
