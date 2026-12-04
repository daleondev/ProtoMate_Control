#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"
#include "../Requests.hpp"

namespace ui::opcua::catalog
{
    template<unsigned Index>
    struct Motor
    {
        [[= Method{ "Cached raw motor dynamics; no IO request",
                    Access::ReadOnly }]] static MotorDefaults readDefaults(Call& call)
        {
            return call.motorDefaults(Index);
        }
        [[= Method{ "Existing raw motor MotorRelative semantics; shaft units" }]] static Receipt moveRelative(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] MotorMove motion)
        {
            return c.submit(motion.command(services::Kind::MotorRelative, Index));
        }
        [[= Method{ "Existing raw motor MotorAbsolute semantics; shaft units" }]] static Receipt moveAbsolute(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] MotorMove motion)
        {
            return c.submit(motion.command(services::Kind::MotorAbsolute, Index));
        }
        [[= Method{ "Existing raw motor MotorHome semantics; shaft units" }]] static Receipt home(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] MotorHome motion)
        {
            return c.submit(motion.command(Index));
        }
        [[= Method{ "Existing raw motor MotorSpeed semantics; shaft units" }]] static Receipt setSpeed(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] MotorSpeed motion)
        {
            return c.submit(motion.command(Index));
        }
        [[= Method{ "Existing raw motor MotorDefaults semantics; shaft units" }]] static Receipt setDefaults(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] MotorDynamics motion)
        {
            return c.submit(motion.command(Index));
        }
        [[= Method{ "Immediate raw motor abort and existing reference invalidation" }]] static Receipt abort(
          CommandCall& c)
        {
            return c.submit({ .kind = services::Kind::MotorAbort, .axis = Index });
        }
        static constexpr auto FEEDBACK_QUALITY{ Index == 0   ? Quality::Motor1Feedback
                                                : Index == 1 ? Quality::Motor2Feedback
                                                             : Quality::Motor3Feedback };
        [[= Variable{ "CommandedPosition", "Shaft degrees", Units::deg }]] pnm::units::Angle commanded{};
        [[= Variable{ "FeedbackPosition",
                      "Shaft feedback degrees; validity published separately",
                      Units::deg,
                      FEEDBACK_QUALITY }]] pnm::units::Angle feedback{};
        [[= Variable{ "Shaft speed", Units::rpm }]] pnm::units::AngularVelocity velocity{};
        [[= Variable{ "Configured driver type" }]] services::Text<32> driver{};
        [[= Variable{ "Reported driver readiness" }]] bool ready{};
        [[= Variable{ "Active or latched driver fault" }]] bool fault{};
        [[= Variable{ "Typed driver fault code", Role::Index }]] std::uint32_t fault_code{};
        [[= Variable{ "Reported driver warning" }]] bool warning{};
        [[= Variable{ "ReferenceSwitch", "Reference/hard-limit input" }]] bool reference{};
        [[= Variable{ "FeedbackValid", "Feedback is valid" }]] bool valid{};
        [[= Variable{ "EncoderFeedback",
                      "Encoder if true; driver-phase estimate otherwise" }]] bool encoder{};
        [[= Variable{ "Existing job ID", Role::Identifier }]] std::uint64_t owner{};
    };
    struct Motors
    {
        [[= Object{}]] Motor<0> m1;
        [[= Object{}]] Motor<1> m2;
        [[= Object{}]] Motor<2> m3;
    };
}
