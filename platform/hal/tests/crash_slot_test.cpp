#include "hal/crash/Slot.hpp"
#include <gtest/gtest.h>

namespace
{
    namespace slot = hal::crash::slot;
    struct Medium
    {
        static constexpr auto WORDS{ 2 * slot::BYTES / sizeof(slot::Word) };
        std::array<slot::Word, WORDS> words{};
        std::array<bool, WORDS> ecc{}, used{};
        std::size_t cut{ WORDS }, count{};
        Medium()
        {
            for (auto& word : words) {
                word.fill(UINT32_MAX);
            }
        }
        bool read(std::size_t address, slot::Word& out)
        {
            out = words.at(address / sizeof(out));
            return !ecc.at(address / sizeof(out));
        }
        bool program(std::size_t address, const slot::Word& in)
        {
            const auto i{ address / sizeof(in) };
            EXPECT_EQ(address % sizeof(in), 0U);
            EXPECT_FALSE(used.at(i)) << "an ECC word must never be programmed twice";
            if (used.at(i)) {
                return false;
            }
            used[i] = true;
            if (count++ == cut) {
                words[i][0] = in[0];
                ecc[i] = true;
                return false;
            }
            words[i] = in;
            return true;
        }
    };

    TEST(CrashJournal, ImportsOriginalV1FlashwordsAndAcknowledgesTheirChecksum)
    {
        // Independent legacy image: 104 little-endian 32-bit words, then the original commit marker.
        Medium media;
        for (auto& word : std::span{ media.words }.first<13>()) {
            word.fill(0);
        }
        media.words[0] = { 0x31524d50, 1, 0x12345678, 0, 0, 0, 0, 0 };
        media.words[1][0] = 0x04030201;
        media.words[1][7] = 0x08070605;
        media.words[2][0] = 7;
        media.words[2][4] = 0x89abcdef;
        media.words[3][4] = 0x00646c6f; // "old"
        media.words[12][7] = 0x23222120;
        constexpr std::uint32_t commit{ 0x31434d50 }, checksum{ 0xc7e10bf7 };
        media.words[13] = { commit, ~commit, checksum, ~checksum, commit, ~commit, checksum, ~checksum };

        hal::crash::Record record{};
        ASSERT_EQ(slot::recover(media, 0, record), slot::State::Pending);
        EXPECT_EQ(record.boot, 0x12345678U);
        EXPECT_EQ(record.core, 7U);
        EXPECT_EQ(record.pc, 0x89abcdefU);
        EXPECT_EQ(record.pair_id.front(), 0x04030201U);
        EXPECT_EQ(record.pair_id.back(), 0x08070605U);
        EXPECT_STREQ(record.message.data(), "old");
        EXPECT_EQ(record.function.back(), '#');
        EXPECT_TRUE(slot::acknowledge(media, 0, record));
        EXPECT_EQ(slot::recover(media, 0, record), slot::State::Consumed);
    }

    TEST(CrashJournal, PowerLossAtEveryProgramWordCannotPublishPartialOrLoseOtherCore)
    {
        const hal::crash::Record m4{ .boot = 10, .core = 4, .pc = 0x1234 };
        const hal::crash::Record m7{ .boot = 10, .core = 7, .pc = 0xabcd };
        Medium baseline;
        ASSERT_TRUE(slot::blank(baseline, 0));
        ASSERT_TRUE(slot::capture(baseline, 0, m4));
        for (std::size_t cut{}; cut <= std::tuple_size_v<slot::Words>; ++cut) {
            Medium media{ baseline };
            media.cut = media.count + cut;
            EXPECT_FALSE(slot::capture(media, slot::BYTES, m7));
            EXPECT_FALSE(slot::blank(media, slot::BYTES));
            hal::crash::Record restored{};
            EXPECT_EQ(slot::recover(media, slot::BYTES, restored), slot::State::Missing);
            EXPECT_EQ(slot::recover(media, 0, restored), slot::State::Pending);
            EXPECT_EQ(restored.pc, m4.pc);
        }
    }

    TEST(CrashJournal, RecoveryIsRepeatableAndAcknowledgmentCanSurviveItsOwnInterruptedWrite)
    {
        Medium media;
        hal::crash::Record expected{ .boot = 32, .core = 7, .pc = 123 };
        ASSERT_TRUE(slot::capture(media, 0, expected));
        hal::crash::Record imported{};
        ASSERT_EQ(slot::recover(media, 0, imported), slot::State::Pending);
        ASSERT_EQ(slot::recover(media, 0, imported), slot::State::Pending);
        auto wrong{ imported };
        ++wrong.boot;
        EXPECT_FALSE(slot::acknowledge(media, 0, wrong));
        media.cut = media.count;
        EXPECT_FALSE(slot::acknowledge(media, 0, imported));
        EXPECT_EQ(slot::recover(media, 0, imported), slot::State::Pending);
        EXPECT_TRUE(slot::acknowledge(media, 0, imported));
        EXPECT_TRUE(slot::acknowledge(media, 0, imported));
        EXPECT_EQ(slot::recover(media, 0, imported), slot::State::Consumed);
    }

    TEST(CrashJournal, BadChecksumAndUnknownSchemaAreIgnored)
    {
        Medium media;
        ASSERT_TRUE(slot::capture(media, 0, { .boot = 1, .core = 4 }));
        hal::crash::Record restored{};
        media.words[1][0] ^= 0x40U;
        EXPECT_EQ(slot::recover(media, 0, restored), slot::State::Missing);
        media.words[1][0] ^= 0x40U;
        media.words[0][1] = 2;
        EXPECT_EQ(slot::recover(media, 0, restored), slot::State::Missing);
    }
}
