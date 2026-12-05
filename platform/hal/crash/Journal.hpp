#pragma once

#include <cstdint>

namespace hal::crash
{
    inline constexpr std::uint32_t VALID_FRAME{ 1U }, VALID_BFAR{ 2U }, VALID_MMFAR{ 4U }, VALID_UTC{ 8U },
      TRUNCATED{ 16U };

    // Fixed little-endian v1 storage ABI. The record owns every string.
    struct Record
    {
        std::uint64_t boot{}, uptime_ms{};
        std::int64_t utc_ms{};
        std::uint32_t pair_id[8]{};
        std::uint32_t core{}, flags{}, line{}, column{}, pc{}, lr{}, sp{}, cfsr{}, hfsr{}, bfar{}, mmfar{},
          ipsr{};
        char message[80]{}, detail[80]{}, file[80]{}, function[64]{};
    };
    static_assert(sizeof(Record) == 408);

    struct Pending
    {
        Record record{};
        std::uint32_t slot{};
    };

#if defined(GIGA_APPLICATION)
    [[nodiscard]] std::uint64_t boot_id() noexcept;
    void set_clock(std::uint64_t uptime_ms, std::int64_t utc_ms) noexcept;
#if defined(CORE_CM7)
    struct Arming
    {
        bool m4{}, m7{};
    };
    [[nodiscard]] Arming arming() noexcept;
    // Only the archive worker accesses these. Acknowledge after durable FileX publication.
    [[nodiscard]] bool next(Pending& pending) noexcept;
    [[nodiscard]] bool acknowledge(const Pending& pending) noexcept;
#endif
#else
    [[nodiscard]] inline std::uint64_t boot_id() noexcept { return 0; }
    inline void set_clock(std::uint64_t, std::int64_t) noexcept {}
    [[nodiscard]] inline bool next(Pending&) noexcept { return false; }
    [[nodiscard]] inline bool acknowledge(const Pending&) noexcept { return false; }
#endif
}
