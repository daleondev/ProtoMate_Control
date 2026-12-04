#pragma once
#include <chrono>

namespace ui::services::limits
{
    inline constexpr unsigned PENDING_OPERATIONS{ 16 }, URGENT_OPERATIONS{ 4 }, JOB_HISTORY{ 32 },
      MESSAGE_HISTORY{ 8 };
    inline constexpr auto HEARTBEAT_INTERVAL{ std::chrono::milliseconds{ 100 } };
    inline constexpr auto REMOTE_EXPIRY{ std::chrono::milliseconds{ 500 } };
}
