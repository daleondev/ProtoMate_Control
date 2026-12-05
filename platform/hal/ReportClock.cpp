#include "hal/crash/Journal.hpp"
#include "hal/drivers/factory/rtc.hpp"
#include <chrono>

namespace hal::rtc
{
    auto snapshot() noexcept -> Reading
    {
        using namespace std::chrono;
        Reading result{ .uptime_ms =
                          duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count() };
        try {
            const auto value{ create()->getTime() };
            if (!value) {
                return result;
            }
            if (value->utc_valid) {
                result.utc_ms = duration_cast<milliseconds>(seconds{ value->seconds_since_epoch } +
                                                            nanoseconds{ value->nanoseconds })
                                  .count();
            }
        } catch (...) {
            // Clock construction can fail during low-memory diagnostics; uptime is still available.
            return result;
        }
        crash::set_clock(static_cast<std::uint64_t>(result.uptime_ms), result.utc_ms.value_or(0));
        return result;
    }
}
