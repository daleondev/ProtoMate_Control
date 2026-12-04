#include "MotionForm.hpp"

namespace ui::gui::hmi
{
    double& MotionForm::value(unsigned field)
    {
        if (tab == MotionTab::Referencing) {
            auto& current{ draft.reference.at(joint) };
            const std::array fields{ &current.seek_rpm, &current.latch_rpm, &current.timeout_s };
            return *fields.at(field);
        }
        if (tab == MotionTab::Return) {
            return draft.return_speed.at(field);
        }
        if (field == 0) {
            return draft.feed_mm_s;
        }
        const auto count{ draft.rotary_steps_deg.size() };
        return field <= count ? draft.rotary_steps_deg.at(field - 1)
                              : draft.linear_steps_mm.at(field - count - 1);
    }
    const char* MotionForm::label(unsigned field) const
    {
        constexpr std::array reference{ "Seek speed [rpm]", "Latch speed [rpm]", "Timeout [s]" };
        constexpr std::array speeds{ "Shoulder [°/s]", "Elbow [°/s]", "Z [mm/s]" };
        constexpr std::array jog{ "Cartesian feed [mm/s]", "Rotary small [°]",  "Rotary medium [°]",
                                  "Rotary large [°]",      "Linear small [mm]", "Linear medium [mm]",
                                  "Linear large [mm]" };
        if (tab == MotionTab::Referencing) {
            return reference.at(field);
        }
        return tab == MotionTab::Return ? speeds.at(field) : jog.at(field);
    }
}
