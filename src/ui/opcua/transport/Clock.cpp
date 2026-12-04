#include "hal/drivers/factory/rtc.hpp"
#include <chrono>
#include <open62541/types.h>

namespace
{
    using DateTimeTicks = std::chrono::duration<UA_DateTime, std::ratio<1, UA_DATETIME_SEC>>;
}

extern "C" UA_DateTime UA_DateTime_nowMonotonic()
{
    const auto elapsed{ std::chrono::steady_clock::now().time_since_epoch() };
    return std::chrono::duration_cast<DateTimeTicks>(elapsed).count();
}

extern "C" UA_DateTime UA_DateTime_now()
{
    static const auto rtc{ hal::rtc::create() };
    if (!rtc) {
        return UA_DATETIME_UNIX_EPOCH;
    }
    const auto value{ rtc->getTime() };
    if (!value) {
        return UA_DATETIME_UNIX_EPOCH;
    }
    const auto fraction{ std::chrono::duration_cast<DateTimeTicks>(
      std::chrono::nanoseconds{ value->nanoseconds }) };
    return UA_DateTime_fromUnixTime(value->seconds_since_epoch) + fraction.count();
}

extern "C" UA_Int64 UA_DateTime_localTimeUtcOffset() { return 0; }
