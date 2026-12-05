#include "MotionSettingsFixture.hpp"
#include <gtest/gtest.h>

namespace
{
    using motion_settings_fixture::simulator_file;
    using motion_settings_fixture::simulator_hardware;
    namespace config = ui::config;
    using Purpose = ui::motion::RobotConfiguration::Purpose;
    using namespace pnm::units;
    using namespace pnm::units::literals;

    std::string replace(std::string document, std::string_view before, std::string_view after)
    {
        const auto offset{ document.find(before) };
        EXPECT_NE(offset, std::string::npos) << before;
        if (offset != std::string::npos) {
            document.replace(offset, before.size(), after);
        }
        return document;
    }
}

TEST(MotionProfile, PublishedSimulatorProfileAndTuningRoundTrip)
{
    const auto hw{ simulator_hardware() };
    const auto p{ config::read_profile(simulator_file(), hw, Purpose::Simulation) };
    ASSERT_TRUE(p) << p.error();
    EXPECT_EQ(p->id, "fusion-cad-v4");
    EXPECT_EQ(p->mechanics.homing_order, (std::array<std::uint8_t, 3>{ 2, 0, 1 }));
    EXPECT_EQ(p->mechanics.homing[2].seek, 180_rpm);
    EXPECT_EQ(p->mechanics.neutral_position->elbow, -60_deg);
    auto draft{ p->defaults };
    draft.reference[1] = { 45_rpm, 1_rpm, 72_s };
    draft.return_speed.z = 2_mm_s;
    draft.feed = 7_mm_s;
    draft.rotary_steps[1] = .25_deg;
    const auto text{ config::write_tuning(draft, *p) };
    ASSERT_TRUE(text) << text.error();
    const auto loaded{ config::read_tuning(*text, *p, hw) };
    ASSERT_TRUE(loaded) << loaded.error();
    auto mechanics{ p->mechanics };
    config::apply_tuning(mechanics, *loaded);
    EXPECT_EQ(mechanics.homing[1].seek, draft.reference[1].seek);
    EXPECT_EQ(mechanics.homing[1].latch, draft.reference[1].latch);
    EXPECT_EQ(mechanics.homing[1].timeout, draft.reference[1].timeout);
    EXPECT_EQ(mechanics.return_speed.z, 2_mm_s);
    EXPECT_EQ(mechanics.feed, 7_mm_s);
    EXPECT_EQ(loaded->rotary_steps[1], .25_deg);
}

TEST(MotionProfile, RejectsIncompleteAmbiguousAndIncompatibleDocuments)
{
    const auto hw{ simulator_hardware() };
    const auto text{ simulator_file() };
    for (const auto& change : { replace(text, "calibrated = false", "calibrated = false\ncalibrated = true"),
                                replace(text, "[geometry]", "[geometry]\n[geometry]"),
                                replace(text, "first_arm_mm = 205.0", ""),
                                replace(text, "first_arm_mm", "arm1"),
                                replace(text, "base_origin_mm = [0.0, 0.0, 0.0]", "base_origin_mm = [0.0]"),
                                replace(text, "schema_version = 1", "schema_version = 2"),
                                replace(text, "faa5e013e689bfa0", "0123456789abcdef"),
                                replace(text, "motor_reference_deg = 135.0", "motor_reference_deg = 0.0"),
                                replace(text, "maximum_seek_rpm = 110.0", "maximum_seek_rpm = 1000.0"),
                                replace(text, "maximum_feed_mm_s = 20.0", "maximum_feed_mm_s = nan"),
                                replace(text, "neutral_elbow_deg = -60.0", "neutral_elbow_deg = 250.0"),
                                replace(text, "motor = 2", "motor = 1"),
                                replace(text, "reference_forward = false", "reference_forward = true"),
                                replace(text, "\"z\", \"shoulder\", \"elbow\"", "\"z\", \"z\", \"z\"") }) {
        const auto different{ std::mismatch(change.begin(), change.end(), text.begin(), text.end()).first };
        SCOPED_TRACE(
          std::string_view(change).substr(static_cast<std::size_t>(different - change.begin()), 64));
        EXPECT_FALSE(config::read_profile(change, hw, Purpose::Simulation));
    }
    EXPECT_FALSE(
      config::read_profile(std::string(config::MAX_PROFILE_BYTES + 1, ' '), hw, Purpose::Simulation));
    EXPECT_FALSE(config::read_profile(text, hw, Purpose::Physical));
    const auto physical{ replace(text, "purpose = \"simulation\"", "purpose = \"physical\"") };
    EXPECT_FALSE(config::read_profile(physical, hw, Purpose::Physical));
    const auto commissioned{ replace(physical, "calibrated = false", "calibrated = true") };
    EXPECT_TRUE(config::read_profile(commissioned, hw, Purpose::Physical));
    EXPECT_TRUE(config::read_profile(text, hw, std::nullopt));
    EXPECT_TRUE(config::read_profile(commissioned, hw, std::nullopt));
    EXPECT_FALSE(config::read_profile(physical, hw, std::nullopt));
    EXPECT_FALSE(config::read_profile(replace(commissioned, "physical", "unknown"), hw, std::nullopt));
    EXPECT_FALSE(config::read_profile(commissioned, hw, Purpose::Simulation));
}

TEST(MotionProfile, TuningIsBoundToCalibrationAndCheckedAgainstMotorMapping)
{
    const auto hw{ simulator_hardware() };
    const auto file{ simulator_file() };
    const auto p{ config::read_profile(file, hw, Purpose::Simulation) };
    ASSERT_TRUE(p) << p.error();
    const auto documented{ config::read_profile("# operator annotation\n" + file, hw, Purpose::Simulation) };
    ASSERT_TRUE(documented);
    EXPECT_EQ(documented->fingerprint, p->fingerprint);
    const auto text{ config::write_tuning(p->defaults, *p) };
    ASSERT_TRUE(text);
    auto remap{ replace(file, "motor = 1", "motor = 0") };
    remap = replace(remap, "motor = 2", "motor = 1");
    remap = replace(remap, "motor = 0", "motor = 2");
    const auto other{ config::read_profile(remap, hw, Purpose::Simulation) };
    ASSERT_TRUE(other) << other.error();
    EXPECT_EQ(other->mechanics.motor_for_joint, (std::array<std::uint8_t, 3>{ 1, 0, 2 }));
    EXPECT_FALSE(config::read_tuning(*text, *other, hw));
    auto t{ p->defaults };
    t.reference[0].latch = t.reference[0].seek;
    EXPECT_FALSE(config::validate_tuning(t, *p, hw));
    t = p->defaults;
    t.reference[2].timeout = 91_s;
    EXPECT_FALSE(config::validate_tuning(t, *p, hw));
    t = p->defaults;
    t.return_speed.shoulder = 21_deg_s;
    EXPECT_FALSE(config::validate_tuning(t, *p, hw));
    t = p->defaults;
    t.feed = 21_mm_s;
    EXPECT_FALSE(config::validate_tuning(t, *p, hw));
    t = p->defaults;
    t.linear_steps[2] = 1000_mm;
    EXPECT_FALSE(config::validate_tuning(t, *p, hw));
}
