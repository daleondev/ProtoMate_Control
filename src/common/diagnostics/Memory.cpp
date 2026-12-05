#include "Memory.hpp"
#include "profiling/Trace.h"

#include <limits>
#include <stdexcept>

#if defined(PNM_PLATFORM_LINUX)
#include "hal/util/Core.hpp"
#endif

namespace diagnostics
{
    MemorySnapshot collect_memory(MemoryQuery query)
    {
        MemorySnapshot result{};
        result.query = query;
#if defined(PNM_PLATFORM_LINUX)
        result.shared_runtime = hal::util::executing_core() == hal::util::Core::Host;
#endif
        switch (query) {
            case MemoryQuery::Heap:
                result.heap = runtime::diagnostics::heap();
                break;
            case MemoryQuery::Stack:
                result.stack.total = runtime::diagnostics::visit_stacks(
                  result.stack.threads.size(), [&](std::uintptr_t, const ThreadInfo& info) noexcept {
                    result.stack.threads[result.stack.count++] = info;
                });
                break;
            default:
                throw std::invalid_argument("Unknown memory diagnostic query");
        }
        return result;
    }

    void sample_profiling_memory()
    {
        const auto heap{ runtime::diagnostics::heap() };
        profile_heap(static_cast<std::uint32_t>(heap.available), static_cast<std::uint32_t>(heap.used));
#if defined(PROTOMATE_PROFILING)
        if (profile_status().state != PROFILE_RECORDING) {
            return;
        }
        static_cast<void>(runtime::diagnostics::visit_stacks(
          std::numeric_limits<std::size_t>::max(), [](std::uintptr_t id, const ThreadInfo& thread) noexcept {
            profile_stack(id, thread.name.data(), thread.prio, thread.stack_size, thread.peak_stack_usage);
        }));
#endif
    }
}
