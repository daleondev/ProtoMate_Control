#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <span>

namespace runtime::storage
{
    // Raw, partition-relative access. Each 32-byte word may be programmed only
    // once between erases, including words whose visible bytes remain all ones.
    class FlashDevice
    {
      public:
        static constexpr std::size_t WORD_BYTES{ 32 };
        FlashDevice() = default;
        FlashDevice(const FlashDevice&) = default;
        auto operator=(const FlashDevice&) -> FlashDevice& = default;
        FlashDevice(FlashDevice&&) = default;
        auto operator=(FlashDevice&&) -> FlashDevice& = default;

        virtual ~FlashDevice() = default;
        virtual bool read(std::size_t offset, std::span<std::byte> output) noexcept = 0;
        virtual bool program(std::size_t offset, std::span<const std::byte, WORD_BYTES> word) noexcept = 0;
        virtual bool erase(std::size_t block) noexcept = 0;
    };

    // FileX sector translation for ECC flash. No in-place metadata updates.
    // A data record is committed by its final flashword. GC copies every live
    // record before erasing its source; scanning reconstructs interrupted GC.
    // Caller serializes access (the FileX media mutex in production).
    class FlashJournal
    {
      public:
        FlashJournal(const FlashJournal&) = delete;
        FlashJournal& operator=(const FlashJournal&) = delete;
        FlashJournal(FlashJournal&&) = delete;
        FlashJournal& operator=(FlashJournal&&) = delete;
        ~FlashJournal() = default;

        static constexpr std::size_t BLOCK_BYTES{ 128UZ * 1024UZ };
        static constexpr std::size_t BLOCKS{ 4 };
        static constexpr std::size_t BYTES{ BLOCK_BYTES * BLOCKS };
        static constexpr std::size_t SECTOR_BYTES{ 512 };
        static constexpr std::size_t SECTORS{ 512 }; // 256 KiB logical, 512 KiB physical.
        static constexpr std::size_t RECORD_BYTES{ SECTOR_BYTES + FlashDevice::WORD_BYTES };
        static constexpr std::size_t RECORDS_PER_BLOCK{ BLOCK_BYTES / RECORD_BYTES };
        static constexpr std::size_t RECORDS{ RECORDS_PER_BLOCK * BLOCKS };
        enum class Mount : std::uint8_t
        {
            Ready,
            Blank,
            Corrupt
        };

        explicit FlashJournal(FlashDevice& device)
          : m_device{ device }
        {
        }
        Mount mount() noexcept;
        bool read(std::size_t sector, std::span<std::byte, SECTOR_BYTES> data) noexcept;
        bool write(std::size_t sector, std::span<const std::byte, SECTOR_BYTES> data) noexcept;
        // FileX can reclaim sectors on deletion; a tombstone must itself survive reset.
        bool release(std::size_t sector) noexcept;
        std::uint32_t erases() const noexcept { return m_erases; }
        static constexpr std::size_t offset(std::size_t slot) noexcept
        {
            return ((slot / RECORDS_PER_BLOCK) * BLOCK_BYTES) + ((slot % RECORDS_PER_BLOCK) * RECORD_BYTES);
        }

      private:
        static constexpr std::uint16_t NONE{ 0xFFFF };
        static_assert(RECORDS < NONE);
        struct Entry
        {
            std::uint32_t crc{};
            std::uint16_t slot{ NONE };
            bool deleted{};
        };
        bool indexRecord(std::size_t slot,
                         std::span<std::byte, FlashDevice::WORD_BYTES> header,
                         std::span<std::byte, SECTOR_BYTES> scratch) noexcept;
        bool readRecord(const Entry& entry, std::span<std::byte, SECTOR_BYTES> data) noexcept;
        // An empty payload commits a deletion. Data writes always contain one sector.
        bool store(std::size_t sector, std::span<const std::byte> data) noexcept;
        bool commitWithReclaim(std::size_t sector,
                               std::span<const std::byte> data,
                               std::uint32_t checksum) noexcept;
        bool append(std::size_t sector,
                    std::span<const std::byte> data,
                    std::uint32_t checksum,
                    std::size_t slot) noexcept;
        bool reclaim(std::span<std::byte, SECTOR_BYTES> scratch) noexcept;
        std::size_t freeSlot(std::size_t excluded_block) const noexcept;
        FlashDevice& m_device;
        std::array<Entry, SECTORS> m_map{};
        std::array<std::bitset<RECORDS_PER_BLOCK>, BLOCKS> m_free{};
        std::uint64_t m_sequence{};
        std::size_t m_cursor{};
        std::uint32_t m_erases{};
        bool m_ready{};
    };
}
