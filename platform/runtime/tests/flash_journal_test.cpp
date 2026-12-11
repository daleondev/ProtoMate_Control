#include "libc/storage/FlashJournal.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <set>
#include <vector>

namespace
{
    using runtime::storage::FlashDevice;
    using runtime::storage::FlashJournal;
    using Data = std::array<std::byte, FlashJournal::SECTOR_BYTES>;
    class FlashModel final : public FlashDevice
    {
      public:
        std::vector<std::byte> bytes = std::vector<std::byte>(FlashJournal::BYTES, std::byte{ 0xFF });
        std::set<std::size_t> programmed;
        std::set<std::size_t> eccErrors;
        int failAfter{ -1 };
        int operations{};
        int reads{};
        std::array<unsigned, FlashJournal::BLOCKS> erases{};
        bool boundsViolation{};
        bool doubleProgram{};

        bool read(std::size_t at, std::span<std::byte> out) noexcept override
        {
            if (at > bytes.size() || out.size() > bytes.size() - at) {
                boundsViolation = true;
                return false;
            }
            for (auto bad : eccErrors) {
                if (bad < at + out.size() && bad + 32 > at) {
                    return false;
                }
            }
            std::copy_n(bytes.begin() + at, out.size(), out.begin());
            ++reads;
            return true;
        }
        bool program(std::size_t at, std::span<const std::byte, 32> data) noexcept override
        {
            if (at % 32 || at > bytes.size() - 32) {
                boundsViolation = true;
                return false;
            }
            if (!programmed.insert(at).second) {
                doubleProgram = true;
                return false;
            }
            if (operations++ == failAfter) {
                std::copy_n(data.begin(), 11, bytes.begin() + at); // Torn flashword with invalid ECC.
                eccErrors.insert(at);
                return false;
            }
            std::copy(data.begin(), data.end(), bytes.begin() + at);
            return true;
        }
        bool erase(std::size_t block) noexcept override
        {
            if (block >= FlashJournal::BLOCKS) {
                boundsViolation = true;
                return false;
            }
            const auto at = block * FlashJournal::BLOCK_BYTES;
            const bool failed = operations++ == failAfter;
            const auto count = failed ? FlashJournal::BLOCK_BYTES / 2 : FlashJournal::BLOCK_BYTES;
            std::fill_n(bytes.begin() + at, count, std::byte{ 0xFF });
            std::erase_if(programmed, [=](auto p) { return p >= at && p < at + count; });
            std::erase_if(eccErrors, [=](auto p) { return p >= at && p < at + count; });
            if (failed) {
                eccErrors.insert(at + count);
                return false;
            }
            ++erases[block];
            return true;
        }
    };
    Data pattern(unsigned seed)
    {
        Data data{};
        std::mt19937 random{ seed };
        for (auto& byte : data) {
            byte = std::byte(random());
        }
        return data;
    }
    void expectContents(FlashJournal& journal, const std::vector<Data>& expected)
    {
        Data actual{};
        for (std::size_t i{}; i < expected.size(); ++i) {
            ASSERT_TRUE(journal.read(i, actual)) << i;
            ASSERT_EQ(actual, expected[i]) << i;
        }
    }
}

TEST(FlashJournal, BoundsBlankReadsAndRemount)
{
    FlashModel flash;
    FlashJournal journal{ flash };
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Blank);
    Data zero{}, read{};
    EXPECT_TRUE(journal.read(0, read));
    EXPECT_EQ(read, zero);
    EXPECT_FALSE(journal.read(512, read));
    EXPECT_FALSE(journal.write(512, zero));
    const auto content = pattern(42);
    ASSERT_TRUE(journal.write(511, content));
    const auto calls = flash.operations;
    EXPECT_TRUE(journal.write(511, content));
    EXPECT_EQ(flash.operations, calls);
    FlashJournal reopened{ flash };
    ASSERT_EQ(reopened.mount(), FlashJournal::Mount::Ready);
    ASSERT_TRUE(reopened.read(511, read));
    EXPECT_EQ(read, content);
    EXPECT_TRUE(reopened.release(511));
    FlashJournal released{ flash };
    ASSERT_EQ(released.mount(), FlashJournal::Mount::Ready);
    ASSERT_TRUE(released.read(511, read));
    EXPECT_EQ(read, zero);
    EXPECT_FALSE(flash.boundsViolation);
    EXPECT_FALSE(flash.doubleProgram);
}

TEST(FlashJournal, FullVolumeRepeatedUpdatesReclaimAndPreserveColdData)
{
    FlashModel flash;
    FlashJournal journal{ flash };
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Blank);
    std::vector<Data> expected(FlashJournal::SECTORS);
    for (unsigned i{}; i < expected.size(); ++i) {
        expected[i] = pattern(i);
        ASSERT_TRUE(journal.write(i, expected[i]));
    }
    for (unsigned i{}; i < 1600; ++i) {
        const auto sector = i % 250;
        expected[sector] = pattern(i + 1000);
        ASSERT_TRUE(journal.write(sector, expected[sector])) << i;
        if (i % 100 == 0) {
            ASSERT_EQ(journal.mount(), FlashJournal::Mount::Ready);
        }
    }
    EXPECT_GT(journal.erases(), 5U);
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Ready);
    expectContents(journal, expected);
    EXPECT_FALSE(flash.doubleProgram);
    EXPECT_FALSE(flash.boundsViolation);
}

TEST(FlashJournal, EveryTornWriteKeepsThePreviousCommittedSector)
{
    FlashModel original;
    FlashJournal journal{ original };
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Blank);
    const auto before = pattern(1), after = pattern(2);
    ASSERT_TRUE(journal.write(3, before));
    for (int cut{}; cut < 17; ++cut) {
        auto flash = original;
        FlashJournal writing{ flash };
        ASSERT_EQ(writing.mount(), FlashJournal::Mount::Ready);
        flash.failAfter = flash.operations + cut;
        EXPECT_FALSE(writing.write(3, after)) << cut;
        flash.failAfter = -1;
        FlashJournal recovered{ flash };
        ASSERT_EQ(recovered.mount(), FlashJournal::Mount::Ready) << cut;
        Data value{};
        ASSERT_TRUE(recovered.read(3, value));
        EXPECT_EQ(value, before) << cut;
        ASSERT_TRUE(recovered.write(3, after));
        EXPECT_FALSE(flash.doubleProgram);
    }
}

TEST(FlashJournal, DeleteCommitsOneFlashwordAndSurvivesReclamation)
{
    FlashModel flash;
    FlashJournal journal{ flash };
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Blank);
    const auto original{ pattern(42) };
    ASSERT_TRUE(journal.write(0, original));

    flash.failAfter = flash.operations;
    EXPECT_FALSE(journal.release(0));
    flash.failAfter = -1;
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Ready);
    Data value{};
    ASSERT_TRUE(journal.read(0, value));
    EXPECT_EQ(value, original);

    const auto programmed_before{ flash.programmed };
    const auto before{ flash.operations };
    ASSERT_TRUE(journal.release(0));
    EXPECT_EQ(flash.operations, before + 1);
    const auto tombstone{ std::ranges::find_if(
      flash.programmed, [&](std::size_t offset) { return !programmed_before.contains(offset); }) };
    ASSERT_NE(tombstone, flash.programmed.end());
    const auto tombstone_block{ *tombstone / FlashJournal::BLOCK_BYTES };
    ASSERT_TRUE(journal.release(0));
    EXPECT_EQ(flash.operations, before + 1);
    // Rewrite the neighboring sectors so GC must relocate the cold tombstone.
    for (unsigned i{ 1 }; i < FlashJournal::SECTORS; ++i) {
        ASSERT_TRUE(journal.write(i, pattern(i)));
    }
    for (unsigned i{ 1 }; flash.erases[tombstone_block] == 0 && i < FlashJournal::SECTORS; ++i) {
        ASSERT_TRUE(journal.write(i, pattern(i + 1000)));
    }
    ASSERT_NE(flash.erases[tombstone_block], 0U);
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Ready);
    ASSERT_TRUE(journal.read(0, value));
    EXPECT_EQ(value, Data{});
    EXPECT_FALSE(flash.doubleProgram);
}

TEST(FlashJournal, NewestCommittedRecordDeterminesRecoveryAcrossPhysicalOrder)
{
    FlashModel history;
    FlashJournal original{ history };
    ASSERT_EQ(original.mount(), FlashJournal::Mount::Blank);
    const auto before{ pattern(1) }, after{ pattern(2) };
    ASSERT_TRUE(original.write(9, before));
    ASSERT_TRUE(original.write(9, after));

    for (const bool reverse : { false, true }) {
        for (const bool damage_newest : { false, true }) {
            auto flash{ history };
            const auto damaged_slot{ damage_newest ? 1U : 0U };
            const auto first{ *flash.programmed.begin() };
            if (reverse) {
                const auto record{ flash.bytes.begin() + first };
                std::swap_ranges(
                  record, record + FlashJournal::RECORD_BYTES, record + FlashJournal::RECORD_BYTES);
            }
            flash.eccErrors.insert(first +
                                   (reverse ? 1U - damaged_slot : damaged_slot) * FlashJournal::RECORD_BYTES);
            FlashJournal recovered{ flash };
            if (damage_newest) {
                EXPECT_EQ(recovered.mount(), FlashJournal::Mount::Corrupt);
            }
            else {
                ASSERT_EQ(recovered.mount(), FlashJournal::Mount::Ready);
                Data value{};
                ASSERT_TRUE(recovered.read(9, value));
                EXPECT_EQ(value, after);
            }
        }
    }
}

TEST(FlashJournal, InterruptedReclamationAndEraseCanResume)
{
    FlashModel original;
    FlashJournal journal{ original };
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Blank);
    std::vector<Data> expected(FlashJournal::SECTORS);
    for (unsigned i{}; i < 720; ++i) {
        const auto sector = i % 512;
        expected[sector] = pattern(i);
        ASSERT_TRUE(journal.write(sector, expected[sector]));
    }
    auto probe = original;
    FlashJournal probeJournal{ probe };
    ASSERT_EQ(probeJournal.mount(), FlashJournal::Mount::Ready);
    ASSERT_TRUE(probeJournal.write(400, pattern(9000)));
    const auto operations = probe.operations - original.operations;
    ASSERT_GT(operations, 17);
    // Include both sides of every record boundary, the erase, and the final write.
    for (int cut{}; cut < operations; cut += 17) {
        for (const int delta : { 0, 1, 16 }) {
            if (cut + delta >= operations) {
                continue;
            }
            auto flash = original;
            FlashJournal writing{ flash };
            ASSERT_EQ(writing.mount(), FlashJournal::Mount::Ready);
            flash.failAfter = flash.operations + cut + delta;
            EXPECT_FALSE(writing.write(400, pattern(9000)));
            flash.failAfter = -1;
            FlashJournal recovered{ flash };
            ASSERT_EQ(recovered.mount(), FlashJournal::Mount::Ready) << cut + delta;
            expectContents(recovered, expected);
            ASSERT_TRUE(recovered.write(400, pattern(9001))) << cut + delta;
            EXPECT_FALSE(flash.doubleProgram);
            EXPECT_FALSE(flash.boundsViolation);
        }
    }
}

TEST(FlashJournal, RejectsUnknownDataAndCommittedCorruptionWithoutFormatting)
{
    FlashModel foreign;
    foreign.bytes[0] = std::byte{ 0 };
    FlashJournal unknown{ foreign };
    EXPECT_EQ(unknown.mount(), FlashJournal::Mount::Corrupt);
    EXPECT_EQ(foreign.operations, 0);
    FlashModel flash;
    FlashJournal journal{ flash };
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Blank);
    ASSERT_TRUE(journal.write(0, pattern(1)));
    const auto programmed = *flash.programmed.begin();
    flash.bytes[programmed] ^= std::byte{ 1 };
    EXPECT_EQ(journal.mount(), FlashJournal::Mount::Corrupt);
    EXPECT_FALSE(journal.write(1, pattern(2)));
}

TEST(FlashJournal, CrcFastPathSkipsRedundantReadsOnChangedAndZeroWrites)
{
    FlashModel flash{};
    FlashJournal journal{ flash };
    ASSERT_EQ(journal.mount(), FlashJournal::Mount::Blank);

    const Data zero{};
    const auto reads_before_zero{ flash.reads };
    const auto ops_before_zero{ flash.operations };
    ASSERT_TRUE(journal.write(0, zero));
    EXPECT_EQ(flash.reads, reads_before_zero);
    EXPECT_EQ(flash.operations, ops_before_zero);

    const auto first{ pattern(11) };
    const auto reads_before_first{ flash.reads };
    ASSERT_TRUE(journal.write(0, first));
    EXPECT_EQ(flash.reads, reads_before_first);

    const auto second{ pattern(22) };
    const auto reads_before_second{ flash.reads };
    ASSERT_TRUE(journal.write(0, second));
    EXPECT_EQ(flash.reads, reads_before_second);

    // Identical rewrite still verifies the stored bytes and skips programming.
    const auto ops_before_same{ flash.operations };
    ASSERT_TRUE(journal.write(0, second));
    EXPECT_EQ(flash.operations, ops_before_same);

    Data actual{};
    ASSERT_TRUE(journal.read(0, actual));
    EXPECT_EQ(actual, second);
}
