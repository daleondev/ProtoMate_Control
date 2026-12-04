#include "hal/drivers/factory/rtc.hpp"

#include <cerrno>
#include <chrono>
#include <sys/time.h>
#include <utility>

#if defined(HAL_PLATFORM_STM32)
#include <reent.h>
#endif

// Required Newlib/BSP ABI spelling.
// NOLINTNEXTLINE(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _gettimeofday(struct timeval* value, void* /*unused*/)
{
    if (value == nullptr) {
        errno = EFAULT;
        return -1;
    }
    const auto rtc{ hal::rtc::create() };
    if (!rtc) {
        errno = ENODEV;
        return -1;
    }
    const auto timestamp{ rtc->getTime() };
    if (!timestamp || timestamp->nanoseconds >= hal::IRtc::NANOSECONDS_PER_SECOND ||
        !std::in_range<decltype(value->tv_sec)>(timestamp->seconds_since_epoch)) {
        errno = timestamp ? EOVERFLOW : EIO;
        return -1;
    }
    value->tv_sec = static_cast<decltype(value->tv_sec)>(timestamp->seconds_since_epoch);
    const auto fraction{ std::chrono::nanoseconds{ timestamp->nanoseconds } };
    value->tv_usec = static_cast<decltype(value->tv_usec)>(
      std::chrono::duration_cast<std::chrono::microseconds>(fraction).count());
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
