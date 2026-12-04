#pragma once
#include <chrono>
#include <cstddef>

namespace ui::services::limits
{
    inline constexpr unsigned PENDING_OPERATIONS{ 16 }, URGENT_OPERATIONS{ 4 }, JOB_HISTORY{ 32 },
      MESSAGE_HISTORY{ 8 };
    inline constexpr std::size_t WIFI_SSID_BYTES{ 32 }, WIFI_PASSWORD_MIN_BYTES{ 8 },
      WIFI_PASSWORD_MAX_BYTES{ 63 }, WIFI_SCAN_ENTRIES{ 16 };
    inline constexpr auto HEARTBEAT_INTERVAL{ std::chrono::milliseconds{ 100 } };
    inline constexpr auto REMOTE_EXPIRY{ std::chrono::milliseconds{ 500 } };
}
