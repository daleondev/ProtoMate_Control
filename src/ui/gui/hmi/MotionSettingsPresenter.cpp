#include "Presenter.hpp"

namespace ui::gui::hmi
{
    void Presenter::refreshMotionSettings()
    {
        auto& form{ *m_model.motion };
        const auto previous{ form.active.revision };
        m_model.backend->readMotionSettings(form.active);
        if (form.draft_revision != form.active.revision && !form.dirty() && !form.operation) {
            form.reset();
        }
        if (previous != form.active.revision && m_model.page == Page::Motors && m_model.motor_tab == 1 &&
            !m_model.raw_home_edited && !m_model.keypad) {
            seedMotorReference();
        }
        if (!form.operation) {
            return;
        }
        const auto outcome{ m_model.backend->motionSaveOutcome(form.operation) };
        if (outcome && outcome->phase == Outcome::Phase::Submitted) {
            return;
        }
        form.operation = 0;
        if (outcome && outcome->phase == Outcome::Phase::Completed && outcome->accepted) {
            m_model.backend->readMotionSettings(form.active);
            form.reset();
        }
        else {
            format(form.error,
                   "{}",
                   outcome && outcome->message[0] ? outcome->message.data()
                                                  : "Save result unavailable. Review settings.");
        }
        m_pending.changed = true;
    }

    bool Presenter::motionSettingsActions(Action action)
    {
        auto& form{ *m_model.motion };
        if (m_model.discard_destination && (action == Confirm || action == Reject)) {
            const auto destination{ *m_model.discard_destination };
            m_model.discard_destination.reset();
            if (action == Confirm) {
                form.reset();
                navigate(destination);
            }
            m_pending.changed = true;
            return true;
        }
        if (action == OpenMotionConfiguration) {
            if (m_model.backend) {
                refreshMotionSettings();
            }
            navigate(Page::MotionConfiguration);
            return true;
        }
        if (m_model.page != Page::MotionConfiguration) {
            return false;
        }
        switch (action) {
            case MotionReferencing:
            case MotionReturn:
            case MotionJog:
                form.tab = static_cast<MotionTab>(action - MotionReferencing);
                break;
            case MotionShoulder:
            case MotionElbow:
            case MotionZ:
                form.joint = action - MotionShoulder;
                break;
            case MotionBack:
                m_model.settings_tab = 1;
                navigate(Page::Settings);
                break;
            case MotionDiscard:
                if (!form.operation) {
                    form.reset();
                }
                break;
            case MotionSave:
                if (form.active.available && form.dirty() && !form.operation && m_model.backend) {
                    const auto outcome{ m_model.backend->saveMotionSettings(form.draft_revision,
                                                                            form.draft) };
                    if (outcome.accepted && outcome.operation) {
                        form.operation = outcome.operation;
                        form.error.fill(0);
                    }
                    else {
                        format(
                          form.error, "{}", outcome.message[0] ? outcome.message.data() : "Save unavailable");
                    }
                }
                break;
            default:
                return false;
        }
        m_pending.changed = true;
        return true;
    }

    void Presenter::seedMotorReference()
    {
        constexpr ReferenceValues raw_defaults{ .seek_rpm = 5, .latch_rpm = .5, .timeout_s = 30 };
        const auto& active{ m_model.motion->active };
        const auto joint{ active.joint_for_motor.at(m_model.axis) };
        const auto& reference{ active.available ? active.values.reference.at(joint) : raw_defaults };
        m_model.values[fields::SPEED] = reference.seek_rpm;
        m_model.values[fields::LATCH_SPEED] = reference.latch_rpm;
        m_model.values[fields::TIMEOUT] = reference.timeout_s;
        m_model.raw_home_edited = false;
    }
}
