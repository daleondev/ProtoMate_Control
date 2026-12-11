#include "FlashJournal.hpp"

#include <algorithm>
#include <limits>

namespace runtime::storage
{
    namespace
    {
        constexpr std::uint32_t MAGIC{ 0x314A4D50 }; // PMJ1, little endian.
        constexpr std::uint32_t VERSION{ 1 }, CRC_INITIAL{ 0xFFFFFFFFU }, CRC_POLYNOMIAL{ 0xEDB88320U };
        constexpr unsigned BYTE_BITS{ 8 }, NIBBLE_BITS{ 4 }, WORD_BITS{ 32 };
        constexpr std::uint32_t NIBBLE_MASK{ 0xFU };
        constexpr std::byte ERASED_BYTE{ 0xFF };
        constexpr std::size_t HEADER_BYTES{ 32 }, FLASH_WORD_BYTES{ 32 }, VERSION_OFFSET{ 4 },
          SEQUENCE_LOW_OFFSET{ 8 }, SEQUENCE_HIGH_OFFSET{ 12 }, SECTOR_OFFSET{ 16 }, DELETED_OFFSET{ 20 },
          PAYLOAD_CRC_OFFSET{ 24 }, HEADER_CRC_OFFSET{ 28 };
        // 16-entry nibble table stays in flash .rodata (64 B) and speeds CRC32 by ~4x.
        constexpr std::array<std::uint32_t, 16U> CRC_NIBBLE_TABLE{ [] {
            std::array<std::uint32_t, 16U> table{};
            for (std::uint32_t index{}; index < table.size(); ++index) {
                std::uint32_t value{ index };
                for (unsigned bit{}; bit < NIBBLE_BITS; ++bit) {
                    value = (value >> 1) ^ (CRC_POLYNOMIAL & (0U - (value & 1U)));
                }
                table[index] = value;
            }
            return table;
        }() };
        constexpr std::uint32_t crc(std::span<const std::byte> data) noexcept
        {
            std::uint32_t value{ CRC_INITIAL };
            for (const auto byte : data) {
                const auto octet{ std::to_integer<std::uint32_t>(byte) };
                value = (value >> NIBBLE_BITS) ^ CRC_NIBBLE_TABLE[(value ^ octet) & NIBBLE_MASK];
                value =
                  (value >> NIBBLE_BITS) ^ CRC_NIBBLE_TABLE[(value ^ (octet >> NIBBLE_BITS)) & NIBBLE_MASK];
            }
            return ~value;
        }
        constexpr std::uint32_t ERASED_SECTOR_CRC{ [] {
            std::array<std::byte, FlashJournal::SECTOR_BYTES> data{};
            data.fill(ERASED_BYTE);
            return crc(data);
        }() };
        constexpr std::uint32_t ZERO_SECTOR_CRC{ [] {
            std::array<std::byte, FlashJournal::SECTOR_BYTES> data{};
            return crc(data);
        }() };
        std::uint32_t get(std::span<const std::byte> data, std::size_t at) noexcept
        {
            std::uint32_t value{};
            for (unsigned i{}; i < 4; ++i) {
                value |= std::to_integer<std::uint32_t>(data[at + i]) << (i * BYTE_BITS);
            }
            return value;
        }
        std::uint64_t sequence_of(std::span<const std::byte> header) noexcept
        {
            return std::uint64_t{ get(header, SEQUENCE_LOW_OFFSET) } |
                   (std::uint64_t{ get(header, SEQUENCE_HIGH_OFFSET) } << WORD_BITS);
        }
        void put(std::span<std::byte> data, std::size_t at, std::uint32_t value) noexcept
        {
            for (unsigned i{}; i < 4; ++i) {
                data[at + i] = std::byte(value >> (i * BYTE_BITS));
            }
        }
        bool erased(std::span<const std::byte> bytes) noexcept
        {
            return std::ranges::all_of(bytes, [](std::byte value) { return value == ERASED_BYTE; });
        }
    }

    FlashJournal::Mount FlashJournal::mount() noexcept
    {
        m_ready = false;
        m_map.fill({});
        m_free = {};
        m_sequence = 0;
        m_cursor = 0;
        bool blank{ true };
        std::array<std::byte, HEADER_BYTES> header{};
        std::array<std::byte, SECTOR_BYTES> data{};
        for (std::size_t slot{}; slot < RECORDS; ++slot) {
            const auto address{ offset(slot) };
            if (!m_device.read(address + SECTOR_BYTES, header)) {
                blank = false;
                continue;
            }
            if (erased(header)) {
                // Power can fail after programming the payload, before committing the header.
                const bool free{ m_device.read(address, data) && erased(data) };
                m_free[slot / RECORDS_PER_BLOCK][slot % RECORDS_PER_BLOCK] = free;
                blank = blank && free;
                continue;
            }
            blank = false;
            if (get(header, 0) != MAGIC || get(header, VERSION_OFFSET) != VERSION ||
                crc(std::span{ header }.first<HEADER_CRC_OFFSET>()) != get(header, HEADER_CRC_OFFSET)) {
                continue;
            }
            if (!indexRecord(slot, header, data)) {
                return Mount::Corrupt;
            }
        }
        // Unused tail bytes must also be erased before automatic first formatting.
        for (std::size_t block{}; block < BLOCKS && blank; ++block) {
            const auto tail{ (block * BLOCK_BYTES) + (RECORDS_PER_BLOCK * RECORD_BYTES) };
            auto bytes{ std::span{ data }.first<BLOCK_BYTES % RECORD_BYTES>() };
            blank = m_device.read(tail, bytes) && erased(bytes);
        }
        if (!blank && m_sequence == 0) {
            return Mount::Corrupt;
        }
        // Check the winning payloads. An unreadable superseded version no longer owns its sector.
        for (const auto& entry : m_map) {
            if (entry.slot != NONE && !readRecord(entry, data)) {
                return Mount::Corrupt;
            }
        }
        m_ready = true;
        return blank ? Mount::Blank : Mount::Ready;
    }

    bool FlashJournal::indexRecord(std::size_t slot,
                                   std::span<std::byte, FlashDevice::WORD_BYTES> header,
                                   std::span<std::byte, SECTOR_BYTES> scratch) noexcept
    {
        const auto sector{ get(header, SECTOR_OFFSET) };
        const auto deleted{ get(header, DELETED_OFFSET) };
        const auto sequence{ sequence_of(header) };
        if (sector >= SECTORS || deleted > 1 || sequence == 0) {
            return false;
        }
        if (sequence > m_sequence) {
            m_sequence = sequence;
            m_cursor = slot / RECORDS_PER_BLOCK;
        }
        const auto checksum{ get(header, PAYLOAD_CRC_OFFSET) };
        auto& current{ m_map[sector] };
        if (current.slot != NONE) {
            // The selected header contains the full sequence. Re-read it for duplicate
            // sectors so the mounted journal only needs the slot and checksum.
            if (!m_device.read(offset(current.slot) + SECTOR_BYTES, header)) {
                return false;
            }
            const auto previous{ sequence_of(header) };
            if (sequence < previous || (sequence == previous && readRecord(current, scratch))) {
                return true;
            }
        }
        current = { .crc = checksum, .slot = static_cast<std::uint16_t>(slot), .deleted = deleted != 0 };
        return true;
    }

    bool FlashJournal::read(std::size_t sector, std::span<std::byte, SECTOR_BYTES> data) noexcept
    {
        if (!m_ready || sector >= SECTORS) {
            return false;
        }
        const auto& entry{ m_map[sector] };
        if (entry.slot == NONE || entry.deleted) {
            std::ranges::fill(data, std::byte{});
            return true;
        }
        return readRecord(entry, data);
    }

    bool FlashJournal::readRecord(const Entry& entry, std::span<std::byte, SECTOR_BYTES> data) noexcept
    {
        return m_device.read(offset(entry.slot), data) && crc(data) == entry.crc;
    }

    std::size_t FlashJournal::freeSlot(std::size_t excluded_block) const noexcept
    {
        for (std::size_t i{}; i < BLOCKS; ++i) {
            const auto block{ (m_cursor + i) % BLOCKS };
            if (block == excluded_block || m_free[block].none()) {
                continue;
            }
            for (std::size_t at{}; at < RECORDS_PER_BLOCK; ++at) {
                if (m_free[block][at]) {
                    return (block * RECORDS_PER_BLOCK) + at;
                }
            }
        }
        return RECORDS;
    }

    bool FlashJournal::append(std::size_t sector,
                              std::span<const std::byte> data,
                              std::uint32_t checksum,
                              std::size_t slot) noexcept
    {
        if (m_sequence == std::numeric_limits<std::uint64_t>::max() || slot >= RECORDS ||
            !m_free[slot / RECORDS_PER_BLOCK][slot % RECORDS_PER_BLOCK]) {
            return false;
        }
        // A failed/torn program must never be retried in place.
        m_free[slot / RECORDS_PER_BLOCK][slot % RECORDS_PER_BLOCK] = false;
        const auto sequence{ ++m_sequence };
        std::array<std::byte, HEADER_BYTES> header{};
        put(header, 0, MAGIC);
        put(header, VERSION_OFFSET, VERSION);
        put(header, SEQUENCE_LOW_OFFSET, static_cast<std::uint32_t>(sequence));
        put(header, SEQUENCE_HIGH_OFFSET, static_cast<std::uint32_t>(sequence >> WORD_BITS));
        put(header, SECTOR_OFFSET, static_cast<std::uint32_t>(sector));
        put(header, DELETED_OFFSET, data.empty() ? 1U : 0U);
        put(header, PAYLOAD_CRC_OFFSET, checksum);
        put(header, HEADER_CRC_OFFSET, crc(std::span{ header }.first<HEADER_CRC_OFFSET>()));
        for (std::size_t at{}; at < data.size(); at += FLASH_WORD_BYTES) {
            auto word{ std::span<const std::byte, FLASH_WORD_BYTES>{ data.data() + at, FLASH_WORD_BYTES } };
            // Leave all-ones flashwords physically erased, including their ECC bits.
            if (!erased(word) && !m_device.program(offset(slot) + at, word)) {
                m_ready = false;
                return false;
            }
        }
        if (!m_device.program(offset(slot) + SECTOR_BYTES, header)) {
            m_ready = false;
            return false;
        }
        m_map[sector] = { .crc = checksum,
                          .slot = static_cast<std::uint16_t>(slot),
                          .deleted = data.empty() };
        return true;
    }

    bool FlashJournal::reclaim(std::span<std::byte, SECTOR_BYTES> scratch) noexcept
    {
        // With <=512 live records and 960 slots, one full spare erase block is
        // sufficient. After an interrupted collection its remaining copies fit
        // outside the same source block, even though no block is entirely empty.
        std::size_t victim{ BLOCKS };
        std::size_t least{ SECTORS + 1 };
        std::array<std::size_t, BLOCKS> live{};
        for (const auto& entry : m_map) {
            if (entry.slot != NONE) {
                ++live[entry.slot / RECORDS_PER_BLOCK];
            }
        }
        std::size_t free{};
        for (const auto& block : m_free) {
            free += block.count();
        }
        for (std::size_t i{}; i < BLOCKS; ++i) {
            const auto block{ (m_cursor + i) % BLOCKS };
            if (m_free[block].all()) {
                continue;
            }
            const auto outside{ free - m_free[block].count() };
            if (live[block] <= outside && live[block] < least) {
                victim = block;
                least = live[block];
            }
        }
        if (victim == BLOCKS) {
            return false;
        }
        for (std::size_t sector{}; sector < SECTORS; ++sector) {
            const auto entry{ m_map[sector] };
            if (entry.slot == NONE || entry.slot / RECORDS_PER_BLOCK != victim) {
                continue;
            }
            if (!entry.deleted && !readRecord(entry, scratch)) {
                return false;
            }
            const std::span<const std::byte> data{ entry.deleted ? scratch.first(0) : scratch };
            const auto checksum{ entry.deleted ? ERASED_SECTOR_CRC : entry.crc };
            if (!append(sector, data, checksum, freeSlot(victim))) {
                return false;
            }
        }
        if (!m_device.erase(victim)) {
            m_ready = false;
            return false;
        }
        ++m_erases;
        m_free[victim].set();
        m_cursor = (victim + 1) % BLOCKS;
        return true;
    }

    bool FlashJournal::write(std::size_t sector, std::span<const std::byte, SECTOR_BYTES> data) noexcept
    {
        return store(sector, data);
    }

    bool FlashJournal::release(std::size_t sector) noexcept { return store(sector, {}); }

    bool FlashJournal::commitWithReclaim(std::size_t sector,
                                         std::span<const std::byte> data,
                                         std::uint32_t checksum) noexcept
    {
        for (std::size_t attempt{}; attempt <= BLOCKS; ++attempt) {
            std::size_t spare{ BLOCKS };
            for (std::size_t i{}; i < BLOCKS; ++i) {
                if (m_free[i].all()) {
                    spare = i;
                    break;
                }
            }
            if (spare != BLOCKS) {
                const auto slot{ freeSlot(spare) };
                if (slot != RECORDS) {
                    return append(sector, data, checksum, slot);
                }
            }
            // Removing an interrupted copy may only restore the spare block;
            // a second collection then creates room for the new record.
            std::array<std::byte, SECTOR_BYTES> scratch{};
            if (!reclaim(scratch)) {
                return false;
            }
        }
        return false;
    }

    bool FlashJournal::store(std::size_t sector, std::span<const std::byte> data) noexcept
    {
        if (!m_ready || sector >= SECTORS) {
            return false;
        }
        const auto& current{ m_map[sector] };
        const bool currently_zero{ current.slot == NONE || current.deleted };
        if (data.empty()) {
            if (currently_zero) {
                return true;
            }
            if (current.crc == ZERO_SECTOR_CRC) {
                std::array<std::byte, SECTOR_BYTES> scratch{};
                if (!readRecord(current, scratch)) {
                    return false;
                }
                if (std::ranges::all_of(scratch, [](std::byte b) { return b == std::byte{}; })) {
                    return true;
                }
            }
            return commitWithReclaim(sector, {}, ERASED_SECTOR_CRC);
        }
        const auto checksum{ crc(data) };
        if (currently_zero) {
            if (checksum == ZERO_SECTOR_CRC &&
                std::ranges::all_of(data, [](std::byte b) { return b == std::byte{}; })) {
                return true;
            }
        }
        else if (current.crc == checksum) {
            std::array<std::byte, SECTOR_BYTES> scratch{};
            if (!readRecord(current, scratch)) {
                return false;
            }
            if (std::ranges::equal(scratch, data)) {
                return true;
            }
        }
        return commitWithReclaim(sector, data, checksum);
    }
}
