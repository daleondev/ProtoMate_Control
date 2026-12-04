#include "Text.hpp"
#include "View.hpp"
#include "ui/gui/frontend/Theme.hpp"
#include <algorithm>
#include <array>
namespace ui::gui::hmi
{
    namespace
    {
        constexpr unsigned STATUS_TEXT_BYTES{ 80 };
        constexpr unsigned LINEAR_AXIS{ 2 };
        bool usable(const Snapshot& state) { return state.connected && state.fresh && !state.failed; }
        struct MotionStatus
        {
            const char* text;
            std::uint32_t color;
        };
        MotionStatus readiness(const Snapshot& state)
        {
            if (!usable(state)) {
                return { .text = "Unavailable", .color = state.failed ? theme::RED : theme::AMBER };
            }
            if (std::ranges::any_of(state.axes, &services::Axis::fault)) {
                return { .text = "Driver fault", .color = theme::RED };
            }
            if (!state.configured) {
                return { .text = "Unconfigured", .color = theme::AMBER };
            }
            if (!state.initialized) {
                return { .text = "Uninitialized", .color = theme::AMBER };
            }
            if (!state.enabled) {
                return { .text = "Disabled", .color = theme::MUTED };
            }
            if (state.family || std::ranges::any_of(state.axes, &services::Axis::owner)) {
                return { .text = "Busy", .color = theme::ACCENT };
            }
            return state.pose_valid ? MotionStatus{ .text = "Ready", .color = theme::GREEN }
                                    : MotionStatus{ .text = "Unreferenced", .color = theme::AMBER };
        }
        struct LifecycleAction
        {
            Action id{};
            const char* caption{};
        };
        LifecycleAction lifecycle_action(const Snapshot& state)
        {
            if (!state.initialized) {
                return { .id = Initialize, .caption = "Initialize" };
            }
            if (!state.enabled) {
                return { .id = Enable, .caption = "Enable motors" };
            }
            return { .id = Reference, .caption = "Reference robot" };
        }
        const char* pose_issue(const Snapshot& state)
        {
            if (state.failed) {
                return "IO fault";
            }
            if (!state.connected) {
                return "IO disconnected";
            }
            if (!state.fresh) {
                return "telemetry stale";
            }
            if (!state.configured) {
                return "calibration required";
            }
            if (!state.pose_valid) {
                return "reference required";
            }
            return state.feedback_valid ? "" : "feedback invalid";
        }
    }
    void View::homePage()
    {
        const auto& s{ m_model.state };
        card(0, layout::home::STATUS_CARD);
        const auto status{ readiness(s) };
        label("Motion status",
              layout::home::LABEL_SYSTEM_STATUS,
              false,
              touchgfx::LEFT,
              Typography::Small,
              theme::MUTED);
        lamp(layout::home::STATUS_LAMP, status.color);
        label(
          status.text, layout::home::LABEL_CONDITION, true, touchgfx::LEFT, Typography::Body, status.color);
        homeAxes();
        homeTCP();
        homeActions();
        homeProvenance();
    }
    void View::homeAxes()
    {
        const auto& s{ m_model.state };
        label("Joint feedback",
              layout::home::LABEL_AXES_JOINTS,
              false,
              touchgfx::LEFT,
              Typography::Small,
              theme::MUTED);
        Text<STATUS_TEXT_BYTES> text{};
        for (unsigned i{ 0 }; i < s.axes.size(); ++i) {
            const auto& axis{ s.axes[i] };
            const bool valid{ usable(s) && s.configured && axis.referenced && axis.valid };
            button(Axis1 + i, "", layout::home::AXIS_ROWS[i]);
            format(text, "Axis {}", i + 1);
            label(text.data(), layout::home::AXIS_NAMES[i]);
            auto color{ theme::MUTED };
            if (usable(s)) {
                color = valid ? theme::GREEN : theme::AMBER;
            }
            lamp(layout::home::AXIS_LAMPS[i], color);
            if (valid) {
                format(text, "{:.1f} {}", axis.feedback, i == LINEAR_AXIS ? "mm" : "°");
            }
            else {
                format(text, "--");
            }
            label(text.data(),
                  layout::home::AXIS_VALUES[i],
                  false,
                  touchgfx::RIGHT,
                  Typography::Caption,
                  valid ? theme::TEXT : theme::MUTED);
        }
    }
    void View::homeTCP()
    {
        const auto& s{ m_model.state };
        label("Estimated TCP",
              layout::home::LABEL_ESTIMATED_TCP,
              false,
              touchgfx::LEFT,
              Typography::Small,
              theme::MUTED);
        const bool valid{ usable(s) && s.cartesian_feedback_valid };
        constexpr std::array coordinates{ "X", "Y", "Z" };
        Text<STATUS_TEXT_BYTES> text{};
        for (unsigned i{ 0 }; i < coordinates.size(); ++i) {
            label(coordinates[i], layout::home::TCP_NAMES[i], false, touchgfx::LEFT, Typography::Small);
            if (valid) {
                format(text, "{:.1f} mm", s.feedback_tcp[i]);
            }
            else {
                format(text, "--");
            }
            label(text.data(),
                  layout::home::TCP_VALUES[i],
                  false,
                  touchgfx::RIGHT,
                  Typography::Small,
                  valid ? theme::TEXT : theme::MUTED);
        }
    }
    void View::homeActions()
    {
        const auto& s{ m_model.state };
        const auto action{ lifecycle_action(s) };
        control(action.id,
                action.caption,
                layout::home::CONTROL_ACTION,
                usable(s) && (action.id != Reference || s.robot_configured),
                true);
        if (s.enabled) {
            control(Disable, "Disable motors", layout::home::CONTROL_DISABLE, usable(s));
        }
        control(ResetView, "Reset view", layout::home::CONTROL_RESET_VIEW);
    }
    void View::homeProvenance()
    {
        const auto& s{ m_model.state };
        const auto* issue{ pose_issue(s) };
        const char* source{ "Encoder + INDEX estimates" };
        if (*issue) {
            source = m_livePose ? "Frozen pose · " : "Nominal CAD · ";
        }
        const auto now{ std::chrono::steady_clock::now().time_since_epoch() };
        Text<STATUS_TEXT_BYTES> text{};
        if (m_livePose && m_viewport.sourceTimeUs() && (*issue || m_viewport.posePending())) {
            const auto age{ now - std::chrono::microseconds{ m_viewport.sourceTimeUs() } };
            format(
              text, "{}{} · image {:.1f} s", source, issue, std::chrono::duration<double>{ age }.count());
        }
        else {
            format(text, "{}{}", source, issue);
        }
        label(text.data(),
              layout::home::SCENE_PROVENANCE,
              false,
              touchgfx::LEFT,
              Typography::Small,
              theme::MUTED);
    }
}
