#pragma once

#include "runtime/diagnostics.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace diagnostics
{
    using runtime::diagnostics::Allocator;
    using runtime::diagnostics::HeapInfo;
    using runtime::diagnostics::LOCAL_ALLOCATOR;
    using runtime::diagnostics::THREAD_NAME_BYTES;
    using runtime::diagnostics::ThreadInfo;

    inline constexpr std::size_t THREAD_CAPACITY{ 32 };
    enum class MemoryQuery : std::uint8_t
    {
        Heap,
        Stack
    };
    constexpr std::string_view allocator_name(Allocator allocator)
    {
        switch (allocator) {
            case Allocator::Newlib:
                return "Newlib";
            case Allocator::Glibc:
                return "glibc";
            case Allocator::Sanitizer:
                return "Sanitizer";
        }
        return "Unknown allocator";
    }

    // Value-only snapshots shared by the local CLI and the IO diagnostic service.
    // Fixed bounds keep the complete response below one ICC frame (2048 bytes).
    struct StackInfo
    {
        std::array<ThreadInfo, THREAD_CAPACITY> threads{};
        std::uint32_t count{};
        std::uint32_t total{}; // Report omitted threads explicitly if the bound is exceeded.
    };

    struct MemorySnapshot
    {
        HeapInfo heap{};
        StackInfo stack{};
        MemoryQuery query{};
        bool shared_runtime{}; // Host component tests may run both applications in one runtime.
    };

    // Thread context only. Collection and transport never format console output.
    [[nodiscard]] MemorySnapshot collect_memory(MemoryQuery query);
    // Periodic recorder sampling: visit one thread at a time, without placing
    // the full IPC response (32 thread records) on the collector's stack.
    void sample_profiling_memory();
}
