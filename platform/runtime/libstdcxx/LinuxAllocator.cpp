#include <csignal>
#include <cstddef>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <pthread.h>
#include <tx_api.h>

namespace
{
    // The POSIX port preempts ThreadX workers with SIGUSR1. A suspended worker
    // holding a native allocator lock cannot run while a higher-priority
    // ThreadX worker waits on that lock. Defer that signal across the host call.
    class AllocatorCall final
    {
      public:
        AllocatorCall() noexcept
        {
            if (m_worker) {
                sigset_t suspend{};
                sigemptyset(&suspend);
                sigaddset(&suspend, SIGUSR1);
                if (pthread_sigmask(SIG_BLOCK, &suspend, &m_previous) != 0) {
                    std::abort();
                }
            }
        }
        ~AllocatorCall()
        {
            if (m_worker && pthread_sigmask(SIG_SETMASK, &m_previous, nullptr) != 0) {
                std::abort();
            }
        }
        AllocatorCall(const AllocatorCall&) = delete;
        auto operator=(const AllocatorCall&) -> AllocatorCall& = delete;
        AllocatorCall(AllocatorCall&&) = delete;
        auto operator=(AllocatorCall&&) -> AllocatorCall& = delete;

      private:
        const bool m_worker{ _tx_linux_threadx_thread != 0 };
        sigset_t m_previous{};
    };
}

// GNU ld wraps references from the firmware executable and its static archives.
// The real symbol retains its signed/unsigned size, alignment, new-handler,
// exception and sanitizer semantics. Native shared libraries retain their own ABI.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming,cppcoreguidelines-macro-usage)
#define GUARD_ALLOCATOR(result, symbol, parameters, arguments)                                               \
    extern "C" result __real_##symbol parameters;                                                            \
    extern "C" result __wrap_##symbol parameters                                                             \
    {                                                                                                        \
        const AllocatorCall guard{};                                                                         \
        return __real_##symbol arguments;                                                                    \
    }

using std::size_t;
GUARD_ALLOCATOR(void*, malloc, (size_t size), (size))
GUARD_ALLOCATOR(void*, calloc, (size_t count, size_t size), (count, size))
GUARD_ALLOCATOR(void*, realloc, (void* pointer, size_t size), (pointer, size))
GUARD_ALLOCATOR(void, free, (void* pointer), (pointer))
GUARD_ALLOCATOR(void*, aligned_alloc, (size_t alignment, size_t size), (alignment, size))
GUARD_ALLOCATOR(int, posix_memalign, (void** out, size_t alignment, size_t size), (out, alignment, size))
GUARD_ALLOCATOR(struct mallinfo2, mallinfo2, (), ())

// The shared libstdc++ operators invoke libc internally, so guard their
// public entry points as well. These are the Itanium ABI operator spellings.
#define GUARD_NEW(symbol)                                                                                    \
    GUARD_ALLOCATOR(void*, symbol, (size_t size), (size))                                                    \
    GUARD_ALLOCATOR(void*, symbol##RKSt9nothrow_t, (size_t size, const std::nothrow_t& tag), (size, tag))    \
    GUARD_ALLOCATOR(void*, symbol##St11align_val_t, (size_t size, std::align_val_t align), (size, align))    \
    GUARD_ALLOCATOR(void*,                                                                                   \
                    symbol##St11align_val_tRKSt9nothrow_t,                                                   \
                    (size_t size, std::align_val_t align, const std::nothrow_t& tag),                        \
                    (size, align, tag))
#define GUARD_DELETE(symbol, sized)                                                                          \
    GUARD_ALLOCATOR(void, symbol, (void* pointer), (pointer))                                                \
    GUARD_ALLOCATOR(void, sized, (void* pointer, size_t size), (pointer, size))                              \
    GUARD_ALLOCATOR(                                                                                         \
      void, symbol##RKSt9nothrow_t, (void* pointer, const std::nothrow_t& tag), (pointer, tag))              \
    GUARD_ALLOCATOR(                                                                                         \
      void, symbol##St11align_val_t, (void* pointer, std::align_val_t align), (pointer, align))              \
    GUARD_ALLOCATOR(void,                                                                                    \
                    sized##St11align_val_t,                                                                  \
                    (void* pointer, size_t size, std::align_val_t align),                                    \
                    (pointer, size, align))                                                                  \
    GUARD_ALLOCATOR(void,                                                                                    \
                    symbol##St11align_val_tRKSt9nothrow_t,                                                   \
                    (void* pointer, std::align_val_t align, const std::nothrow_t& tag),                      \
                    (pointer, align, tag))

#if __SIZEOF_SIZE_T__ == 8
// The ICC allocation-counting test supplies its own scalar-new observer.
extern "C" [[gnu::weak]] void* __wrap__Znwm(size_t size);
GUARD_NEW(_Znwm)
GUARD_NEW(_Znam)
GUARD_DELETE(_ZdlPv, _ZdlPvm)
GUARD_DELETE(_ZdaPv, _ZdaPvm)
#else
GUARD_NEW(_Znwj)
GUARD_NEW(_Znaj)
GUARD_DELETE(_ZdlPv, _ZdlPvj)
GUARD_DELETE(_ZdaPv, _ZdaPvj)
#endif
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming,cppcoreguidelines-macro-usage)
