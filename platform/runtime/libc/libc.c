#include "profiling/Trace.h"
#if defined(HAL_PLATFORM_LINUX)

void runtime_libc_initialize(void)
{
    /* The ThreadX Linux port represents every simulated ThreadX thread with a
     * pthread. glibc therefore supplies both internal locking and per-pthread
     * libc state without Newlib's retargeting hooks. */
}

#elif defined(HAL_PLATFORM_STM32)

#include "cpu_clock.h"
#include "hal/hal.hpp"

#include <sys/lock.h>
#include <sys/reent.h>

#include <tx_api.h>
#include <tx_thread.h>
#include <tx_timer.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Newlib's global reentrancy pointer is normally installed by ThreadX, but
 * C++ constructors run before tx_kernel_enter(). Make pre-main allocation
 * use Newlib's global state instead of passing a null reentrancy pointer into
 * malloc. The lock hooks below already treat this phase as single-threaded. */
static void runtime_libc_preinitialize(void) { _impure_ptr = &_impure_data; }

__attribute__((used, section(".preinit_array")))
// The linker retains this immutable function pointer in .preinit_array.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static void (*const RUNTIME_LIBC_PREINITIALIZER)(void) = runtime_libc_preinitialize;

/* Newlib deliberately keeps this type opaque, allowing the target to store
 * its native lock directly in each static and dynamically allocated object. */
struct __lock
{
    TX_MUTEX mutex;
    struct __lock* next;
    bool created;
    bool dynamic;
};
typedef struct __lock runtime_lock_t;

// Newlib C hooks share these mutable ThreadX locks; ThreadX retains writable name pointers.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
static CHAR arc4random_mutex_name[] = "Newlib arc4random";
static CHAR at_quick_exit_mutex_name[] = "Newlib quick exit";
static CHAR atexit_mutex_name[] = "Newlib atexit";
static CHAR dd_hash_mutex_name[] = "Newlib dtoa";
static CHAR env_mutex_name[] = "Newlib environment";
static CHAR malloc_mutex_name[] = "Newlib malloc";
static CHAR sfp_mutex_name[] = "Newlib stdio";
static CHAR tz_mutex_name[] = "Newlib timezone";
static CHAR dynamic_mutex_name[] = "Newlib dynamic";
static runtime_lock_t* startup_locks;
static runtime_lock_t* spare_locks;
static bool libc_locks_ready;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
static _Noreturn void libc_lock_failure(void)
{
    Error_Handler();
    for (;;) {
    }
}

static bool locking_required(void)
{
    if (__get_IPSR() != 0U) {
        /* Newlib calls may block and are forbidden from interrupt context. */
        libc_lock_failure();
    }

    const TX_THREAD* current_thread = tx_thread_identify();

    if (current_thread == TX_NULL) {
        /* Before the scheduler starts, execution is single-threaded. */
        return false;
    }

    if (!libc_locks_ready) {
        libc_lock_failure();
    }

    return true;
}

static void acquire_libc_lock(_LOCK_T lock, ULONG wait_option)
{
    if (!locking_required()) {
        return;
    }

    if (lock == NULL || !lock->created || tx_mutex_get(&lock->mutex, wait_option) != TX_SUCCESS) {
        libc_lock_failure();
    }
}

static int try_acquire_libc_lock(_LOCK_T lock)
{
    if (!locking_required()) {
        return 1;
    }

    if (lock == NULL || !lock->created) {
        libc_lock_failure();
    }

    const UINT status = tx_mutex_get(&lock->mutex, TX_NO_WAIT);
    if (status == TX_SUCCESS) {
        return 1;
    }
    if (status == TX_NOT_AVAILABLE) {
        return 0;
    }

    libc_lock_failure();
}

static void release_libc_lock(_LOCK_T lock)
{
    if (!locking_required()) {
        return;
    }

    if (lock == NULL || !lock->created || tx_mutex_put(&lock->mutex) != TX_SUCCESS) {
        libc_lock_failure();
    }
}

/* These are the lock sentinels exported by Newlib's default lock object.
 * Providing them here keeps that object (and its no-op lock functions) out of
 * the link while preserving the ABI expected by the rest of Newlib. */
// These mutable lock sentinels and their symbol names are fixed by Newlib.
// NOLINTBEGIN(bugprone-reserved-identifier,cppcoreguidelines-avoid-non-const-global-variables)
runtime_lock_t __lock___arc4random_mutex;
runtime_lock_t __lock___at_quick_exit_mutex;
runtime_lock_t __lock___atexit_recursive_mutex;
runtime_lock_t __lock___dd_hash_mutex;
runtime_lock_t __lock___env_recursive_mutex;
runtime_lock_t __lock___malloc_recursive_mutex;
runtime_lock_t __lock___sfp_recursive_mutex;
runtime_lock_t __lock___tz_mutex;

// NOLINTEND(bugprone-reserved-identifier,cppcoreguidelines-avoid-non-const-global-variables)
typedef struct
{
    runtime_lock_t* lock;
    CHAR* name;
} static_lock_definition_t;

static int create_lock(runtime_lock_t* lock, CHAR* name)
{
    if (tx_mutex_create(&lock->mutex, name, TX_INHERIT) != TX_SUCCESS) {
        return 1;
    }

    lock->created = true;
    return 0;
}

void runtime_libc_initialize(void)
{
    if (libc_locks_ready) {
        return;
    }

    static const static_lock_definition_t static_locks[] = {
        { &__lock___arc4random_mutex, arc4random_mutex_name },
        { &__lock___at_quick_exit_mutex, at_quick_exit_mutex_name },
        { &__lock___atexit_recursive_mutex, atexit_mutex_name },
        { &__lock___dd_hash_mutex, dd_hash_mutex_name },
        { &__lock___env_recursive_mutex, env_mutex_name },
        { &__lock___malloc_recursive_mutex, malloc_mutex_name },
        { &__lock___sfp_recursive_mutex, sfp_mutex_name },
        { &__lock___tz_mutex, tz_mutex_name },
    };

    for (size_t index = 0; index < sizeof(static_locks) / sizeof(static_locks[0]); ++index) {
        if (create_lock(static_locks[index].lock, static_locks[index].name) != 0) {
            libc_lock_failure();
        }
    }

    while (startup_locks != NULL) {
        runtime_lock_t* lock = startup_locks;
        startup_locks = lock->next;
        if (create_lock(lock, dynamic_mutex_name) != 0) {
            libc_lock_failure();
        }
    }
    libc_locks_ready = true;
}

void __retarget_lock_init(_LOCK_T* lock)
{
    if (lock == NULL) {
        libc_lock_failure();
    }
    (void)locking_required();
    if (libc_locks_ready) {
        const UINT posture = tx_interrupt_control(TX_INT_DISABLE);
        runtime_lock_t* spare = spare_locks;
        if (spare != NULL) {
            spare_locks = spare->next;
        }
        tx_interrupt_control(posture);
        if (spare != NULL) {
            *lock = spare;
            return;
        }
    }

    runtime_lock_t* const created = calloc(1U, sizeof(*created));
    if (created == NULL) {
        libc_lock_failure();
    }
    created->dynamic = true;
    if (!libc_locks_ready) {
        /* Global constructors run before the ThreadX mutex subsystem exists. */
        created->next = startup_locks;
        startup_locks = created;
    }
    else if (create_lock(created, dynamic_mutex_name) != 0) {
        libc_lock_failure();
    }
    *lock = created;
}

void __retarget_lock_init_recursive(_LOCK_T* lock) { __retarget_lock_init(lock); }

void __retarget_lock_close(_LOCK_T lock)
{
    if (lock == NULL) {
        libc_lock_failure();
    }

    const bool running = locking_required();
    if (!lock->dynamic) {
        return;
    }
    if (!libc_locks_ready) {
        runtime_lock_t** link = &startup_locks;
        while (*link != lock) {
            if (*link == NULL) {
                libc_lock_failure();
            }
            link = &(*link)->next;
        }
        *link = lock->next;
        free(lock);
        return;
    }

    /* Keep one reusable lock for repeated fopen/fclose. ThreadX also forbids
     * mutex deletion during kernel startup or from its timer thread. Locks
     * closed there stay available for the next open. Mask only the list update,
     * so neither the allocator nor ThreadX object management runs under it. */
    bool can_delete = running;
#ifndef TX_TIMER_PROCESS_IN_ISR
    can_delete = can_delete && tx_thread_identify() != &_tx_timer_thread;
#endif
    const UINT posture = tx_interrupt_control(TX_INT_DISABLE);
    if (spare_locks == NULL || !can_delete) {
        lock->next = spare_locks;
        spare_locks = lock;
        tx_interrupt_control(posture);
        return;
    }
    tx_interrupt_control(posture);
    if (tx_mutex_delete(&lock->mutex) != TX_SUCCESS) {
        libc_lock_failure();
    }
    free(lock);
}

void __retarget_lock_close_recursive(_LOCK_T lock) { __retarget_lock_close(lock); }

void __retarget_lock_acquire(_LOCK_T lock) { acquire_libc_lock(lock, TX_WAIT_FOREVER); }

void __retarget_lock_acquire_recursive(_LOCK_T lock) { __retarget_lock_acquire(lock); }

int __retarget_lock_try_acquire(_LOCK_T lock) { return try_acquire_libc_lock(lock); }

int __retarget_lock_try_acquire_recursive(_LOCK_T lock) { return __retarget_lock_try_acquire(lock); }

void __retarget_lock_release(_LOCK_T lock) { release_libc_lock(lock); }

void __retarget_lock_release_recursive(_LOCK_T lock) { __retarget_lock_release(lock); }

void runtime_libc_thread_create(TX_THREAD* thread_ptr)
{
    if (thread_ptr == TX_NULL) {
        libc_lock_failure();
    }

    _REENT_INIT_PTR(&thread_ptr->tx_thread_libc_reent);
}

void runtime_libc_thread_delete(TX_THREAD* thread_ptr)
{
    if (thread_ptr == TX_NULL) {
        libc_lock_failure();
    }

    if (_impure_ptr == &thread_ptr->tx_thread_libc_reent) {
        _impure_ptr = &_impure_data;
    }
    _reclaim_reent(&thread_ptr->tx_thread_libc_reent);
}

// ThreadX execution-change ABI entry point.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
void _tx_execution_initialize(void)
{
    _impure_ptr = &_impure_data;
    runtime_cpu_clock_initialize();
}

// ThreadX execution-change ABI entry point.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
void _tx_execution_thread_enter(void)
{
    if (_tx_thread_current_ptr == TX_NULL) {
        _impure_ptr = &_impure_data;
    }
    else {
        _impure_ptr = &_tx_thread_current_ptr->tx_thread_libc_reent;
        profile_thread_switch((uintptr_t)_tx_thread_current_ptr, _tx_thread_current_ptr->tx_thread_priority);
        runtime_cpu_clock_thread_enter();
    }
}

// ThreadX execution-change ABI entry point.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
void _tx_execution_thread_exit(void)
{
    profile_thread_switch(0, 0);
    runtime_cpu_clock_thread_exit();
    _impure_ptr = &_impure_data;
}

// ThreadX execution-change ABI entry point.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
void _tx_execution_isr_enter(void)
{
    profile_irq_enter(__get_IPSR());
}

// ThreadX execution-change ABI entry point.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
void _tx_execution_isr_exit(void)
{
    profile_irq_exit(__get_IPSR());
}

#endif
