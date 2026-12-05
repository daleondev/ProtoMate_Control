#pragma once

#include "hal/drivers/itf/IRtc.hpp"
#include <atomic>

namespace hal
{
    class Rtc final : public IRtc
    {
      public:
        Rtc() = default;
        ~Rtc() override = default;
        Rtc(const Rtc&) = delete;
        Rtc& operator=(const Rtc&) = delete;
        Rtc(Rtc&&) = delete;
        Rtc& operator=(Rtc&&) = delete;

        [[nodiscard]] auto setTime(std::int64_t utc_seconds) noexcept -> util::Result<> override;
        [[nodiscard]] auto getTime() const noexcept -> util::Result<Timestamp> override;

      private:
        std::atomic<std::int64_t> m_offsetNs{};
    };
}
