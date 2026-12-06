#pragma once

#include "ui/motion/RobotConfiguration.hpp"
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace ui::config
{
    inline constexpr std::size_t MAX_PROFILE_BYTES{ 16UZ * 1024 };
    inline constexpr std::size_t MAX_TUNING_BYTES{ 4UZ * 1024 };

    struct ReferenceTuning
    {
        pnm::units::AngularVelocity seek{}, latch{};
        pnm::units::Time timeout{};
    };

    struct MotionTuning
    {
        std::array<ReferenceTuning, 3> reference{};
        motion::ScaraKinematics::JointVelocity return_speed{};
        pnm::units::Velocity feed{};
        std::array<pnm::units::Angle, 3> rotary_steps{};
        std::array<pnm::units::Distance, 3> linear_steps{};
    };

    struct MotionProfile
    {
        std::string id;
        std::uint32_t revision{};
        std::uint64_t fingerprint{};
        motion::RobotConfiguration mechanics{};
        MotionTuning defaults{};
        std::array<pnm::units::AngularVelocity, 3> maximum_seek{};
        pnm::units::Velocity maximum_feed{};
        motion::ScaraKinematics::JointVelocity maximum_return{};
        pnm::units::Angle maximum_rotary_step{};
        pnm::units::Distance maximum_linear_step{};
    };

    [[nodiscard]] std::expected<MotionProfile, std::string> read_profile(
      std::string_view text,
      const ::motion::trajectory::Capabilities& hardware,
      std::optional<motion::RobotConfiguration::Purpose> required_purpose);
    [[nodiscard]] std::expected<MotionProfile, std::string> plant_profile(
      const motion::RobotConfiguration& configuration,
      const ::motion::trajectory::Capabilities& hardware);
    [[nodiscard]] std::expected<MotionTuning, std::string> read_tuning(
      std::string_view text,
      const MotionProfile& profile,
      const ::motion::trajectory::Capabilities& hardware);
    [[nodiscard]] std::expected<std::string, std::string> write_tuning(const MotionTuning& tuning,
                                                                       const MotionProfile& profile);
    [[nodiscard]] std::expected<void, std::string> validate_tuning(
      const MotionTuning& tuning,
      const MotionProfile& profile,
      const ::motion::trajectory::Capabilities& hardware);
    void apply_tuning(motion::RobotConfiguration& mechanics, const MotionTuning& tuning);
}
