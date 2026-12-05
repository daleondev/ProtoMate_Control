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
