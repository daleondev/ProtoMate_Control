#pragma once
#include <chrono>
#include <cstdint>

namespace ui::opcua::limits
{
    inline constexpr std::uint16_t MAX_SESSIONS{ 2 }, MAX_SECURE_CHANNELS{ 4 };
    inline constexpr std::uint32_t TCP_CHUNK_BYTES{ 8192 }, MAX_CHUNKS{ 2 };
    inline constexpr std::uint32_t MAX_MESSAGE_BYTES{ TCP_CHUNK_BYTES * MAX_CHUNKS };
    inline constexpr std::uint32_t MAX_NODES_PER_READ{ 32 }, MAX_SUBSCRIPTIONS{ 4 },
      MAX_MONITORED_ITEMS{ 64 };
    inline constexpr std::uint32_t PAGE_ROWS{ 8 };
    inline constexpr auto MIN_SAMPLING_INTERVAL{ std::chrono::milliseconds{ 50 } };
}
