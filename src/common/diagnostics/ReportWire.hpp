#pragma once

#include <array>
#include <cstdint>

namespace reports::wire
{
    inline constexpr std::size_t CHUNK_BYTES{ 320U }, MAX_TEXT{ 1536U }, FIELD_COUNT{ 5U };

    // Background ICC is a byte-compatible contract between the paired images.
    // Header fields repeat so a lost frame can be retried without rebuilding the log.
    struct Header
    {
        std::uint64_t boot{}, id{}, uptime_ms{};
        std::int64_t utc_ms{};
        std::uint32_t line{}, column{};
        std::array<std::uint16_t, FIELD_COUNT> lengths{}; // build, message, file, function, context
        std::uint8_t level{}, has_utc{}, truncated{};
    };
    struct Chunk
    {
        Header record{};
        std::uint64_t dropped{};
        std::uint16_t offset{}, count{};
        std::array<char, CHUNK_BYTES> text{};
    };

    struct Receipt
    {
        std::uint64_t boot{}, id{}, dropped{};
        std::uint16_t next{};
        std::uint8_t level{}, finished{};
    };
    inline constexpr std::size_t MAX_CHUNK_BYTES{ 448U };
    static_assert(sizeof(Chunk) <= MAX_CHUNK_BYTES);
}
