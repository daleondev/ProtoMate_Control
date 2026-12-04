#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"
#include "../Requests.hpp"

namespace ui::opcua::catalog
{
    template<unsigned Index>
    struct Axis
    {
        [[= Method{ "Relative axis move; native axis units and configured defaults" }]] static Receipt
          moveRelative(CommandCall& c,
                       [[= Field{ "Validated command parameters" }]] AxisMove<Index == 2> motion)
        {
            return c.submit(motion.command(services::Kind::AxisRelative, Index));
        }
        [[= Method{ "Absolute axis move; requires reference" }]] static Receipt moveAbsolute(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] AxisMove<Index == 2> motion)
        {
            return c.submit(motion.command(services::Kind::AxisAbsolute, Index));
        }
        [[= Method{ "Timed or supervised held axis jog" }]] static Receipt jog(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] AxisJog<Index == 2> motion)
        {
            return c.submit(motion.command(Index));
        }
        [[= Method{ "Existing axis reference procedure" }]] static Receipt home(CommandCall& c)
        {
            return c.submit({ .kind = services::Kind::AxisHome, .axis = Index });
        }
        [[= Method{
          "Controlled stop of axis or owning coordinated group" }]] static Receipt stop(CommandCall& c)
        {
            return c.submit({ .kind = services::Kind::AxisStop, .axis = Index });
        }
        using Position = typename AxisQuantities<Index == 2>::Position;
        using Velocity = typename AxisQuantities<Index == 2>::Velocity;
        static constexpr Quality FEEDBACK_QUALITY{ Index == 0   ? Quality::Axis1Feedback
                                                   : Index == 1 ? Quality::Axis2Feedback
                                                                : Quality::Axis3Feedback };
        [[= Variable{ "CommandedPosition",
                      "Commanded joint position",
                      Quality::Configured }]] Position commanded{};
        [[= Variable{ "FeedbackPosition",
                      "Estimated feedback; see provenance and validity",
                      FEEDBACK_QUALITY }]] Position feedback{};
        [[= Variable{ "Reported velocity", Quality::Configured }]] Velocity velocity{};
        [[= Variable{ "Configured lower soft limit", Quality::Configured }]] Position minimum{};
        [[= Variable{ "Configured upper soft limit", Quality::Configured }]] Position maximum{};
        [[= Variable{ "MaximumSpeed",
                      "Configured velocity limit",
                      Quality::Configured }]] Velocity max_speed{};
        [[= Variable{ "Successful reference established" }]] bool referenced{};
        [[= Variable{ "Feedback validity" }]] bool feedback_valid{};
        [[= Variable{ "EncoderFeedback",
                      "Encoder if true; driver-phase estimate otherwise" }]] bool encoder{};
        [[= Variable{ "Existing execution job ID, zero when idle", Role::Identifier }]] std::uint64_t owner{};
    };
    struct Axes
    {
        [[= Object{ .description = "First rotary axis" }]] Axis<0> axis1;
        [[= Object{ .description = "Second rotary axis" }]] Axis<1> axis2;
        [[= Object{ .description = "Linear axis" }]] Axis<2> axis3;
    };
}
