#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

namespace hal::crash
{
    inline constexpr std::uint32_t VALID_FRAME{ 1U }, VALID_BFAR{ 2U }, VALID_MMFAR{ 4U }, VALID_UTC{ 8U },
      TRUNCATED{ 16U };

    // Fixed little-endian v1 storage ABI. The record owns every string.
    struct Record
    {
        static constexpr std::size_t PAIR_ID_WORDS{ 8 }, TEXT_BYTES{ 80 }, FUNCTION_BYTES{ 64 };
        std::uint64_t boot{}, uptime_ms{};
        std::int64_t utc_ms{};
        std::array<std::uint32_t, PAIR_ID_WORDS> pair_id{};
        std::uint32_t core{}, flags{}, line{}, column{}, pc{}, lr{}, sp{}, cfsr{}, hfsr{}, bfar{}, mmfar{},
          ipsr{};
        std::array<char, TEXT_BYTES> message{}, detail{}, file{};
        std::array<char, FUNCTION_BYTES> function{};
    };
    static_assert(std::endian::native == std::endian::little);
    static_assert(std::is_standard_layout_v<Record> && std::is_trivially_copyable_v<Record>);
    // Original v1 offsets in declaration order. The checksum covers this entire object representation.
    static_assert([] {
        constexpr std::size_t record_bytes{ 408 };
        constexpr std::array<std::size_t, 20> offsets{ 0,  8,  16, 24, 56, 60,  64,  68,  72,  76,
                                                       80, 84, 88, 92, 96, 100, 104, 184, 264, 344 };
        return sizeof(Record) == record_bytes &&
               offsets ==
                 std::array{ offsetof(Record, boot),    offsetof(Record, uptime_ms), offsetof(Record, utc_ms),
                             offsetof(Record, pair_id), offsetof(Record, core),      offsetof(Record, flags),
                             offsetof(Record, line),    offsetof(Record, column),    offsetof(Record, pc),
                             offsetof(Record, lr),      offsetof(Record, sp),        offsetof(Record, cfsr),
                             offsetof(Record, hfsr),    offsetof(Record, bfar),      offsetof(Record, mmfar),
                             offsetof(Record, ipsr),    offsetof(Record, message),   offsetof(Record, detail),
                             offsetof(Record, file),    offsetof(Record, function) };
    }());

    struct Pending
    {
        Record record{};
        std::uint32_t slot{};
    };

#if defined(GIGA_APPLICATION)
    [[nodiscard]] std::uint64_t boot_id() noexcept;
    [[nodiscard]] std::span<const std::uint32_t, Record::PAIR_ID_WORDS> firmware_pair_id() noexcept;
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
    inline void set_clock(std::uint64_t /*uptime_ms*/, std::int64_t /*utc_ms*/) noexcept {}
    [[nodiscard]] inline bool next(Pending& /*pending*/) noexcept { return false; }
    [[nodiscard]] inline bool acknowledge(const Pending& /*pending*/) noexcept { return false; }
#endif
}
