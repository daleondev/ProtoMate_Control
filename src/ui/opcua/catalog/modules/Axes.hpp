#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"
#include "../Requests.hpp"
#include <array>

namespace ui::opcua::catalog
{
    enum class AxisKind : std::uint8_t
    {
        Rotary,
        Linear
    };

    template<AxisKind Kind>
    struct AxisTelemetry;

    template<>
    struct AxisTelemetry<AxisKind::Rotary>
    {
        [[= Variable{ "CommandedPosition",
                      "Commanded joint position",
                      Units::deg,
                      Quality::Configured }]] pnm::units::Angle commanded{};
        [[= Variable{ "FeedbackPosition",
                      "Estimated feedback; see provenance and validity",
                      Units::deg,
                      Quality::ObjectFeedback }]] pnm::units::Angle feedback{};
        [[= Variable{ "Reported velocity",
                      Units::deg_s,
                      Quality::Configured }]] pnm::units::AngularVelocity velocity{};
        [[= Variable{ "Configured lower soft limit",
                      Units::deg,
                      Quality::Configured }]] pnm::units::Angle minimum{};
        [[= Variable{ "Configured upper soft limit",
                      Units::deg,
                      Quality::Configured }]] pnm::units::Angle maximum{};
        [[= Variable{ "MaximumSpeed",
                      "Configured velocity limit",
                      Units::deg_s,
                      Quality::Configured }]] pnm::units::AngularVelocity max_speed{};
    };

    template<>
    struct AxisTelemetry<AxisKind::Linear>
    {
        [[= Variable{ "CommandedPosition",
                      "Commanded joint position",
                      Units::mm,
                      Quality::Configured }]] pnm::units::Distance commanded{};
        [[= Variable{ "FeedbackPosition",
                      "Estimated feedback; see provenance and validity",
                      Units::mm,
                      Quality::ObjectFeedback }]] pnm::units::Distance feedback{};
        [[= Variable{ "Reported velocity",
                      Units::mm_s,
                      Quality::Configured }]] pnm::units::Velocity velocity{};
        [[= Variable{ "Configured lower soft limit",
                      Units::mm,
                      Quality::Configured }]] pnm::units::Distance minimum{};
        [[= Variable{ "Configured upper soft limit",
                      Units::mm,
                      Quality::Configured }]] pnm::units::Distance maximum{};
        [[= Variable{ "MaximumSpeed",
                      "Configured velocity limit",
                      Units::mm_s,
                      Quality::Configured }]] pnm::units::Velocity max_speed{};
    };

    template<AxisKind Kind, unsigned Joint>
    struct Axis : AxisTelemetry<Kind>
    {
        static constexpr auto FEEDBACK_QUALITY{
            std::array{ Quality::Axis1Feedback, Quality::Axis2Feedback, Quality::Axis3Feedback }.at(Joint)
        };
        [[= Method{ "Relative axis move; native axis units and configured defaults" }]] static Receipt
          moveRelative(CommandCall& c,
                       [[= Field{
                         "Validated command parameters" }]] AxisMove<Kind == AxisKind::Linear> motion)
        {
            return c.submit(motion.command(services::Kind::AxisRelative, Joint));
        }
        [[= Method{ "Absolute axis move; requires reference" }]] static Receipt moveAbsolute(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] AxisMove<Kind == AxisKind::Linear> motion)
        {
            return c.submit(motion.command(services::Kind::AxisAbsolute, Joint));
        }
        [[= Method{ "Timed or supervised held axis jog" }]] static Receipt jog(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] AxisJog<Kind == AxisKind::Linear> motion)
        {
            return c.submit(motion.command(Joint));
        }
        [[= Method{ "Existing axis reference procedure" }]] static Receipt home(CommandCall& c)
        {
            return c.submit({ .kind = services::Kind::AxisHome, .axis = Joint });
        }
        [[= Method{
          "Controlled stop of axis or owning coordinated group" }]] static Receipt stop(CommandCall& c)
        {
            return c.submit({ .kind = services::Kind::AxisStop, .axis = Joint });
        }
        [[= Variable{ "Successful reference established" }]] bool referenced{};
        [[= Variable{ "Feedback validity" }]] bool feedback_valid{};
        [[= Variable{ "EncoderFeedback",
                      "Encoder if true; driver-phase estimate otherwise" }]] bool encoder{};
        [[= Variable{ "Existing execution job ID, zero when idle", Role::Identifier }]] std::uint64_t owner{};
    };
    struct Axes
    {
        [[= Object{ .description = "First rotary axis" }]] Axis<AxisKind::Rotary, 0> axis1;
        [[= Object{ .description = "Second rotary axis" }]] Axis<AxisKind::Rotary, 1> axis2;
        [[= Object{ .description = "Linear axis" }]] Axis<AxisKind::Linear, 2> axis3;
    };
}
