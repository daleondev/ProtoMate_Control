#pragma once

#include "Text.hpp"
#include <array>
#include <cstdint>

namespace ui::gui::hmi
{
    // Touchscreen values are expressed in the units printed beside the controls.
    struct ReferenceValues
    {
        double seek_rpm{}, latch_rpm{}, timeout_s{};
        bool operator==(const ReferenceValues&) const = default;
    };

    inline constexpr std::array DEFAULT_STEPS{ .1, 1., 10. };

    struct MotionValues
    {
        std::array<ReferenceValues, 3> reference{};
        std::array<double, 3> return_speed{}; // shoulder/elbow in °/s, Z in mm/s
        double feed_mm_s{};
        std::array<double, 3> rotary_steps_deg{ DEFAULT_STEPS }, linear_steps_mm{ DEFAULT_STEPS };
        bool operator==(const MotionValues&) const = default;
    };

    struct MotionSettings
    {
        MotionValues values{};
        std::uint64_t revision{}, hardware{};
        std::array<unsigned, 3> joint_for_motor{ 0, 1, 2 };
        Text<text_capacity::LABEL> profile{};
        Text<text_capacity::DETAIL> status{};
        std::array<double, 3> max_seek_rpm{}, max_return_speed{};
        double max_feed_mm_s{}, max_rotary_step_deg{}, max_linear_step_mm{};
        bool available{};
    };

    enum class MotionTab : std::uint8_t
    {
        Referencing,
        Return,
        Jog
    };

    struct MotionForm
    {
        MotionSettings active{};
        MotionValues original{}, draft{};
        std::uint64_t draft_revision{}, operation{};
        MotionTab tab{};
        unsigned joint{};
        Text<text_capacity::DETAIL> error{};
        bool hasField(unsigned index) const
        {
            const auto count{ tab == MotionTab::Jog
                                ? 1 + draft.rotary_steps_deg.size() + draft.linear_steps_mm.size()
                                : draft.reference.size() };
            return index < count;
        }
        bool dirty() const { return draft != original; }
        void reset()
        {
            draft = original = active.values;
            draft_revision = active.revision;
            error.fill(0);
        }
        double& value(unsigned field);
        const char* label(unsigned field) const;
    };
}
