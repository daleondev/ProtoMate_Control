#include "Model.hpp"
#include "Quantity.hpp"

namespace ui::opcua::catalog
{
    namespace
    {
        template<AxisKind Kind, unsigned Joint>
        void axis(Axis<Kind, Joint>& out, const services::Snapshot& state)
        {
            const auto& in{ state.axes[Joint] };
            constexpr auto position_unit{ Kind == AxisKind::Rotary ? Units::deg : Units::mm };
            constexpr auto velocity_unit{ Kind == AxisKind::Rotary ? Units::deg_s : Units::mm_s };
            out.commanded = from_wire<position_unit>(in.commanded);
            out.feedback = from_wire<position_unit>(in.feedback);
            if (state.configured && in.velocity_valid) {
                out.velocity = from_wire<velocity_unit>(in.velocity);
            }
            out.minimum = from_wire<position_unit>(in.minimum);
            out.maximum = from_wire<position_unit>(in.maximum);
            out.max_speed = from_wire<velocity_unit>(in.max_speed);
            out.referenced = in.referenced;
            out.feedback_valid = in.valid;
            out.encoder = in.encoder;
            out.owner = in.owner;
        }
        template<unsigned I>
        void motor(Motor<I>& out, const services::Axis& in)
        {
            out.commanded = from_wire<Units::deg>(in.shaft);
            out.feedback = from_wire<Units::deg>(in.shaft_feedback);
            if (in.velocity_valid) {
                out.velocity = from_wire<Units::rpm>(in.rpm);
            }
            out.driver = in.driver;
            out.ready = in.ready;
            out.fault = in.fault;
            out.fault_code = in.fault_code;
            out.warning = in.warning;
            out.reference = in.reference;
            out.valid = in.valid;
            out.encoder = in.encoder;
            out.owner = in.owner;
        }
    }
    void Model::update(const services::Snapshot& state)
    {
        system.active_motion_family = static_cast<::motion::Family>(state.family);
        system.telemetry_fresh = state.fresh;
        system.telemetry_failed = state.failed;
        system.mechanics_configured = state.configured;
        system.simulation = state.simulation;
        system.ui_state = static_cast<app::State>(state.ui_state);
        system.io_state = static_cast<app::State>(state.io_state);
        system.combined_state = static_cast<app::State>(state.combined_state);
        system.connected = state.connected;
        system.initialized = state.initialized;
        system.enabled = state.enabled;
        system.readiness = state.condition;
        system.boot = state.boot;
        system.configuration = state.configuration;
        system.revision = state.sequence;
        system.age = state.age_ms;
        axis(axes.axis1, state);
        axis(axes.axis2, state);
        axis(axes.axis3, state);
        motor(motors.m1, state.motor(0));
        motor(motors.m2, state.motor(1));
        motor(motors.m3, state.motor(2));
        for (unsigned i{}; i < 3; ++i) {
            io.reference[i] = state.motor(i).reference;
            io.faults[i] = state.motor(i).fault;
            io.warnings[i] = state.motor(i).warning;
            io.ready[i] = state.motor(i).ready;
        }
        io.enabled = state.enabled;
        robot.updatePose(state);
    }
}
