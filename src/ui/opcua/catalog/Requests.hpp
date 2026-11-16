#pragma once
#include "Records.hpp"
#include "common/motion/Motor.hpp"
namespace ui::opcua::catalog
{
    template<bool Linear>
    struct[[= Record{ Linear ? Identity{ "LinearMove" } : Identity{ "RotaryMove" }, true }]] AxisMove
    {
        static constexpr Units POSITION{ Linear ? Units::mm : Units::deg };
        static constexpr Units SPEED{ Linear ? Units::mm_s : Units::deg_s };
        [[ = Field{ "Target or displacement", POSITION }, = Bounds{ -1e6, 1e6 } ]] Measure<POSITION>
          position{};
        [[ = Field{ "Zero selects configured default", SPEED }, = Bounds{ 0, 1e6 } ]] Measure<SPEED> speed{};
        [[
            = Field{ "Zero selects configured acceleration default", Linear ? Units::mm_s2 : Units::deg_s2 },
            = Bounds{ 0, 1e12 }
        ]] Measure<Linear ? Units::mm_s2 : Units::deg_s2>
          acceleration{}, deceleration{};
        [[
            = Field{ "Zero selects configured jerk default", Linear ? Units::mm_s3 : Units::deg_s3 },
            = Bounds{ 0, 1e15 }
        ]] Measure<Linear ? Units::mm_s3 : Units::deg_s3>
          jerk{};
        [[ = Field{ "Zero selects configured timeout", Units::s }, = Bounds{ 0, 3600 } ]] Measure<Units::s>
          timeout{};
        services::Command command(services::Kind kind, unsigned axis) const
        {
            return { .kind = kind,
                     .axis = axis,
                     .position = { position, 0, 0 },
                     .speed = speed,
                     .acceleration = acceleration,
                     .deceleration = deceleration,
                     .jerk = jerk,
                     .timeout = timeout };
        }
    };
    template<bool Linear>
    struct[[= Record{ Linear ? Identity{ "LinearJog" } : Identity{ "RotaryJog" }, true }]] AxisJog
    {
        [[
            = Field{ "Signed joint velocity", Linear ? Units::mm_s : Units::deg_s },
            = Bounds{ -1e6, 1e6 }
        ]] Measure<Linear ? Units::mm_s : Units::deg_s>
          speed{};
        [[ = Field{ "Time before deceleration is requested", Units::s },
           = Bounds{ 0, 3600 } ]] Measure<Units::s>
          duration{ 1 };
        [[= Field{ "Requires explicit held-job heartbeat supervision" }]] bool held{};
        [[
            = Field{ "Zero selects configured acceleration default", Linear ? Units::mm_s2 : Units::deg_s2 },
            = Bounds{ 0, 1e12 }
        ]] Measure<Linear ? Units::mm_s2 : Units::deg_s2>
          acceleration{}, deceleration{};
        [[
            = Field{ "Zero selects configured jerk default", Linear ? Units::mm_s3 : Units::deg_s3 },
            = Bounds{ 0, 1e15 }
        ]] Measure<Linear ? Units::mm_s3 : Units::deg_s3>
          jerk{};
        [[ = Field{ "Zero selects configured timeout", Units::s }, = Bounds{ 0, 3600 } ]] Measure<Units::s>
          timeout{};
        services::Command command(unsigned axis) const
        {
            return { .kind = services::Kind::AxisJog,
                     .axis = axis,
                     .speed = speed,
                     .acceleration = acceleration,
                     .deceleration = deceleration,
                     .jerk = jerk,
                     .timeout = timeout,
                     .duration = duration,
                     .continuous = held };
        }
    };
    template<bool Cartesian>
    struct[[= Record{ Cartesian ? Identity{ "CartesianMove" } : Identity{ "JointMove" }, true }]] RobotMove
    {
        [[= Field{ "Requested destination or displacement" }]] std::
          conditional_t<Cartesian, CartesianPosition, JointPosition>
            position{};
        [[
            = Field{ "Configured velocity factor; zero selects default", Units::fraction },
            = Bounds{ 0, 1 }
        ]] double speed{ .25 };
        [[
            = Field{ "Configured acceleration factor; zero selects default", Units::fraction },
            = Bounds{ 0, 1 }
        ]] double acceleration{ 1 };
        [[
            = Field{ "Configured deceleration factor; zero selects default", Units::fraction },
            = Bounds{ 0, 1 }
        ]] double deceleration{ 1 };
        [[
            = Field{ "Configured jerk factor; zero selects default", Units::fraction },
            = Bounds{ 0, 1 }
        ]] double jerk{ 1 };
        [[ = Field{ "Zero selects configured timeout", Units::s }, = Bounds{ 0, 3600 } ]] Measure<Units::s>
          timeout{};
        services::Command command(services::Kind kind) const
        {
            return { .kind = kind,
                     .position = position.values(),
                     .speed = speed,
                     .acceleration = acceleration,
                     .deceleration = deceleration,
                     .jerk = jerk,
                     .timeout = timeout };
        }
    };
    struct[[= Record{ "CartesianJog", true }]] CartesianJog
    {
        [[
            = Field{ "Cartesian direction, normalized by the existing planner", Units::fraction },
            = Bounds{ -1, 1 }
        ]] std::array<double, 3>
          direction{};
        [[ = Field{ "Configured velocity factor", Units::fraction }, = Bounds{ 0, 1 } ]] double speed{ .1 };
        [[ = Field{ "Time before deceleration is requested", Units::s },
           = Bounds{ 0, 3600 } ]] Measure<Units::s>
          duration{ 1 };
        [[= Field{ "Requires held-job heartbeat supervision" }]] bool held{};
        [[
            = Field{ "Configured dynamics factors; zero selects default", Units::fraction },
            = Bounds{ 0, 1 }
        ]] double acceleration{ 1 },
          deceleration{ 1 }, jerk{ 1 };
        [[ = Field{ "Zero selects configured timeout", Units::s }, = Bounds{ 0, 3600 } ]] Measure<Units::s>
          timeout{};
        services::Command command() const
        {
            return { .kind = services::Kind::PointJog,
                     .position = direction,
                     .speed = speed,
                     .acceleration = acceleration,
                     .deceleration = deceleration,
                     .jerk = jerk,
                     .timeout = timeout,
                     .duration = duration,
                     .continuous = held };
        }
    };
    struct[[= Record{ "MotorMove", true }]] MotorMove
    {
        [[ = Field{ "Shaft target or displacement", Units::deg }, = Bounds{ -1e9, 1e9 } ]] Measure<Units::deg>
          position{};
        [[ = Field{ "Shaft velocity", Units::rpm }, = Bounds{ -1e6, 1e6 } ]] Measure<Units::rpm> speed{};
        [[ = Field{ "Zero selects configured acceleration", Units::rpm_s },
           = Bounds{ 0, 1e12 } ]] Measure<Units::rpm_s>
          acceleration{}, deceleration{};
        [[ = Field{ "Zero selects configured jerk", Units::rpm_s2 },
           = Bounds{ 0, 1e15 } ]] Measure<Units::rpm_s2>
          jerk{};
        [[ = Field{ "Zero selects configured timeout", Units::s }, = Bounds{ 0, 3600 } ]] Measure<Units::s>
          timeout{};
        [[= Field{ "Raw queue buffering mode" }]] ::motion::MotorBuffer buffer{};
        [[= Field{ "Explicitly confirm replacement; cannot replace another source's queue" }]] bool
          confirm_replacement{};
        services::Command command(services::Kind kind, unsigned motor) const
        {
            return { .kind = kind,
                     .axis = motor,
                     .position = { position, 0, 0 },
                     .speed = speed,
                     .acceleration = acceleration,
                     .deceleration = deceleration,
                     .jerk = jerk,
                     .timeout = timeout,
                     .buffer = unsigned(buffer),
                     .confirmed = confirm_replacement };
        }
    };
    struct[[= Record{ "MotorHome", true }]] MotorHome
    {
        [[ = Field{ "Signed seek velocity", Units::rpm }, = Bounds{ -1e6, 1e6 } ]] Measure<Units::rpm>
          speed{};
        [[ = Field{ "Slow latch speed", Units::rpm }, = Bounds{ 0, 1e6 } ]] Measure<Units::rpm> latch{ .5 };
        [[ = Field{ "Zero selects configured acceleration", Units::rpm_s },
           = Bounds{ 0, 1e12 } ]] Measure<Units::rpm_s>
          acceleration{}, deceleration{};
        [[ = Field{ "Zero selects configured jerk", Units::rpm_s2 },
           = Bounds{ 0, 1e15 } ]] Measure<Units::rpm_s2>
          jerk{};
        [[ = Field{ "Zero selects configured timeout", Units::s }, = Bounds{ 0, 3600 } ]] Measure<Units::s>
          timeout{};
        [[= Field{ "Confirm replacement of own active raw queue" }]] bool confirm_replacement{};
        services::Command command(unsigned motor) const
        {
            return { .kind = services::Kind::MotorHome,
                     .axis = motor,
                     .speed = speed,
                     .acceleration = acceleration,
                     .deceleration = deceleration,
                     .jerk = jerk,
                     .timeout = timeout,
                     .latch = latch,
                     .confirmed = confirm_replacement };
        }
    };
    struct[[= Record{ "MotorSpeed", true }]] MotorSpeed
    {
        [[ = Field{ "Requested shaft velocity", Units::rpm }, = Bounds{ -1e6, 1e6 } ]] Measure<Units::rpm>
          speed{};
        services::Command command(unsigned motor) const
        {
            return { .kind = services::Kind::MotorSpeed, .axis = motor, .speed = speed };
        }
    };
    struct[[= Record{ "MotorDynamics", true }]] MotorDynamics
    {
        [[ = Field{ "Shaft acceleration", Units::rpm_s }, = Bounds{ 0, 1e12 } ]] Measure<Units::rpm_s>
          acceleration{}, deceleration{};
        [[ = Field{ "Shaft jerk", Units::rpm_s2 }, = Bounds{ 0, 1e15 } ]] Measure<Units::rpm_s2> jerk{};
        services::Command command(unsigned motor) const
        {
            return { .kind = services::Kind::MotorDefaults,
                     .axis = motor,
                     .acceleration = acceleration,
                     .deceleration = deceleration,
                     .jerk = jerk };
        }
    };

}
