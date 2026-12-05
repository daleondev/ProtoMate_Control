#include "tx_thread_stack_info.hpp"
#include "tx_thread.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <pthread.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace tx::linux
{
    namespace
    {
        auto& live_count() noexcept
        {
            static constinit std::atomic_size_t count{};
            return count;
        }

        auto& registered_thread() noexcept
        {
            static_assert(std::atomic<TX_THREAD*>::is_always_lock_free);
            static thread_local constinit std::atomic<TX_THREAD*> thread{};
            return thread;
        }

        struct Unmap
        {
            std::size_t bytes;
            void operator()(std::byte* base) const noexcept { munmap(base, bytes); }
        };

        struct StackInfo
        {
            using Mapping = std::unique_ptr<std::byte, Unmap>;
            struct Sizes
            {
                std::size_t host, guard, signal;
            };
            Mapping mapping;
            std::size_t guard_size, host_size;
            std::vector<std::byte> signal_stack;
            std::atomic_uintptr_t baseline{};
            static_assert(std::atomic_uintptr_t::is_always_lock_free);

            explicit StackInfo(Sizes sizes)
              : mapping{ map(sizes.host, sizes.guard) }
              , guard_size{ sizes.guard }
              , host_size{ sizes.host }
              , signal_stack{ sizes.signal }
            {
                live_count().fetch_add(1, std::memory_order_relaxed);
            }
            ~StackInfo() { live_count().fetch_sub(1, std::memory_order_relaxed); }
            StackInfo(const StackInfo&) = delete;
            StackInfo& operator=(const StackInfo&) = delete;
            StackInfo(StackInfo&&) = delete;
            StackInfo& operator=(StackInfo&&) = delete;

            [[nodiscard]] std::byte* base() const noexcept { return mapping.get() + guard_size; }

            static Mapping map(std::size_t bytes, std::size_t guard)
            {
                // pthread_attr_setstack disables pthread's own guard. Protect the
                // lower page so an exhausted native stack cannot overwrite a neighbour.
                const auto total{ bytes + guard };
                auto* address{ mmap(nullptr, total, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) };
                if (address == MAP_FAILED) {
                    throw std::bad_alloc{};
                }
                Mapping mapping{ static_cast<std::byte*>(address), Unmap{ total } };
                if (mprotect(mapping.get() + guard, bytes, PROT_READ | PROT_WRITE) != 0) {
                    throw std::bad_alloc{};
                }
                return mapping;
            }

            static StackInfo* of(const TX_THREAD* thread) noexcept
            {
                return thread ? static_cast<StackInfo*>(thread->tx_thread_extension_ptr) : nullptr;
            }
        };

        UINT prepare(TX_THREAD* thread)
        {
            if (!thread) {
                return TX_PTR_ERROR;
            }
            const auto page{ sysconf(_SC_PAGESIZE) };
            const auto minimum{ PTHREAD_STACK_MIN };
            const auto signal_bytes{ SIGSTKSZ };
            if (!thread->tx_thread_stack_size || page <= 0 || minimum <= 0 || signal_bytes <= 0) {
                return TX_SIZE_ERROR;
            }
            const auto alignment{ static_cast<std::size_t>(page) };
            // Hosted FileX calls into the simulated device and the pthread ABI
            // have their own frames. Keep that overhead outside the requested
            // firmware budget; stack diagnostics still use the logical bounds.
            constexpr std::size_t host_call_headroom{ 64UZ * 1024UZ };
            const auto extra{ std::max(static_cast<std::size_t>(minimum), host_call_headroom) +
                              sizeof(ULONG) };
            const auto requested{ static_cast<std::size_t>(thread->tx_thread_stack_size) };
            if (!std::has_single_bit(alignment) ||
                requested > std::numeric_limits<std::size_t>::max() - extra - (alignment - 1) - alignment) {
                return TX_SIZE_ERROR;
            }
            auto bytes{ requested + extra };
#if __has_feature(address_sanitizer)
            // Instrumented functions require more native stack; the logical ThreadX limit stays unchanged.
            constexpr std::size_t sanitizer_stack_minimum{ 1024U * 1024U };
            bytes = std::max(bytes, sanitizer_stack_minimum);
#endif
            bytes = (bytes + alignment - 1) & ~(alignment - 1);
            try {
                const StackInfo::Sizes sizes{ .host = bytes,
                                              .guard = alignment,
                                              .signal = static_cast<std::size_t>(signal_bytes) };
                auto replacement{ std::make_unique<StackInfo>(sizes) };
                // On reset the port has joined the preceding pthread. Keep its storage if allocation fails.
                std::unique_ptr<StackInfo> previous{ StackInfo::of(thread) };
                thread->tx_thread_extension_ptr = replacement.release();
            } catch (const std::bad_alloc&) {
                return TX_NO_MEMORY;
            }
            return TX_SUCCESS;
        }

        std::uintptr_t stack_pointer() noexcept
        {
            std::uintptr_t pointer{};
            __asm__ volatile("movq %%rsp, %0" : "=r"(pointer));
            return pointer;
        }

        std::uintptr_t address(const void* ptr) noexcept
        {
            // Compare native stack addresses numerically, including rejected addresses from another stack.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            return reinterpret_cast<std::uintptr_t>(ptr);
        }

        void update(TX_THREAD* thread, std::uintptr_t current, bool calibrate = false) noexcept
        {
            const auto* const start{ thread ? static_cast<std::byte*>(thread->tx_thread_stack_start)
                                            : nullptr };
            auto* const info{ StackInfo::of(thread) };
            if (!info || thread->tx_thread_id != TX_THREAD_ID || !start || !thread->tx_thread_stack_end) {
                return;
            }
            const auto base{ address(info->base()) };
            if (current < base || current - base >= info->host_size) {
                return;
            }
            const auto lower{ address(start) };
            const auto last{ address(thread->tx_thread_stack_end) };
            if (last < lower || last == std::numeric_limits<std::uintptr_t>::max()) {
                return;
            }
            constexpr auto word{ sizeof(ULONG) };
            constexpr std::uintptr_t mask{ alignof(ULONG) - 1 };
            const auto top{ (last + 1) & ~mask };
            // The port seeds stack_ptr two words below top and checks one word below high-water.
            if (top < lower || top - lower < 3 * word) {
                return;
            }
            const auto bottom{ lower + word };
            const auto high{ top - (2 * word) };

            if (calibrate) {
                info->baseline.store(current, std::memory_order_relaxed);
            }
            const auto baseline{ info->baseline.load(std::memory_order_relaxed) };
            if (!baseline) {
                return;
            }
            const auto depth{ baseline - std::min(baseline, current) };
            const auto logical{ std::max(bottom, (high - std::min(depth, high - bottom)) & ~mask) };
            auto* const ptr{ static_cast<std::byte*>(thread->tx_thread_stack_start) + (logical - lower) };

            // A suspend signal can interrupt a voluntary sample. Preserve the deepest observation.
            static_assert(std::atomic_ref<void*>::is_always_lock_free);
            std::atomic_ref{ thread->tx_thread_stack_ptr }.store(ptr, std::memory_order_relaxed);
#ifdef TX_ENABLE_STACK_CHECKING
            std::atomic_ref highest{ thread->tx_thread_stack_highest_ptr };
            if (calibrate) {
                highest.store(ptr, std::memory_order_relaxed);
            }
            else {
                auto* previous{ highest.load(std::memory_order_relaxed) };
                while ((!previous || logical < address(previous)) &&
                       !highest.compare_exchange_weak(previous, ptr, std::memory_order_relaxed)) {
                }
            }
#endif
        }
    }

    void refresh_all_threads_stack_info()
    {
        // Other pthreads publish their own stack pointer when ThreadX suspends them.
        _tx_linux_thread_stack_refresh(registered_thread().load(std::memory_order_relaxed));
    }
}

UINT _tx_linux_thread_stack_prepare_host(TX_THREAD* thread_ptr) { return tx::linux::prepare(thread_ptr); }

VOID* _tx_linux_thread_stack_host_base(TX_THREAD* thread_ptr)
{
    const auto* const info{ tx::linux::StackInfo::of(thread_ptr) };
    return info ? info->base() : nullptr;
}

size_t _tx_linux_thread_stack_host_size(TX_THREAD* thread_ptr)
{
    const auto* const info{ tx::linux::StackInfo::of(thread_ptr) };
    return info ? info->host_size : 0;
}

VOID _tx_linux_thread_stack_register(TX_THREAD* thread_ptr)
{
    tx::linux::registered_thread().store(thread_ptr, std::memory_order_relaxed);
}

VOID _tx_linux_thread_stack_unregister(VOID)
{
    tx::linux::registered_thread().store(nullptr, std::memory_order_relaxed);
}

VOID _tx_linux_thread_stack_enable_signal_altstack(TX_THREAD* thread_ptr)
{
    auto* const info{ tx::linux::StackInfo::of(thread_ptr) };
    if (!info) {
        return;
    }
    stack_t current{};
    if (sigaltstack(nullptr, &current) != 0) {
        std::abort();
    }
    if ((current.ss_flags & SS_DISABLE) != 0) {
        // Preserve an alternate stack already owned by the host runtime (including ASan).
        const stack_t alternate{ .ss_sp = info->signal_stack.data(),
                                 .ss_flags = 0,
                                 .ss_size = info->signal_stack.size() };
        if (sigaltstack(&alternate, nullptr) != 0) {
            std::abort();
        }
    }
}

VOID _tx_linux_thread_stack_calibrate(TX_THREAD* thread_ptr)
{
    tx::linux::update(thread_ptr, tx::linux::stack_pointer(), true);
}

VOID _tx_linux_thread_stack_capture_current(TX_THREAD* thread_ptr)
{
    tx::linux::update(thread_ptr, tx::linux::stack_pointer());
}

VOID _tx_linux_thread_stack_capture_signal_context(VOID* context)
{
    if (context) {
        const auto* const state{ static_cast<const ucontext_t*>(context) };
        tx::linux::update(tx::linux::registered_thread().load(std::memory_order_relaxed),
                          static_cast<std::uintptr_t>(state->uc_mcontext.gregs[REG_RSP]));
    }
}

VOID _tx_linux_thread_stack_refresh(TX_THREAD* thread_ptr)
{
    if (thread_ptr && thread_ptr->tx_thread_id == TX_THREAD_ID &&
        pthread_equal(thread_ptr->tx_thread_linux_thread_id, pthread_self())) {
        _tx_linux_thread_stack_capture_current(thread_ptr);
    }
}

VOID _tx_linux_thread_stack_release(TX_THREAD* thread_ptr)
{
    if (thread_ptr) {
        std::unique_ptr<tx::linux::StackInfo> released{ tx::linux::StackInfo::of(thread_ptr) };
        thread_ptr->tx_thread_extension_ptr = nullptr;
    }
}

size_t _tx_linux_thread_stack_live_count(VOID)
{
    return tx::linux::live_count().load(std::memory_order_relaxed);
}
