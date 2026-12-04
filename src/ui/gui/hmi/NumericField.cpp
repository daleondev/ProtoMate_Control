#include "NumericField.hpp"
#include "Text.hpp"
#include <cmath>
#include <cstdlib>
namespace ui::gui::hmi
{
    namespace
    {
        constexpr double RAW_TIMEOUT_MAX{ 1e8 }, PROGRAM_TIMEOUT_MAX{ 90 }, JOG_DURATION_MAX{ 1e6 };
        constexpr double BRIGHTNESS_MAX{ 100 };
        const char* position_name(bool motor, bool rotary)
        {
            if (motor) {
                return "Shaft position / distance [degrees]";
            }
            return rotary ? "Axis position / distance [degrees]" : "Position / distance [mm]";
        }
        NumericField tuning_rules(const Model& m)
        {
            const auto& form{ *m.motion };
            NumericField rule{ .name = form.label(m.field), .minimum = 0, .minimum_exclusive = true };
            if (form.tab == MotionTab::Referencing) {
                const auto& reference{ form.draft.reference.at(form.joint) };
                if (m.field == 0) {
                    rule.minimum = reference.latch_rpm;
                    rule.maximum = form.active.max_seek_rpm.at(form.joint);
                }
                else if (m.field == 1) {
                    rule.maximum = reference.seek_rpm;
                    rule.maximum_exclusive = true;
                }
                else {
                    rule.maximum = PROGRAM_TIMEOUT_MAX;
                }
            }
            else if (form.tab == MotionTab::Return) {
                rule.maximum = form.active.max_return_speed.at(m.field);
            }
            else if (m.field == 0) {
                rule.maximum = form.active.max_feed_mm_s;
            }
            else {
                const auto count{ form.draft.rotary_steps_deg.size() };
                const auto index{ (m.field - 1) % count };
                const bool rotary{ m.field <= count };
                const auto& steps{ rotary ? form.draft.rotary_steps_deg : form.draft.linear_steps_mm };
                rule.minimum = index ? steps[index - 1] : 0.;
                rule.maximum_exclusive = index + 1 < count;
                const double travel{ rotary ? form.active.max_rotary_step_deg
                                            : form.active.max_linear_step_mm };
                rule.maximum = rule.maximum_exclusive ? steps[index + 1] : travel;
            }
            return rule;
        }
        NumericField position_rules(const Model& m)
        {
            NumericField r{};
            const bool axis{ m.page == Page::Axes };
            const bool joints{ (m.page == Page::Robot || m.page == Page::Preview) && m.coordinates == 0 };
            const auto index{ axis ? m.axis : m.field };
            r.name = position_name(m.page == Page::Motors, (axis || joints) && index < fields::POSITION_3);
            const bool absolute{ m.absolute || m.page == Page::Preview };
            if ((axis || joints) && m.state.configured) {
                const auto& a{ m.state.axes[index] };
                if (!absolute && (!m.state.connected || !m.state.fresh || m.state.failed || !a.referenced)) {
                    return r;
                }
                const auto origin{ absolute ? 0. : a.commanded };
                r.minimum = a.minimum - origin;
                r.maximum = a.maximum - origin;
            }
            return r;
        }
        NumericField speed_rules(const Model& m)
        {
            NumericField r{ .minimum = 0 };
            if (m.page == Page::Motors) {
                r.name = "Speed [rpm]";
                r.minimum_exclusive = true;
                if (m.motor_tab == 1) {
                    r.minimum = m.values[fields::LATCH_SPEED];
                }
            }
            else {
                r.name = m.axis == fields::POSITION_3 ? "Speed [mm/s]" : "Speed [degrees/s]";
                if (m.state.configured && m.state.axes[m.axis].max_speed > 0) {
                    r.maximum = m.state.axes[m.axis].max_speed;
                }
            }
            return r;
        }
        NumericField dynamics_rules(const Model& m)
        {
            const bool factors{ m.page == Page::Robot || m.page == Page::Cartesian ||
                                m.page == Page::Preview };
            NumericField r{ .name = NumericField::dynamicsName(m, m.field), .minimum = 0 };
            if (factors) {
                r.maximum = 1;
            }
            // Saving defaults cannot itself select a default acceleration.
            r.minimum_exclusive = m.page == Page::Motors && m.motor_tab == 2 && m.field != fields::JERK;
            return r;
        }
    }
    const char* NumericField::dynamicsName(const Model& model, unsigned field)
    {
        constexpr std::array rotary{ "Acceleration °/s²", "Deceleration °/s²", "Jerk °/s³" };
        constexpr std::array linear{ "Acceleration mm/s²", "Deceleration mm/s²", "Jerk mm/s³" };
        constexpr std::array factors{ "Acceleration factor", "Deceleration factor", "Jerk factor" };
        const auto i{ field - fields::ACCELERATION };
        if (model.page == Page::Motors || model.page == Page::Axes) {
            return model.page == Page::Axes && model.axis == 2 ? linear.at(i) : rotary.at(i);
        }
        return factors.at(i);
    }
    NumericField NumericField::forModel(const Model& m)
    {
        if (m.page == Page::MotionConfiguration) {
            return tuning_rules(m);
        }
        if (m.field < fields::SPEED) {
            return position_rules(m);
        }
        const bool motor{ m.page == Page::Motors };
        switch (m.field) {
            case fields::SPEED:
                return speed_rules(m);
            case fields::ACCELERATION:
            case fields::DECELERATION:
            case fields::JERK:
                return dynamics_rules(m);
            case fields::TIMEOUT:
                return { .name = "Timeout [seconds]",
                         .minimum = 0,
                         .maximum = motor ? RAW_TIMEOUT_MAX : PROGRAM_TIMEOUT_MAX,
                         .minimum_exclusive = motor && m.motor_tab == 1 };
            case fields::DURATION:
                return { .name = "Jog duration [seconds]",
                         .minimum = 0,
                         .maximum = JOG_DURATION_MAX,
                         .minimum_exclusive = true };
            case fields::LATCH_SPEED:
                return { .name = "Latch speed [rpm]",
                         .minimum = 0,
                         .maximum = m.values[fields::SPEED],
                         .minimum_exclusive = true,
                         .maximum_exclusive = true };
            case fields::SPEED_FACTOR:
                return { .name = "Speed factor", .minimum = 0, .maximum = 1, .minimum_exclusive = true };
            case fields::BRIGHTNESS:
                return { .name = "Brightness [%]", .minimum = 0, .maximum = BRIGHTNESS_MAX };
            default:
                return { .minimum = 0 };
        }
    }
    std::optional<double> NumericField::parse(const char* text) const
    {
        // Decimal notation only: no whitespace, exponents, NaN or infinity.
        const char* p{ text };
        if (*p == '-' && signedValue()) {
            ++p;
        }
        bool digit{};
        bool dot{};
        for (; *p; ++p) {
            if (*p >= '0' && *p <= '9') {
                digit = true;
            }
            else if (*p == '.' && !dot) {
                dot = true;
            }
            else {
                return {};
            }
        }
        if (!digit) {
            return {};
        }
        char* end{};
        const auto value{ std::strtod(text, &end) };
        if (*end || !std::isfinite(value) || value < minimum || value > maximum ||
            (minimum_exclusive && value == minimum) || (maximum_exclusive && value == maximum)) {
            return {};
        }
        return value;
    }
    void NumericField::describe(std::span<char> text) const
    {
        const auto unbounded{ std::numeric_limits<double>::max() };
        if (minimum == -unbounded && maximum == unbounded) {
            format(text, "Signed decimal. Apply changes the form only.");
        }
        else if (maximum == unbounded) {
            format(
              text, "Value {} {:.6g}. Apply changes the form only.", minimum_exclusive ? ">" : ">=", minimum);
        }
        else {
            format(text,
                   "{:.6g} {} value {} {:.6g}. Apply changes the form only.",
                   minimum,
                   minimum_exclusive ? "<" : "<=",
                   maximum_exclusive ? "<" : "<=",
                   maximum);
        }
    }
}
