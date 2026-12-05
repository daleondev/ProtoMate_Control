#pragma once

#include "hal/drivers/itf/IRtc.hpp"
#include "hal/hal.hpp"
#include <atomic>

namespace hal
{
    class Rtc final : public IRtc
    {
      public:
        struct Configuration
        {
            RTC_HandleTypeDef& handle; // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members) --
                                       // Required, non-owning dependency; its owner outlives this object.
        };

        explicit Rtc(Configuration configuration) noexcept;
        ~Rtc() override = default;
        Rtc(const Rtc&) = delete;
        Rtc& operator=(const Rtc&) = delete;
        Rtc(Rtc&&) = delete;
        Rtc& operator=(Rtc&&) = delete;

        [[nodiscard]] auto setTime(std::int64_t utc_seconds) noexcept -> util::Result<> override;
        [[nodiscard]] auto getTime() const noexcept -> util::Result<Timestamp> override;

      private:
        std::atomic_flag m_writing{};
        RTC_HandleTypeDef& m_handle;
    };
}
