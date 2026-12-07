#pragma once
#include "Quantity.hpp"
#include "Records.hpp"
#include "common/motion/Motor.hpp"
#include <type_traits>

namespace ui::opcua::catalog
{
    using pnm::units::literals::operator""_fraction;
    using pnm::units::literals::operator""_rpm;
    using pnm::units::literals::operator""_s;

    inline constexpr auto DEFAULT_MOVE_SPEED{ 0.25_fraction }, DEFAULT_JOG_SPEED{ 0.1_fraction };
    inline constexpr auto DEFAULT_DYNAMICS_FACTOR{ 1.0_fraction };
    inline constexpr auto DEFAULT_LATCH_SPEED{ 0.5_rpm };

    template<bool Linear>
    struct AxisQuantities
    {
        using Position = std::conditional_t<Linear, pnm::units::Distance, pnm::units::Angle>;
        using Velocity = std::conditional_t<Linear, pnm::units::Velocity, pnm::units::AngularVelocity>;
        using Acceleration =
          std::conditional_t<Linear, pnm::units::Acceleration, pnm::units::AngularAcceleration>;
        using Jerk = std::conditional_t<Linear, pnm::units::Jerk, pnm::units::AngularJerk>;
        static constexpr auto POSITION{ Linear ? Units::mm : Units::deg };
        static constexpr auto VELOCITY{ Linear ? Units::mm_s : Units::deg_s };
        static constexpr auto ACCELERATION{ Linear ? Units::mm_s2 : Units::deg_s2 };
        static constexpr auto JERK{ Linear ? Units::mm_s3 : Units::deg_s3 };
    };

    template<bool Linear>
    struct[[= Record{ .id = Linear ? Identity{ "LinearMove" } : Identity{ "RotaryMove" }, .input = true }]]
      AxisMove
    {
        using AxisUnits = AxisQuantities<Linear>;
        [[ = Field{ "Target or displacement" }, = bounds::POSITION ]] typename AxisUnits::Position position{};
        [[ = Field{ "Zero selects configured default" }, = bounds::SPEED ]]
          typename AxisUnits::Velocity speed{};
        [[ = Field{ "Zero selects configured acceleration default" }, = bounds::ACCELERATION ]]
          typename AxisUnits::Acceleration acceleration{},
          deceleration{};
        [[ = Field{ "Zero selects configured jerk default" }, = bounds::JERK ]]
          typename AxisUnits::Jerk jerk{};
        [[ = Field{ "Zero selects configured timeout" }, = bounds::SECONDS ]] pnm::units::Time timeout{};
        services::Command command(services::Kind kind, unsigned axis) const
        {
            return { .kind = kind,
                     .axis = axis,
                     .position = { to_wire<AxisUnits::POSITION>(position), 0, 0 },
                     .speed = to_wire<AxisUnits::VELOCITY>(speed),
                     .acceleration = to_wire<AxisUnits::ACCELERATION>(acceleration),
                     .deceleration = to_wire<AxisUnits::ACCELERATION>(deceleration),
                     .jerk = to_wire<AxisUnits::JERK>(jerk),
                     .timeout = to_wire<Units::s>(timeout) };
        }
    };
    template<bool Linear>
    struct[[= Record{ .id = Linear ? Identity{ "LinearJog" } : Identity{ "RotaryJog" }, .input = true }]]
      AxisJog
    {
        using AxisUnits = AxisQuantities<Linear>;
        [[ = Field{ "Signed joint velocity" }, = bounds::SIGNED_SPEED ]] typename AxisUnits::Velocity speed{};
        [[ = Field{ "Time before deceleration is requested" },
           = bounds::SECONDS ]] pnm::units::Time duration{ 1_s };
        [[= Field{ "Requires explicit held-job heartbeat supervision" }]] bool held{};
        [[ = Field{ "Zero selects configured acceleration default" }, = bounds::ACCELERATION ]]
          typename AxisUnits::Acceleration acceleration{},
          deceleration{};
        [[ = Field{ "Zero selects configured jerk default" }, = bounds::JERK ]]
          typename AxisUnits::Jerk jerk{};
        [[ = Field{ "Zero selects configured timeout" }, = bounds::SECONDS ]] pnm::units::Time timeout{};
        services::Command command(unsigned axis) const
        {
            return { .kind = services::Kind::AxisJog,
                     .axis = axis,
                     .speed = to_wire<AxisUnits::VELOCITY>(speed),
                     .acceleration = to_wire<AxisUnits::ACCELERATION>(acceleration),
                     .deceleration = to_wire<AxisUnits::ACCELERATION>(deceleration),
                     .jerk = to_wire<AxisUnits::JERK>(jerk),
                     .timeout = to_wire<Units::s>(timeout),
                     .duration = to_wire<Units::s>(duration),
                     .continuous = held };
        }
    };
    template<bool Cartesian>
    struct[[= Record{ .id = Cartesian ? Identity{ "CartesianMove" } : Identity{ "JointMove" },
                      .input = true }]] RobotMove
    {
        [[= Field{ "Requested destination or displacement" }]] std::
          conditional_t<Cartesian, CartesianPosition, JointPosition>
            position{};
        [[ = Field{ "Configured velocity factor; zero selects default" },
           = bounds::FACTOR ]] pnm::units::Ratio speed{ DEFAULT_MOVE_SPEED };
        [[ = Field{ "Configured acceleration factor; zero selects default" },
           = bounds::FACTOR ]] pnm::units::Ratio acceleration{ DEFAULT_DYNAMICS_FACTOR };
        [[ = Field{ "Configured deceleration factor; zero selects default" },
           = bounds::FACTOR ]] pnm::units::Ratio deceleration{ DEFAULT_DYNAMICS_FACTOR };
        [[ = Field{ "Configured jerk factor; zero selects default" },
           = bounds::FACTOR ]] pnm::units::Ratio jerk{ DEFAULT_DYNAMICS_FACTOR };
        [[ = Field{ "Zero selects configured timeout" }, = bounds::SECONDS ]] pnm::units::Time timeout{};
        services::Command command(services::Kind kind) const
        {
            return { .kind = kind,
                     .position = position.values(),
                     .speed = to_wire<Units::fraction>(speed),
                     .acceleration = to_wire<Units::fraction>(acceleration),
                     .deceleration = to_wire<Units::fraction>(deceleration),
                     .jerk = to_wire<Units::fraction>(jerk),
                     .timeout = to_wire<Units::s>(timeout) };
        }
    };
    struct[[= Record{ .id = "CartesianJog", .input = true }]] CartesianJog
    {
        [[ = Field{ "Cartesian direction, normalized by the existing planner" },
           = bounds::DIRECTION ]] std::array<pnm::units::Ratio, 3>
          direction{};
        [[ = Field{ "Configured velocity factor" },
           = bounds::FACTOR ]] pnm::units::Ratio speed{ DEFAULT_JOG_SPEED };
        [[ = Field{ "Time before deceleration is requested" },
           = bounds::SECONDS ]] pnm::units::Time duration{ 1_s };
        [[= Field{ "Requires held-job heartbeat supervision" }]] bool held{};
        [[ = Field{ "Configured dynamics factors; zero selects default" },
           = bounds::FACTOR ]] pnm::units::Ratio acceleration{ DEFAULT_DYNAMICS_FACTOR },
          deceleration{ DEFAULT_DYNAMICS_FACTOR }, jerk{ DEFAULT_DYNAMICS_FACTOR };
        [[ = Field{ "Zero selects configured timeout" }, = bounds::SECONDS ]] pnm::units::Time timeout{};
        services::Command command() const
        {
            return { .kind = services::Kind::PointJog,
                     .position = to_wire<Units::fraction>(direction),
                     .speed = to_wire<Units::fraction>(speed),
                     .acceleration = to_wire<Units::fraction>(acceleration),
                     .deceleration = to_wire<Units::fraction>(deceleration),
                     .jerk = to_wire<Units::fraction>(jerk),
                     .timeout = to_wire<Units::s>(timeout),
                     .duration = to_wire<Units::s>(duration),
                     .continuous = held };
        }
    };
    struct[[= Record{ .id = "MotorMove", .input = true }]] MotorMove
    {
        [[ = Field{ "Shaft target or displacement" },
           = bounds::SHAFT_POSITION ]] pnm::units::Angle position{};
        [[ = Field{ "Shaft velocity", Units::rpm },
           = bounds::SIGNED_SPEED ]] pnm::units::AngularVelocity speed{};
        [[ = Field{ "Zero selects configured acceleration", Units::rpm_s },
           = bounds::ACCELERATION ]] pnm::units::AngularAcceleration acceleration{},
          deceleration{};
        [[ = Field{ "Zero selects configured jerk", Units::rpm_s2 },
           = bounds::JERK ]] pnm::units::AngularJerk jerk{};
        [[ = Field{ "Zero selects configured timeout" }, = bounds::SECONDS ]] pnm::units::Time timeout{};
        [[= Field{ "Raw queue buffering mode" }]] ::motion::MotorBuffer buffer{};
        [[= Field{ "Explicitly confirm replacement; cannot replace another source's queue" }]] bool
          confirm_replacement{};
        services::Command command(services::Kind kind, unsigned motor) const
        {
            return { .kind = kind,
                     .axis = motor,
                     .position = { to_wire<Units::deg>(position), 0, 0 },
                     .speed = to_wire<Units::rpm>(speed),
                     .acceleration = to_wire<Units::deg_s2>(acceleration),
                     .deceleration = to_wire<Units::deg_s2>(deceleration),
                     .jerk = to_wire<Units::deg_s3>(jerk),
                     .timeout = to_wire<Units::s>(timeout),
                     .buffer = unsigned(buffer),
                     .confirmed = confirm_replacement };
        }
    };
    struct[[= Record{ .id = "MotorHome", .input = true }]] MotorHome
    {
        [[ = Field{ "Signed seek velocity", Units::rpm },
           = bounds::SIGNED_SPEED ]] pnm::units::AngularVelocity speed{};
        [[ = Field{ "Slow latch speed", Units::rpm },
           = bounds::SPEED ]] pnm::units::AngularVelocity latch{ DEFAULT_LATCH_SPEED };
        [[ = Field{ "Zero selects configured acceleration", Units::rpm_s },
           = bounds::ACCELERATION ]] pnm::units::AngularAcceleration acceleration{},
          deceleration{};
        [[ = Field{ "Zero selects configured jerk", Units::rpm_s2 },
           = bounds::JERK ]] pnm::units::AngularJerk jerk{};
        [[ = Field{ "Zero selects configured timeout" }, = bounds::SECONDS ]] pnm::units::Time timeout{};
        [[= Field{ "Confirm replacement of own active raw queue" }]] bool confirm_replacement{};
        services::Command command(unsigned motor) const
        {
            return { .kind = services::Kind::MotorHome,
                     .axis = motor,
                     .speed = to_wire<Units::rpm>(speed),
                     .acceleration = to_wire<Units::deg_s2>(acceleration),
                     .deceleration = to_wire<Units::deg_s2>(deceleration),
                     .jerk = to_wire<Units::deg_s3>(jerk),
                     .timeout = to_wire<Units::s>(timeout),
                     .latch = to_wire<Units::rpm>(latch),
                     .confirmed = confirm_replacement };
        }
    };
    struct[[= Record{ .id = "MotorSpeed", .input = true }]] MotorSpeed
    {
        [[ = Field{ "Requested shaft velocity", Units::rpm },
           = bounds::SIGNED_SPEED ]] pnm::units::AngularVelocity speed{};
        services::Command command(unsigned motor) const
        {
            return { .kind = services::Kind::MotorSpeed, .axis = motor, .speed = to_wire<Units::rpm>(speed) };
        }
    };
    struct[[= Record{ .id = "MotorDynamics", .input = true }]] MotorDynamics
    {
        [[ = Field{ "Shaft acceleration", Units::rpm_s },
           = bounds::ACCELERATION ]] pnm::units::AngularAcceleration acceleration{},
          deceleration{};
        [[ = Field{ "Shaft jerk", Units::rpm_s2 }, = bounds::JERK ]] pnm::units::AngularJerk jerk{};
        services::Command command(unsigned motor) const
        {
            return { .kind = services::Kind::MotorDefaults,
                     .axis = motor,
                     .acceleration = to_wire<Units::deg_s2>(acceleration),
                     .deceleration = to_wire<Units::deg_s2>(deceleration),
                     .jerk = to_wire<Units::deg_s3>(jerk) };
        }
    };

}
