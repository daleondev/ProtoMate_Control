# ThreadX C and C++ runtime port

This directory contains project-owned system runtime integration. It lives
under `platform/`, alongside the HAL, so application code in `src` does not
share a source tree with hardware, toolchain, RTOS, or C library adaptation.

On the GIGA's STM32H747, each core links its own kernel and runtime instance. The M4 uses
the ThreadX Cortex-M4 port, and M7 uses the Cortex-M7 port. `stm32/` owns the
runtime SysTick integration, per-image TLS/heap linker layout and bounded heap
allocator. See the [GIGA setup](../../README.md#arduino-giga-hardware-boot-and-bring-up)
for memory and peripheral ownership. `RUNTIME_FILESYSTEM=OFF` omits storage
support; the threading runtime remains active on both cores.

M7 mounts `/flash` on 512 KiB of internal flash (bank 2 sectors 4–7). The
append-only `libc/storage/FlashJournal` exposes 256 KiB of logical sectors to
FileX, reserving room for commit records and garbage collection. The STM32
`InternalFlash` implementation enforces partition bounds and 32-byte, single-write
ECC programming. FileX fault-tolerant metadata recovery is enabled. Blank media
is formatted once; corrupt/unknown media is never automatically reformatted.
M7 supports 16 open files and eight independent directory streams. Each stream
stores the type and actual name of each entry so it can iterate or seek while
FileX uses the same medium for other streams. M4 keeps the console syscalls and
returns `ENODEV` for file access. Its image omits the FileX descriptor tables
and filesystem timer. M7 releases M4 through `hal::start_secondary_cores()`
after filesystem initialization and before entering application main.

## Ownership

- `startup.cpp`, `tx_user.h`, and `fx_user.h` own application-thread startup
  and the project ThreadX/FileX configuration. The runtime is ThreadX-specific,
  so nested adapter directories would not add useful abstraction boundaries.
- `libc/` owns Newlib reentrancy and locking, plus the FileX-backed POSIX
  syscall layer. Its `include/` directory contains compatibility headers that
  Newlib does not provide for this target.
- `libstdcxx/` owns the ThreadX gthread/TLS implementation and the libstdc++
  replacement headers. Toolchain-versioned GCC sources live under `vendor/`.
- `tests/` exercises the runtime boundary using the ThreadX Linux port.

The intended dependency direction is `libstdc++ -> libc -> FileX`; ThreadX is
the execution backend shared by both library ports. FileX is not exposed as a
separate project runtime layer.

## Thread lifecycle

Standard threads and blocking synchronization require a running ThreadX
application context. Static constructors can use TLS, exceptions, and local
static initialization before the scheduler starts. Blocking runtime calls
are not supported from interrupt handlers.

`std::this_thread::yield()` suspends the caller for one ThreadX tick (1 ms
at the configured tick rate). This allows lower-priority threads to run:
libstdc++ uses yield while waiting for internal spinlocks, including the
`std::stop_token` callback list. ThreadX's equal-priority relinquish alone
can permanently starve a preempted lock owner. Prefer blocking notifications
or priority-inheriting mutexes in application code; yield is not a precise
timing primitive.

Use `std::thread` or `std::jthread` for application workers. The
`runtime::thread::create` and `create_jthread` factories return those same
standard types with a specific priority, name or stack reservation. For a
library that starts its own worker, `runtime::thread::with_attributes`
limits the settings to the initializer call, including when it starts no worker.

Use standard condition variables for queues with a shared mutex and a readiness
predicate. For one consumer receiving readiness callbacks from independent
queues, `runtime::ThreadNotification` coalesces signals using a
`std::binary_semaphore`. Standard semaphores own their ThreadX control block
inline. A steady-clock deadline stays in the scheduler’s monotonic time domain.
`runtime::Notification` supports hardware interrupt callbacks, including
handlers that signal while interrupts are masked.

Thread exit completes TLS/TSS destructors before publishing completion to
`join()`. The joining thread supplies the completion semaphore on its stack.
The reaper deletes the finished native thread and releases its owned storage
before waking the joiner. In the GIGA images, native TLS contains no objects.
Each worker keeps the Arm ABI's reserved thread-pointer words inside its ThreadX
control block. The application thread adopts the startup TLS image so objects
created by global constructors retain their addresses. Emulated TLS grows its
pointer table as a thread first uses additional objects.

Newlib retains one spare dynamic lock during normal thread operation. Closing
additional locks releases their mutexes and memory. During kernel initialization
or in the ThreadX timer thread, where mutex deletion is unavailable, closed locks
remain available for reuse. Static Newlib locks live for the lifetime of the core.

Native `tx_thread_reset()` recreates TLS and Newlib state and clears
thread-specific keys before the thread runs again. Externally terminating a
native ThreadX thread cannot execute its C++ destructors in the target's
context; delete/reset discards those registrations. Standard C++ threads must
exit cooperatively rather than being forcibly terminated through ThreadX.

## File timestamps

The following describes the FileX adapter used by M7 and exercised by host tests.

`std::filesystem::last_write_time(path, time)` supports files and directories
on `/flash` and `/sd`, through the FileX-backed `utime()` adapter. Timestamps
use UTC, as the existing timestamp reader does. FAT stores dates from 1980
through 2107 with two-second precision; fractional/odd seconds round down.
Out-of-range dates report `value_too_large`. Virtual and volume roots have no
writable directory entry and report `read_only_file_system`.

Setting a timestamp flushes pending file writes before applying the new date,
then flushes the metadata. Closing an already-open writer without another
write preserves the requested date. Access time is not stored independently
by this adapter.

## Controller clocks and diagnostics

`std::timespec_get(&value, TIME_UTC)` reads the controller's real-time clock,
including its fractional second and any clock adjustment since boot. It returns
zero if the clock cannot be read. OPC UA uses it for wire timestamps. Reports
also query the RTC's commissioning flag to distinguish valid UTC from uptime.

The C++ standard has no thread names, stack high-water marks or allocator
statistics. The runtime exposes these through `diagnostics.hpp`. The CLI
copies a bounded set of thread records, while the profiler visits them one at
a time under the same scheduler lock.

## CPU time

On STM32, `std::clock()` reports accumulated execution time across all ThreadX
threads since scheduler startup, excluding scheduler idle intervals. Interrupt
overhead while a thread is scheduled is included; interrupts serviced entirely
while idle are not charged to a thread. It is not a per-thread clock or a full
interrupt-load monitor. Linux continues to use its native process CPU clock.

The runtime samples each Cortex core's DWT cycle counter at context switches, reads,
and once per SysTick. This preserves short execution intervals and extends the
32-bit hardware counter across wraparound. It assumes the configured constant
core frequency and interrupts enabled often enough to sample at least once per
counter revolution (about 8.95 seconds on the 480 MHz GIGA M7 and 17.90 seconds
on its 240 MHz M4). Newlib's Arm ABI exposes
`CLOCKS_PER_SEC == 100`, so the public result has 10 ms resolution. Unavailable
or unrepresentable values return `clock_t(-1)` rather than silently wrapping.

## Validation and storage

The H755 bring-up checks are documented in the board setup linked above. The
Linux CTest suite exercises runtime lifecycle, synchronization, TLS, allocation,
filesystem adapters and storage failure/startup policies. Retired board-specific
bench images and their hardware checks are preserved under `backups/`.

The GIGA M7 uses FileX over the internal flash journal. The Linux simulator runs
FileX over file-backed NOR and SD media. The shell starts in `/flash` and uses
the same mounted volumes as application settings and reports. The M7 simulator
and controller tests bind GCC 16 standard file streams and `std::filesystem` to FileX. An explicitly closed
writable stream flushes directory metadata and reports media failures. The native
supervisor and its display libraries use the host filesystem. The small public
`runtime/filesystem.hpp` interface covers strict shell path normalization,
atomic file-only removal and no-overwrite publication, and bounded archive
scans with cluster accounting. See the
[simulator storage model](../../src/simulation/README.md) for image locations and persistence.

`RUNTIME_STORAGE_REQUIRED=ON` requires at least one mounted volume. Each runtime
instance caches its startup outcome. H755 firmware uses the unavailable filesystem
adapter until storage peripherals and their core ownership are assigned.
