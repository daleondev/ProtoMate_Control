#pragma once

#include "hal/util/Result.hpp"

#include <chrono>
#include <cstdint>

namespace hal
{
    class IRtc
    {
      public:
        static constexpr std::uint32_t NANOSECONDS_PER_SECOND{ 1'000'000'000U };
        // The hardware stores a two-digit calendar year starting in 2000.
        static constexpr std::chrono::year FIRST_YEAR{ 2000 }, END_YEAR{ 2100 };
        [[nodiscard]] static constexpr bool supportsTime(std::chrono::sys_seconds time) noexcept
        {
            using namespace std::chrono;
            return time >= sys_days{ FIRST_YEAR / January / 1 } && time < sys_days{ END_YEAR / January / 1 };
        }

        struct Timestamp
        {
            // UTC Unix time split into whole seconds and a fractional second.
            std::int64_t seconds_since_epoch{};
            std::uint32_t nanoseconds{};
            bool utc_valid{};

            constexpr bool operator==(const Timestamp&) const = default;
        };

        virtual ~IRtc() = default;
        IRtc(const IRtc&) = delete;
        IRtc& operator=(const IRtc&) = delete;
        IRtc(IRtc&&) = delete;
        IRtc& operator=(IRtc&&) = delete;

        [[nodiscard]] virtual auto setTime(std::int64_t utc_seconds) noexcept -> util::Result<> = 0;
        [[nodiscard]] virtual auto getTime() const noexcept -> util::Result<Timestamp> = 0;

      protected:
        IRtc() = default;
    };
}
