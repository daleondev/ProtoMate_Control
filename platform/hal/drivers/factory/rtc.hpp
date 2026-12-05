#pragma once

#include "hal/drivers/itf/IRtc.hpp"

#include <memory>
#include <optional>

namespace hal::rtc
{
    struct Reading
    {
        std::int64_t uptime_ms{};
        std::optional<std::int64_t> utc_ms{};
    };
    [[nodiscard]] auto snapshot() noexcept -> Reading;
    [[nodiscard]] auto create() -> std::shared_ptr<IRtc>;
}
