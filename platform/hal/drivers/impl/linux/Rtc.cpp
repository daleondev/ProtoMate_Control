#include "Rtc.hpp"
#include "simulation/Client.hpp"

#include <cerrno>
#include <chrono>
#include <ctime>
#include <system_error>

namespace hal
{
    namespace
    {
        auto simulation_time() noexcept -> util::Result<std::int64_t>
        {
            if (auto* memory{ simulation::client::memory() }) {
                return static_cast<std::int64_t>(simulation::acquire(memory->epoch_ns) +
                                                 simulation::client::now());
            }
            timespec now{};
            if (clock_gettime(CLOCK_REALTIME, &now) != 0) {
                return std::unexpected(std::error_code{ errno, std::generic_category() });
            }
            return now.tv_sec * static_cast<std::int64_t>(IRtc::NANOSECONDS_PER_SECOND) + now.tv_nsec;
        }
    }

    auto Rtc::getTime() const noexcept -> util::Result<Timestamp>
    {
        const auto now{ simulation_time() };
        if (!now) {
            return std::unexpected(now.error());
        }
        const auto ns{ *now + m_offsetNs.load(std::memory_order_relaxed) };
        return Timestamp{ .seconds_since_epoch = ns / NANOSECONDS_PER_SECOND,
                          .nanoseconds = static_cast<std::uint32_t>(ns % NANOSECONDS_PER_SECOND),
                          .utc_valid = true };
    }

    auto Rtc::setTime(std::int64_t utc_seconds) noexcept -> util::Result<>
    {
        using namespace std::chrono;
        if (utc_seconds <
              duration_cast<seconds>(sys_days{ 2000y / January / 1 }.time_since_epoch()).count() ||
            utc_seconds >=
              duration_cast<seconds>(sys_days{ 2100y / January / 1 }.time_since_epoch()).count()) {
            return std::unexpected(std::make_error_code(std::errc::invalid_argument));
        }
        const auto now{ simulation_time() };
        if (!now) {
            return std::unexpected(now.error());
        }
        m_offsetNs.store(utc_seconds * NANOSECONDS_PER_SECOND - *now, std::memory_order_relaxed);
        return {};
    }
}
