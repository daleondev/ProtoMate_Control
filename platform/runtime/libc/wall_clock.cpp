#include "hal/drivers/factory/rtc.hpp"

#include <cerrno>
#include <chrono>
#include <ctime>
#include <new>
#include <sys/time.h>
#include <utility>

#if defined(HAL_PLATFORM_STM32)
#include <reent.h>
#endif

namespace
{
    int read_realtime(timespec& value) noexcept
    {
        try {
            const auto rtc{ hal::rtc::create() };
            if (!rtc) {
                return ENODEV;
            }
            const auto timestamp{ rtc->getTime() };
            if (!timestamp) {
                return EIO;
            }
            if (timestamp->nanoseconds >= hal::IRtc::NANOSECONDS_PER_SECOND ||
                !std::in_range<decltype(value.tv_sec)>(timestamp->seconds_since_epoch)) {
                return EOVERFLOW;
            }
            value.tv_sec = static_cast<decltype(value.tv_sec)>(timestamp->seconds_since_epoch);
            value.tv_nsec = static_cast<long>(timestamp->nanoseconds);
            return 0;
        } catch (const std::bad_alloc&) {
            return ENOMEM;
        } catch (...) {
            return EIO;
        }
    }
}

// GCC's Newlib declares the C11 function but omits its implementation. Linux
// binds controller references only, so native shared libraries retain the host clock.
#if defined(HAL_PLATFORM_STM32)
extern "C" int timespec_get(timespec* ts, int base)
#else
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int __wrap_timespec_get(timespec* ts, int base)
#endif
{
    if (base != TIME_UTC) {
        return 0;
    }
    const int error{ ts ? read_realtime(*ts) : EFAULT };
    if (error) {
        errno = error;
        return 0;
    }
    return base;
}

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _gettimeofday(struct timeval* value, void* /*unused*/)
{
    timespec timestamp{};
    const int error{ value ? read_realtime(timestamp) : EFAULT };
    if (error) {
        errno = error;
        return -1;
    }
    value->tv_sec = timestamp.tv_sec;
    value->tv_usec = static_cast<decltype(value->tv_usec)>(
      std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::nanoseconds{ timestamp.tv_nsec })
        .count());
    return 0;
}

#if defined(HAL_PLATFORM_STM32)
// Match the Newlib declaration and preserve its per-thread error when forwarding.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _gettimeofday_r(_reent* context, struct timeval* __tp, void* __tzp)
{
    const int result{ _gettimeofday(__tp, __tzp) };
    if (result < 0 && context != nullptr) {
        context->_errno = errno;
    }
    return result;
}
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)
#endif
