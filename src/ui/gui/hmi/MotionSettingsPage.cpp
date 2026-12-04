#include "View.hpp"

namespace ui::gui::hmi
{
    void View::motionConfigurationPage()
    {
        namespace bounds = layout::motion_settings;
        auto& form{ *m_model.motion };
        const auto& active{ form.active };
        constexpr std::array tabs{ "Referencing", "Return to neutral", "Jog & feed" };
        for (unsigned i{}; i < tabs.size(); ++i) {
            control(MotionReferencing + i,
                    tabs[i],
                    bounds::TABS[i],
                    active.available,
                    i == std::to_underlying(form.tab));
        }
        card(0, layout::shell::TABBED_BODY);
        if (!active.available) {
            label("Commissioned profile required", bounds::HELP, true);
            label(active.status[0] ? active.status.data() : "Waiting for the controller profile.",
                  bounds::JOINTS[0].x,
                  bounds::JOINTS[0].y,
                  bounds::HELP.width,
                  bounds::HELP.height,
                  false,
                  touchgfx::LEFT,
                  Typography::Caption,
                  theme::AMBER);
        }
        else if (form.tab == MotionTab::Jog) {
            field(0, form.label(0), bounds::FEED);
            for (unsigned i{}; i < form.draft.rotary_steps_deg.size(); ++i) {
                const auto rotary{ i + 1 };
                const auto linear{ rotary + static_cast<unsigned>(form.draft.rotary_steps_deg.size()) };
                field(rotary, form.label(rotary), bounds::ROTARY[i]);
                field(linear, form.label(linear), bounds::LINEAR[i]);
            }
        }
        else {
            const bool referencing{ form.tab == MotionTab::Referencing };
            label(referencing ? "Motor-shaft speeds for switch approach and re-latch"
                              : "Joint speeds after all axes have referenced",
                  bounds::HELP,
                  true);
            constexpr std::array joints{ "Shoulder", "Elbow", "Z" };
            for (unsigned i{}; i < joints.size(); ++i) {
                if (referencing) {
                    control(MotionShoulder + i, joints[i], bounds::JOINTS[i], true, i == form.joint);
                }
                field(i, form.label(i), referencing ? bounds::FIELDS[i] : bounds::JOINTS[i]);
            }
        }
        motionConfigurationActions();
    }

    void View::motionConfigurationActions()
    {
        namespace bounds = layout::motion_settings;
        const auto& form{ *m_model.motion };
        const auto& active{ form.active };
        control(MotionBack, "Back to robot", bounds::BACK);
        if (active.available) {
            const char* status{ active.status.data() };
            if (form.operation) {
                status = "Saving settings…";
            }
            else if (form.error[0]) {
                status = form.error.data();
            }
            else if (form.dirty()) {
                status = "Unsaved changes";
            }
            label(status,
                  bounds::STATUS,
                  false,
                  touchgfx::LEFT,
                  Typography::Caption,
                  form.error[0] ? theme::AMBER : theme::MUTED);
            control(MotionDiscard, "Discard", bounds::DISCARD, form.dirty() && !form.operation);
            control(MotionSave, "Save settings", bounds::SAVE, form.dirty() && !form.operation);
        }
    }
}
