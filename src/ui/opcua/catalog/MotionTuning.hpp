#pragma once

#include "Values.hpp"
#include "common/motion/OperatingEnvelope.hpp"
#include "ui/app/services/Text.hpp"

namespace ui::opcua::catalog
{
    struct[[= Record{ .id = "MotionTuning", .input = true }]] MotionTuning
    {
        static constexpr Bounds INCREMENT{ .minimum = 0, .maximum = bounds::POSITION.maximum };
        static constexpr Bounds TIMEOUT{ .minimum = 0, .maximum = ::motion::operating::MAX_PROGRAM_SECONDS };
        [[
            = Field{ "Positive reference approach shaft speeds by shoulder, elbow, Z", Units::rpm },
            = bounds::SPEED
        ]] std::array<pnm::units::AngularVelocity, 3>
          seek{};
        [[
            = Field{ "Positive re-latch shaft speeds below each seek speed", Units::rpm },
            = bounds::SPEED
        ]] std::array<pnm::units::AngularVelocity, 3>
          latch{};
        [[ = Field{ "Reference timeouts by shoulder, elbow, Z" }, = TIMEOUT ]] std::array<pnm::units::Time, 3>
          timeout{};
        [[ = Field{ "Return-to-neutral speeds for shoulder and elbow" },
           = bounds::SPEED ]] std::array<pnm::units::AngularVelocity, 2>
          rotary_return{};
        [[ = Field{ "Return-to-neutral speed for Z" },
           = bounds::SPEED ]] pnm::units::Velocity linear_return{};
        [[ = Field{ "Default Cartesian feed" }, = bounds::SPEED ]] pnm::units::Velocity feed{};
        [[ = Field{ "Increasing positive rotary jog increments" }, =
           INCREMENT ]] std::array<pnm::units::Angle, 3>
          rotary_steps{};
        [[ = Field{ "Increasing positive linear jog increments" }, =
           INCREMENT ]] std::array<pnm::units::Distance, 3>
          linear_steps{};

        bool operator==(const MotionTuning&) const = default;
    };

    struct[[= Record{ .id = "MotionSettings" }]] MotionSettings
    {
        [[= Field{ "An active profile provides editable tuning" }]] bool available{};
        [[= Field{ "Active settings revision for optimistic concurrency",
                   Role::Identifier }]] std::uint64_t revision{};
        [[= Field{ "Hardware fingerprint", Role::Identifier }]] std::uint64_t hardware{};
        [[= Field{ "Commissioned profile identifier" }]] services::Text<services::text_capacity::LABEL>
          profile{};
        [[= Field{ "Commissioned profile revision", Role::Identifier }]] std::uint32_t profile_revision{};
        [[= Field{
          "Current tuning source or commissioning issue" }]] services::Text<services::text_capacity::DETAIL>
          status{};
        [[= Field{ "Active operator settings" }]] MotionTuning tuning{};
        [[= Field{ "Maximum reference approach shaft speeds by shoulder, elbow, Z",
                   Units::rpm }]] std::array<pnm::units::AngularVelocity, 3>
          maximum_seek{};
        [[= Field{ "Maximum return-to-neutral joint speeds" }]] JointVelocity maximum_return{};
        [[= Field{ "Maximum Cartesian feed" }]] pnm::units::Velocity maximum_feed{};
        [[= Field{ "Maximum rotary jog increment" }]] pnm::units::Angle maximum_rotary_step{};
        [[= Field{ "Maximum linear jog increment" }]] pnm::units::Distance maximum_linear_step{};
    };
}
