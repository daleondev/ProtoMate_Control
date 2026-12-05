#include <chrono>
#include <ctime>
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
    std::timespec value{};
    if (std::timespec_get(&value, TIME_UTC) != TIME_UTC) {
        return UA_DATETIME_UNIX_EPOCH;
    }
    const auto fraction{ std::chrono::duration_cast<DateTimeTicks>(
      std::chrono::nanoseconds{ value.tv_nsec }) };
    return UA_DateTime_fromUnixTime(value.tv_sec) + fraction.count();
}

extern "C" UA_Int64 UA_DateTime_localTimeUtcOffset() { return 0; }
