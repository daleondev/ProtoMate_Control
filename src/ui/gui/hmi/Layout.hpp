#pragma once
#include <cstdint>

namespace ui::gui::hmi::layout
{
    // Logical pixels at the fixed 1024 x 600 canvas. Keep presentation geometry
    // separate from command/readiness logic; these constants allocate no widgets.
    struct Bounds
    {
        int x{}, y{}, width{}, height{};
    };
    struct RepeatedBounds
    {
        Bounds first{};
        int dx{}, dy{};
        constexpr Bounds operator[](unsigned index) const
        {
            auto result{ first };
            result.x += static_cast<int>(index) * dx;
            result.y += static_cast<int>(index) * dy;
            return result;
        }
    };
    struct GridBounds
    {
        Bounds first{};
        unsigned columns{ 1 };
        int dx{}, dy{};
        constexpr Bounds operator[](unsigned index) const
        {
            auto result{ first };
            result.x += static_cast<int>(index % columns) * dx;
            result.y += static_cast<int>(index / columns) * dy;
            return result;
        }
    };
    namespace shell
    {
        inline constexpr Bounds CANVAS{ .width = 1024, .height = 600 };
        inline constexpr Bounds NAVIGATION{ .x = 8, .y = 8, .width = 88, .height = 584 };
        inline constexpr Bounds HEADER{ .x = 104, .y = 8, .width = 912, .height = 64 };
        inline constexpr Bounds CONTENT{ .x = 104, .y = 80, .width = 912, .height = 444 };
        inline constexpr int PAGE_INSET{ 8 }, TAB_HEIGHT{ 56 };
        inline constexpr Bounds PAGE_INNER{ .x = CONTENT.x + PAGE_INSET,
                                            .y = CONTENT.y + PAGE_INSET,
                                            .width = CONTENT.width - (2 * PAGE_INSET),
                                            .height = CONTENT.height - (2 * PAGE_INSET) };
        inline constexpr Bounds TABBED_BODY{ .x = PAGE_INNER.x,
                                             .y = PAGE_INNER.y + TAB_HEIGHT + PAGE_INSET,
                                             .width = PAGE_INNER.width,
                                             .height = PAGE_INNER.height - TAB_HEIGHT - PAGE_INSET };
        inline constexpr Bounds FOOTER{ .x = 104, .y = 532, .width = 912, .height = 60 };
        inline constexpr RepeatedBounds NAV_BUTTONS{ .first = { .x = 12, .y = 12, .width = 80, .height = 92 },
                                                     .dy = 96 };
        inline constexpr Bounds JOBS{ .x = 112, .y = 534, .width = 104, .height = 56 };
        inline constexpr Bounds STOP{ .x = 880, .y = 534, .width = 128, .height = 56 };
        inline constexpr Bounds TITLE{ .x = 124, .y = 25, .width = 490, .height = 40 };
        inline constexpr Bounds HEALTH{ .x = 622, .y = 28, .width = 374, .height = 28 };
        inline constexpr Bounds NOTICE{ .x = 232, .y = JOBS.y, .width = 632, .height = JOBS.height };
        // The 56-pixel footer hit areas extend above and below their inset faces.
        inline constexpr int FOOTER_FACE_INSET{ (JOBS.x - FOOTER.x) - (JOBS.y - FOOTER.y) };
        inline constexpr RepeatedBounds COLOR_BARS{ .first = { .width = 128, .height = 528 }, .dx = 128 };
        inline constexpr unsigned NAV_COUNT{ 6 }, JOBS_INDEX{ 6 }, STOP_INDEX{ 7 }, PANEL_COUNT{ 4 };
        inline constexpr int CONTROL_HEIGHT{ 56 }, VALUE_HEIGHT{ 28 }, LARGE_VALUE_HEIGHT{ 44 },
          LAMP_SIZE{ 12 };
        inline constexpr int FIELD_CAPTION_HEIGHT{ 21 };
        inline constexpr unsigned LAMP_RADIUS{ 6 };
    }
    namespace dialog
    {
        inline constexpr Bounds CONFIRM_PANEL{ .x = 128, .y = 120, .width = 864, .height = 352 };
        inline constexpr Bounds KEYPAD_PANEL{ .x = 128, .y = 88, .width = 864, .height = 428 };
        inline constexpr Bounds CONFIRM_TITLE{ .x = 160, .y = 160, .width = 800, .height = 44 };
        inline constexpr Bounds CONFIRM_HELP{ .x = 160, .y = 232, .width = 800, .height = 32 };
        inline constexpr Bounds REJECT{ .x = 288, .y = 352, .width = 280, .height = 56 };
        inline constexpr Bounds CONFIRM{ .x = 592, .y = 352, .width = 240, .height = 56 };
        inline constexpr Bounds FIELD_NAME{ .x = 160, .y = 98, .width = 800, .height = 32 };
        inline constexpr Bounds ENTRY{ .x = 230, .y = 140, .width = 660, .height = 60 };
        inline constexpr Bounds PLACEHOLDER{ .x = 238, .y = 157, .width = 644, .height = 32 };
        inline constexpr Bounds VALUE{ .x = 238, .y = 144, .width = 644, .height = 52 };
        inline constexpr GridBounds DIGITS{ .first = { .x = 230, .y = 210, .width = 120, .height = 56 },
                                            .columns = 3,
                                            .dx = 136,
                                            .dy = 64 };
        inline constexpr Bounds SIGN{ .x = 230, .y = 402, .width = 120, .height = 56 };
        inline constexpr Bounds ZERO{ .x = 366, .y = 402, .width = 120, .height = 56 };
        inline constexpr Bounds DOT{ .x = 502, .y = 402, .width = 120, .height = 56 };
        inline constexpr Bounds DELETE{ .x = 690, .y = 210, .width = 200, .height = 56 };
        inline constexpr Bounds CANCEL{ .x = 690, .y = 338, .width = 200, .height = 56 };
        inline constexpr Bounds APPLY{ .x = 690, .y = 402, .width = 200, .height = 56 };
        inline constexpr Bounds HELP{ .x = 160, .y = 480, .width = 820, .height = 32 };
    }
    template<class Widget>
    void position(Widget& widget, Bounds bounds)
    {
        widget.setPosition(static_cast<std::int16_t>(bounds.x),
                           static_cast<std::int16_t>(bounds.y),
                           static_cast<std::int16_t>(bounds.width),
                           static_cast<std::int16_t>(bounds.height));
    }
    namespace home
    {
        inline constexpr Bounds STATUS_LAMP{ .x = 776, .y = 100 };
        inline constexpr RepeatedBounds AXIS_ROWS{
            .first = { .x = 768, .y = 180, .width = 232, .height = 56 },
            .dy = 59
        };
        inline constexpr RepeatedBounds AXIS_NAMES{
            .first = { .x = 800, .y = 194, .width = 74, .height = 28 },
            .dy = 59
        };
        inline constexpr RepeatedBounds AXIS_LAMPS{ .first = { .x = 780, .y = 202 }, .dy = 59 };
        inline constexpr RepeatedBounds AXIS_VALUES{
            .first = { .x = 876, .y = 194, .width = 112, .height = 28 },
            .dy = 59
        };
        inline constexpr RepeatedBounds TCP_NAMES{ .first = { .x = 776, .y = 383, .width = 32, .height = 22 },
                                                   .dy = 20 };
        inline constexpr RepeatedBounds TCP_VALUES{
            .first = { .x = 820, .y = 383, .width = 168, .height = 22 },
            .dy = 20
        };
        inline constexpr Bounds STATUS_CARD{ .x = 760, .y = 88, .width = 248, .height = 428 };
        inline constexpr Bounds LABEL_SYSTEM_STATUS{ .x = 798, .y = 93, .width = 196, .height = 26 };
        inline constexpr Bounds LABEL_CONDITION{ .x = 776, .y = 120, .width = 216, .height = 32 };
        inline constexpr Bounds LABEL_AXES_JOINTS{ .x = 776, .y = 152, .width = 216, .height = 28 };
        inline constexpr Bounds LABEL_ESTIMATED_TCP{ .x = 776, .y = 356, .width = 216, .height = 26 };
        inline constexpr Bounds CONTROL_ACTION{ .x = 768, .y = 452, .width = 232, .height = 56 };
        inline constexpr Bounds CONTROL_DISABLE{ .x = 576, .y = 88, .width = 168, .height = 56 };
        inline constexpr Bounds CONTROL_RESET_VIEW{ .x = 576, .y = 460, .width = 168, .height = 56 };
        inline constexpr Bounds SCENE_PROVENANCE{ .x = 128, .y = 494, .width = 440, .height = 22 };
    }
    namespace move
    {
        inline constexpr Bounds CONTROL_AXES{ .x = 112,
                                              .y = shell::PAGE_INNER.y,
                                              .width = 328,
                                              .height = shell::TAB_HEIGHT };
        inline constexpr Bounds CONTROL_CARTESIAN{ .x = 448,
                                                   .y = shell::PAGE_INNER.y,
                                                   .width = 328,
                                                   .height = shell::TAB_HEIGHT };
        inline constexpr Bounds CONTROL_MORE{ .x = 784,
                                              .y = shell::PAGE_INNER.y,
                                              .width = 224,
                                              .height = shell::TAB_HEIGHT };
        inline constexpr RepeatedBounds ADVANCED_ACTIONS{
            .first = { .x = 202, .y = 242, .width = 716, .height = 56 },
            .dy = 64
        };
        inline constexpr Bounds POSITION_CARD{ .x = shell::TABBED_BODY.x,
                                               .y = shell::TABBED_BODY.y,
                                               .width = 328,
                                               .height = shell::TABBED_BODY.height };
        inline constexpr Bounds CONTROLS_CARD{ .x = 448,
                                               .y = shell::TABBED_BODY.y,
                                               .width = 560,
                                               .height = shell::TABBED_BODY.height };
    }
    namespace axis
    {
        inline constexpr RepeatedBounds SELECTORS{ .first = { .x = 120, .y = 160, .width = 98, .height = 56 },
                                                   .dx = 107 };
        inline constexpr std::int16_t ILLUSTRATION_X{ 124 }, ILLUSTRATION_Y{ 262 };
        inline constexpr Bounds TIMED_SPEED{ .x = 456, .y = 388, .width = 268, .height = 56 };
        inline constexpr Bounds HOLD_SPEED{ .x = 456, .y = 388, .width = 544, .height = 56 };
        inline constexpr Bounds CURRENT_POSITION{ .x = 132, .y = 218, .width = 288, .height = 44 };
        inline constexpr Bounds SOFT_LIMITS{ .x = 128, .y = 454, .width = 292, .height = 26 };
        inline constexpr Bounds REFERENCE_STATUS{ .x = 128, .y = 482, .width = 292, .height = 26 };
        inline constexpr Bounds CONTROL_AXIS_JOG_PAGE{ .x = 456, .y = 160, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_AXIS_POSITION{ .x = 640, .y = 160, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_AXIS_DYNAMICS{ .x = 824, .y = 160, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_STEP_MODE{ .x = 456, .y = 224, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_TIMED{ .x = 640, .y = 224, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_CONTINUOUS{ .x = 824, .y = 224, .width = 176, .height = 56 };
        inline constexpr Bounds BUTTON_MINUS{ .x = 544, .y = 288, .width = 92, .height = 92 };
        inline constexpr Bounds BUTTON_PLUS{ .x = 820, .y = 288, .width = 92, .height = 92 };
        inline constexpr Bounds CONTROL_STEP_SMALL{ .x = 456, .y = 388, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_STEP_MEDIUM{ .x = 640, .y = 388, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_STEP_LARGE{ .x = 824, .y = 388, .width = 176, .height = 56 };
        inline constexpr Bounds FIELD_DURATION_S{ .x = 732, .y = 388, .width = 268, .height = 56 };
        inline constexpr Bounds CONTROL_REFERENCE{ .x = 456, .y = 452, .width = 268, .height = 56 };
        inline constexpr Bounds CONTROL_AXIS_STOP{ .x = 732, .y = 452, .width = 268, .height = 56 };
        inline constexpr Bounds CONTROL_RELATIVE{ .x = 456, .y = 224, .width = 268, .height = 56 };
        inline constexpr Bounds CONTROL_ABSOLUTE{ .x = 732, .y = 224, .width = 268, .height = 56 };
        inline constexpr Bounds DESTINATION{ .x = 456, .y = 292, .width = 544, .height = 56 };
        inline constexpr Bounds SPEED{ .x = 456, .y = 364, .width = 544, .height = 56 };
        inline constexpr Bounds CONTROL_EXECUTE{ .x = 456, .y = 452, .width = 360, .height = 56 };
        inline constexpr Bounds CONTROL_AXIS_STOP_2{ .x = 824, .y = 452, .width = 176, .height = 56 };
        inline constexpr Bounds FIELD_ACCELERATION{ .x = 456, .y = 232, .width = 268, .height = 56 };
        inline constexpr Bounds FIELD_DECELERATION{ .x = 732, .y = 232, .width = 268, .height = 56 };
        inline constexpr Bounds FIELD_JERK{ .x = 456, .y = 304, .width = 268, .height = 56 };
        inline constexpr Bounds FIELD_TIMEOUT_S{ .x = 732, .y = 304, .width = 268, .height = 56 };
        inline constexpr Bounds DYNAMICS_HELP{ .x = 468, .y = 397, .width = 520, .height = 48 };
    }
    namespace robot
    {
        inline constexpr Bounds CONTROL_PREVIEW_JOINTS{ .x = 120, .y = 160, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_PREVIEW_POINT{ .x = 416, .y = 160, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_PREVIEW_LINE{ .x = 712, .y = 160, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_ADVANCED{ .x = 712, .y = 160, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_ACCELERATION_FACTOR{ .x = 120, .y = 244, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_DECELERATION_FACTOR{ .x = 416, .y = 244, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_JERK_FACTOR{ .x = 712, .y = 244, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_TIMEOUT_S{ .x = 120, .y = 340, .width = 288, .height = 56 };
        inline constexpr Bounds DYNAMICS_HELP{ .x = 420, .y = 340, .width = 568, .height = 80 };
        inline constexpr Bounds FIRST_COORDINATE{ .x = 120, .y = 236, .width = 288, .height = 56 };
        inline constexpr Bounds SECOND_COORDINATE{ .x = 416, .y = 236, .width = 288, .height = 56 };
        inline constexpr Bounds THIRD_COORDINATE{ .x = 712, .y = 236, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_SPEED_FACTOR{ .x = 120, .y = 316, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_RELATIVE{ .x = 416, .y = 316, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_ABSOLUTE{ .x = 712, .y = 316, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_REFERENCE{ .x = 120, .y = 452, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_EXECUTE{ .x = 712, .y = 452, .width = 288, .height = 56 };
        inline constexpr Bounds PATH_HELP{ .x = 128, .y = 398, .width = 864, .height = 32 };
        inline constexpr Bounds CONTROL_ADVANCED_2{ .x = 416, .y = 316, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_RUN_PREVIEW{ .x = 712, .y = 316, .width = 288, .height = 56 };
        inline constexpr Bounds LABEL_PREVIEW_ONLY_NO_MOTOR_MOVEMENT{ .x = 128,
                                                                      .y = 400,
                                                                      .width = 864,
                                                                      .height = 32 };
        inline constexpr Bounds PREVIEW_SECONDARY_ACTION{ .x = 120, .y = 452, .width = 288, .height = 56 };
    }
    namespace cartesian
    {
        inline constexpr RepeatedBounds POSITION_NAMES{
            .first = { .x = 132, .y = 222, .width = 32, .height = 36 },
            .dy = 64
        };
        inline constexpr RepeatedBounds POSITION_VALUES{
            .first = { .x = 172, .y = 222, .width = 248, .height = 44 },
            .dy = 64
        };
        inline constexpr GridBounds JOG_BUTTONS{ .first = { .x = 456, .y = 288, .width = 120, .height = 68 },
                                                 .columns = 2,
                                                 .dx = 128,
                                                 .dy = 76 };
        inline constexpr Bounds LABEL_ESTIMATED_TCP{ .x = 132, .y = 168, .width = 288, .height = 36 };
        inline constexpr Bounds LABEL_SOURCE{ .x = 128, .y = 412, .width = 292, .height = 40 };
        inline constexpr Bounds PATH_HELP{ .x = 128, .y = 460, .width = 292, .height = 48 };
        inline constexpr Bounds CONTROL_CARTESIAN_JOG_PAGE{ .x = 456, .y = 160, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_CARTESIAN_POSITION{ .x = 640, .y = 160, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_CARTESIAN_DYNAMICS{ .x = 824, .y = 160, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_STEP_MODE{ .x = 456, .y = 224, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_TIMED{ .x = 640, .y = 224, .width = 176, .height = 56 };
        inline constexpr Bounds CONTROL_CONTINUOUS{ .x = 824, .y = 224, .width = 176, .height = 56 };
        inline constexpr Bounds LABEL_STEP_SIZE{ .x = 728, .y = 284, .width = 264, .height = 32 };
        inline constexpr Bounds CONTROL_STEP_SMALL{ .x = 720, .y = 324, .width = 280, .height = 56 };
        inline constexpr Bounds CONTROL_STEP_MEDIUM{ .x = 720, .y = 388, .width = 280, .height = 56 };
        inline constexpr Bounds CONTROL_STEP_LARGE{ .x = 720, .y = 452, .width = 280, .height = 56 };
        inline constexpr Bounds FIELD_SPEED_FACTOR{ .x = 720, .y = 300, .width = 280, .height = 56 };
        inline constexpr Bounds FIELD_DURATION_S{ .x = 720, .y = 388, .width = 280, .height = 56 };
        inline constexpr Bounds LABEL_PRESS_AND_HOLD_N_RELEASE_TO_STOP{ .x = 728,
                                                                        .y = 388,
                                                                        .width = 264,
                                                                        .height = 72 };
        inline constexpr Bounds CONTROL_RELATIVE{ .x = 456, .y = 224, .width = 268, .height = 56 };
        inline constexpr Bounds CONTROL_ABSOLUTE{ .x = 732, .y = 224, .width = 268, .height = 56 };
        inline constexpr Bounds FIELD_X_MM{ .x = 456, .y = 292, .width = 176, .height = 56 };
        inline constexpr Bounds FIELD_Y_MM{ .x = 640, .y = 292, .width = 176, .height = 56 };
        inline constexpr Bounds FIELD_Z_MM{ .x = 824, .y = 292, .width = 176, .height = 56 };
        inline constexpr Bounds FIELD_SPEED_FACTOR_2{ .x = 456, .y = 364, .width = 544, .height = 56 };
        inline constexpr Bounds CONTROL_EXECUTE{ .x = 456, .y = 452, .width = 360, .height = 56 };
        inline constexpr Bounds FIELD_ACCELERATION_FACTOR{ .x = 456, .y = 232, .width = 268, .height = 56 };
        inline constexpr Bounds FIELD_DECELERATION_FACTOR{ .x = 732, .y = 232, .width = 268, .height = 56 };
        inline constexpr Bounds FIELD_JERK_FACTOR{ .x = 456, .y = 304, .width = 268, .height = 56 };
        inline constexpr Bounds FIELD_TIMEOUT_S{ .x = 732, .y = 304, .width = 268, .height = 56 };
        inline constexpr Bounds FIELD_SPEED_FACTOR_3{ .x = 456, .y = 374, .width = 268, .height = 56 };
        inline constexpr Bounds DYNAMICS_HELP{ .x = 736, .y = 370, .width = 264, .height = 80 };
        inline constexpr Bounds LABEL_APPLIES_TO_THE_NEXT_MOVEMENT{ .x = 468,
                                                                    .y = 464,
                                                                    .width = 520,
                                                                    .height = 40 };
    }
    namespace motor
    {
        inline constexpr RepeatedBounds SELECTORS{ .first = { .x = 120, .y = 160, .width = 88, .height = 56 },
                                                   .dx = 96 };
        inline constexpr Bounds CONTROL_MOTOR_MOVE_TAB{ .x = 416, .y = 160, .width = 188, .height = 56 };
        inline constexpr Bounds CONTROL_MOTOR_HOME_TAB{ .x = 612, .y = 160, .width = 188, .height = 56 };
        inline constexpr Bounds CONTROL_MOTOR_DEFAULTS_TAB{ .x = 808, .y = 160, .width = 192, .height = 56 };
        inline constexpr Bounds MOTOR_STATE{ .x = 132, .y = 228, .width = 864, .height = 32 };
        inline constexpr Bounds FIELD_ACCEL_S{ .x = 120, .y = 274, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_DECEL_S{ .x = 416, .y = 274, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_JERK_S{ .x = 712, .y = 274, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_TIMEOUT_S{ .x = 120, .y = 354, .width = 288, .height = 56 };
        inline constexpr Bounds LABEL_APPLIES_TO_THE_NEXT_MOTOR_MOVE{ .x = 420,
                                                                      .y = 374,
                                                                      .width = 568,
                                                                      .height = 32 };
        inline constexpr Bounds CONTROL_ADVANCED{ .x = 120, .y = 452, .width = 584, .height = 56 };
        inline constexpr Bounds CONTROL_ABORT{ .x = 712, .y = 452, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_SHAFT_DEGREES{ .x = 120, .y = 274, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_SPEED_RPM{ .x = 416, .y = 274, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_NEXT_BUFFER{ .x = 712, .y = 274, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_RELATIVE{ .x = 120, .y = 346, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_ABSOLUTE{ .x = 416, .y = 346, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_ACTIVE_SPEED{ .x = 712, .y = 346, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_ADVANCED_2{ .x = 120, .y = 452, .width = 288, .height = 56 };
        inline constexpr Bounds CONTROL_EXECUTE{ .x = 416, .y = 452, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_SEEK_RPM{ .x = 120, .y = 284, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_LATCH_RPM{ .x = 416, .y = 284, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_TIMEOUT_S_2{ .x = 712, .y = 284, .width = 288, .height = 56 };
        inline constexpr Bounds HOMING_HELP{ .x = 132, .y = 378, .width = 856, .height = 32 };
        inline constexpr Bounds CONTROL_REFERENCE{ .x = 120, .y = 452, .width = 584, .height = 56 };
        inline constexpr Bounds FIELD_ACCEL_S_2{ .x = 120, .y = 284, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_DECEL_S_2{ .x = 416, .y = 284, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_JERK_S_2{ .x = 712, .y = 284, .width = 288, .height = 56 };
        inline constexpr Bounds FIELD_TIMEOUT_S_3{ .x = 120, .y = 364, .width = 288, .height = 56 };
        inline constexpr Bounds DEFAULTS_HELP{ .x = 420, .y = 378, .width = 568, .height = 32 };
        inline constexpr Bounds CONTROL_APPLY_DEFAULTS{ .x = 120, .y = 452, .width = 584, .height = 56 };
    }
    namespace maintenance
    {
        inline constexpr Bounds MESSAGE_DETAIL_TEXT{ .x = 128, .y = 184, .width = 864, .height = 130 };
        inline constexpr RepeatedBounds REFERENCE_LAMPS{
            .first = { .x = 132, .y = 230, .width = 0, .height = 0 },
            .dx = 0,
            .dy = 80
        };
        inline constexpr RepeatedBounds REFERENCE_LABELS{
            .first = { .x = 156, .y = 224, .width = 216, .height = 32 },
            .dx = 0,
            .dy = 80
        };
        inline constexpr RepeatedBounds REFERENCE_VALUES{
            .first = { .x = 372, .y = 224, .width = 164, .height = 0 },
            .dx = 0,
            .dy = 80
        };
        inline constexpr RepeatedBounds ALARM_LABELS{
            .first = { .x = 132, .y = 254, .width = 380, .height = 28 },
            .dx = 0,
            .dy = 80
        };
        inline constexpr RepeatedBounds DRIVER_BUTTONS{
            .first = { .x = 120, .y = 312, .width = 288, .height = 56 },
            .dx = 296,
            .dy = 0
        };
        inline constexpr RepeatedBounds JOB_CARDS{
            .first = { .x = 128, .y = 168, .width = 864, .height = 80 },
            .dy = 84
        };
        inline constexpr RepeatedBounds JOB_HEADINGS{
            .first = { .x = 140, .y = 176, .width = 680, .height = 28 },
            .dy = 84
        };
        inline constexpr RepeatedBounds JOB_DETAILS{
            .first = { .x = 140, .y = 198, .width = 680, .height = 46 },
            .dy = 84
        };
        inline constexpr RepeatedBounds JOB_CANCELS{
            .first = { .x = 836, .y = 180, .width = 144, .height = 56 },
            .dy = 84
        };
        inline constexpr RepeatedBounds MESSAGE_CARDS{
            .first = { .x = 128, .y = 204, .width = 744, .height = 56 },
            .dy = 62
        };
        inline constexpr RepeatedBounds MESSAGE_LEVELS{ .first = { .x = 140,
                                                                   .y = MESSAGE_CARDS.first.y,
                                                                   .width = 72,
                                                                   .height = MESSAGE_CARDS.first.height },
                                                        .dy = MESSAGE_CARDS.dy };
        inline constexpr RepeatedBounds MESSAGE_TEXTS{ .first = { .x = 220,
                                                                  .y = MESSAGE_CARDS.first.y,
                                                                  .width = 640,
                                                                  .height = MESSAGE_CARDS.first.height },
                                                       .dy = MESSAGE_CARDS.dy };
        inline constexpr RepeatedBounds MESSAGE_OPEN{ .first = { .x = 880,
                                                                 .y = MESSAGE_CARDS.first.y,
                                                                 .width = 112,
                                                                 .height = MESSAGE_CARDS.first.height },
                                                      .dy = MESSAGE_CARDS.dy };
        inline constexpr Bounds ENABLE_LAMP{ .x = 584, .y = 230 };
        inline constexpr Bounds DRIVER_TABLE{ .x = 120, .y = 160, .width = 880, .height = 128 };
        inline constexpr Bounds CONTROL_IODIGITAL{ .x = 112,
                                                   .y = shell::PAGE_INNER.y,
                                                   .width = 444,
                                                   .height = shell::TAB_HEIGHT };
        inline constexpr Bounds CONTROL_IODRIVERS{ .x = 564,
                                                   .y = shell::PAGE_INNER.y,
                                                   .width = 444,
                                                   .height = shell::TAB_HEIGHT };
        inline constexpr Bounds INPUTS_CARD{ .x = 112,
                                             .y = shell::TABBED_BODY.y,
                                             .width = 444,
                                             .height = shell::TABBED_BODY.height };
        inline constexpr Bounds OUTPUTS_CARD{ .x = 564,
                                              .y = shell::TABBED_BODY.y,
                                              .width = 444,
                                              .height = shell::TABBED_BODY.height };
        inline constexpr Bounds LABEL_INPUTS{ .x = 132, .y = 168, .width = 400, .height = 36 };
        inline constexpr Bounds LABEL_OUTPUTS{ .x = 584, .y = 168, .width = 400, .height = 36 };
        inline constexpr Bounds LABEL_ENABLE_COMMAND{ .x = 608, .y = 224, .width = 226, .height = 32 };
        inline constexpr Bounds VALUE_USABLE_UNKNOWN_S_ENABLED_ON_OFF{ .x = 844,
                                                                       .y = 224,
                                                                       .width = 144,
                                                                       .height = 0 };
        inline constexpr Bounds DRIVER_DETAIL{ .x = 128, .y = 384, .width = 864, .height = 48 };
        inline constexpr auto DETAILS_CARD{ shell::PAGE_INNER };
        inline constexpr Bounds HISTORY_TITLE{ .x = 128, .y = 100, .width = 328, .height = 32 };
        inline constexpr Bounds HISTORY_RANGE{ .x = 128, .y = 134, .width = 328, .height = 24 };
        inline constexpr Bounds CONTROL_TOGGLE_PREVIEWS{ .x = 464, .y = 104, .width = 236, .height = 56 };
        inline constexpr Bounds CONTROL_PREV_JOBS{ .x = 712, .y = 104, .width = 132, .height = 56 };
        inline constexpr Bounds CONTROL_NEXT_JOBS{ .x = 856, .y = 104, .width = 136, .height = 56 };
        inline constexpr Bounds LABEL_NO_JOBS_YET{ .x = 128, .y = 168, .width = 864, .height = 332 };
        inline constexpr Bounds CONDITION_CAPTION{ .x = 128, .y = 100, .width = 720, .height = 24 };
        inline constexpr Bounds LABEL_S_CONDITION_DATA{ .x = 128, .y = 124, .width = 720, .height = 48 };
        inline constexpr Bounds CONDITION_OPEN{ .x = 880, .y = 100, .width = 112, .height = 56 };
        inline constexpr Bounds LABEL_RECENT_MESSAGES{ .x = 128, .y = 173, .width = 864, .height = 28 };
        inline constexpr Bounds EMPTY_MESSAGES{ .x = 128, .y = 204, .width = 864, .height = 242 };
        inline constexpr Bounds MESSAGE_BACK{ .x = 128, .y = 452, .width = 204, .height = 56 };
        inline constexpr Bounds CONTROL_ACKNOWLEDGE{ .x = 128, .y = 452, .width = 264, .height = 56 };
        inline constexpr Bounds CONTROL_TOGGLE_INFO{ .x = 400, .y = 452, .width = 216, .height = 56 };
        inline constexpr Bounds MESSAGES_PREVIOUS{ .x = 712, .y = 452, .width = 132, .height = 56 };
        inline constexpr Bounds MESSAGES_NEXT{ .x = 856, .y = 452, .width = 136, .height = 56 };
        inline constexpr Bounds EMPTY_PAGE_TITLE{ .x = 160, .y = 228, .width = 800, .height = 48 };
        inline constexpr Bounds EMPTY_PAGE_HELP{ .x = 160, .y = 296, .width = 800, .height = 48 };
    }
    namespace network
    {
        inline constexpr Bounds EDITOR_TITLE{ .x = 128, .y = 88, .width = 680, .height = 34 };
        inline constexpr Bounds EDITOR_COUNT{ .x = 820, .y = 92, .width = 172, .height = 32 };
        inline constexpr Bounds EDITOR_FIELD{ .x = 120, .y = 126, .width = 880, .height = 48 };
        inline constexpr Bounds EDITOR_VALUE{ .x = 136, .y = 136, .width = 840, .height = 32 };
        inline constexpr Bounds EDITOR_HELP{ .x = 128, .y = 179, .width = 864, .height = 26 };
        inline constexpr Bounds KEYBOARD{ .x = 128, .y = 207, .width = 864, .height = 242 };
        inline constexpr Bounds SHIFT{ .x = 128, .y = 458, .width = 98, .height = 56 };
        inline constexpr Bounds SYMBOLS{ .x = 234, .y = 458, .width = 98, .height = 56 };
        inline constexpr Bounds SPACE{ .x = 340, .y = 458, .width = 222, .height = 56 };
        inline constexpr Bounds DELETE_KEY{ .x = 570, .y = 458, .width = 126, .height = 56 };
        inline constexpr Bounds APPLY{ .x = 704, .y = 458, .width = 138, .height = 56 };
        inline constexpr Bounds CANCEL{ .x = 850, .y = 458, .width = 142, .height = 56 };
        inline constexpr Bounds SERVER_TITLE{ .x = 124, .y = 158, .width = 520, .height = 34 };
        inline constexpr Bounds SERVER_CLIENTS{ .x = 660, .y = 163, .width = 336, .height = 26 };
        inline constexpr Bounds SERVER_ENDPOINT{ .x = 124, .y = 188, .width = 872, .height = 24 };
        inline constexpr int STATUS_HEIGHT{ 22 };
    }
    namespace motion_settings
    {
        inline constexpr RepeatedBounds TABS{ .first = { .x = 112, .y = 88, .width = 293, .height = 56 },
                                              .dx = 301 };
        inline constexpr Bounds HELP{ .x = 136, .y = 172, .width = 848, .height = 44 };
        inline constexpr RepeatedBounds JOINTS{ .first = { .x = 136, .y = 232, .width = 276, .height = 56 },
                                                .dx = 286 };
        inline constexpr RepeatedBounds FIELDS{ .first = { .x = 136, .y = 306, .width = 276, .height = 56 },
                                                .dx = 286 };
        inline constexpr Bounds FEED{ .x = 136, .y = 174, .width = 276, .height = 56 };
        inline constexpr RepeatedBounds ROTARY{ .first = { .x = 136, .y = 250, .width = 276, .height = 56 },
                                                .dx = 286 };
        inline constexpr RepeatedBounds LINEAR{ .first = { .x = 136, .y = 326, .width = 276, .height = 56 },
                                                .dx = 286 };
        inline constexpr Bounds STATUS{ .x = 136, .y = 392, .width = 848, .height = 44 };
        inline constexpr Bounds BACK{ .x = 136, .y = 444, .width = 180, .height = 56 };
        inline constexpr Bounds DISCARD{ .x = 600, .y = 444, .width = 176, .height = 56 };
        inline constexpr Bounds SAVE{ .x = 788, .y = 444, .width = 196, .height = 56 };
    }
    namespace settings
    {
        inline constexpr Bounds BRIGHTNESS_TRACK{ .x = 120, .y = 248, .width = 880, .height = 56 };
        inline constexpr Bounds CONFIGURATION_TABLE{ .x = 136, .y = 264, .width = 848, .height = 128 };
        inline constexpr Bounds DIAGNOSTIC_TABLE{ .x = 120, .y = 222, .width = 880, .height = 224 };
        inline constexpr RepeatedBounds TABS{ .first = { .x = shell::PAGE_INNER.x,
                                                         .y = shell::PAGE_INNER.y,
                                                         .width = 218,
                                                         .height = shell::TAB_HEIGHT },
                                              .dx = 226 };
        inline constexpr auto CONTENTS_CARD{ shell::TABBED_BODY };
        inline constexpr Bounds LABEL_SCREEN_BRIGHTNESS{ .x = 136, .y = 176, .width = 500, .height = 36 };
        inline constexpr Bounds BRIGHTNESS_VALUE{ .x = 804, .y = 176, .width = 180, .height = 0 };
        inline constexpr Bounds CONTROL_PRESETS{ .x = 136, .y = 436, .width = 300, .height = 56 };
        inline constexpr Bounds CONFIGURATION_STATE{ .x = 136, .y = 176, .width = 832, .height = 40 };
        inline constexpr Bounds CONFIGURATION_ID{ .x = 136, .y = 228, .width = 832, .height = 32 };
        inline constexpr Bounds CONTROL_MOTORS{ .x = 136, .y = 436, .width = 300, .height = 56 };
        inline constexpr Bounds OPEN_MOTION_SETTINGS{ .x = 456, .y = 436, .width = 320, .height = 56 };
        inline constexpr Bounds PROFILE_STATUS{ .x = 136, .y = 404, .width = 848, .height = 35 };
        inline constexpr Bounds CONTROL_DIAGNOSTIC_UI{ .x = 120, .y = 160, .width = 76, .height = 56 };
        inline constexpr Bounds CONTROL_DIAGNOSTIC_IO{ .x = 204, .y = 160, .width = 76, .height = 56 };
        inline constexpr Bounds CONTROL_DIAGNOSTIC_HEAP{ .x = 296, .y = 160, .width = 112, .height = 56 };
        inline constexpr Bounds CONTROL_DIAGNOSTIC_STACKS{ .x = 416, .y = 160, .width = 116, .height = 56 };
        inline constexpr Bounds CONTROL_DIAGNOSTIC_GRAPHICS{ .x = 540, .y = 160, .width = 140, .height = 56 };
        inline constexpr Bounds CONTROL_DIAGNOSTIC_REPORTS{ .x = 688, .y = 160, .width = 152, .height = 56 };
        inline constexpr Bounds CONTROL_DIAGNOSTIC_REFRESH{ .x = 852, .y = 160, .width = 148, .height = 56 };

        inline constexpr Bounds LABEL_UI_GRAPHICS_LIVE_COUNTERS{ .x = 136,
                                                                 .y = 467,
                                                                 .width = 544,
                                                                 .height = 26 };
        inline constexpr Bounds CONTROL_DIAGNOSTIC_PREVIOUS{ .x = 700, .y = 452, .width = 140, .height = 56 };
        inline constexpr Bounds REPORT_TITLE{ .x = 136, .y = 226, .width = 816, .height = 44 };
        inline constexpr RepeatedBounds REPORT_LEVELS{
            .first = { .x = 120, .y = 276, .width = 118, .height = 56 },
            .dx = 126
        };
        inline constexpr Bounds REPORT_QUEUE{ .x = 136, .y = 343, .width = 840, .height = 44 };
        inline constexpr Bounds REPORT_STATUS{ .x = 136, .y = 390, .width = 840, .height = 44 };
        inline constexpr Bounds REPORT_JOURNAL{ .x = 136, .y = 452, .width = 695, .height = 56 };
        inline constexpr Bounds CONTROL_DIAGNOSTIC_NEXT{ .x = 852, .y = 452, .width = 148, .height = 56 };
        inline constexpr Bounds LABEL_RETRIEVING_DIAGNOSTIC_SNAPSHOT{ .x = 136,
                                                                      .y = 248,
                                                                      .width = 832,
                                                                      .height = 40 };
        inline constexpr Bounds SNAPSHOT_ERROR{ .x = 136, .y = 248, .width = 832, .height = 72 };
        inline constexpr Bounds LABEL_NOTE{ .x = 136, .y = 459, .width = 544, .height = 44 };
        inline constexpr Bounds STACK_NOTE{ .x = 136, .y = 459, .width = 350, .height = 44 };
        inline constexpr Bounds THREAD_NAMES{ .x = 500, .y = 452, .width = 188, .height = 56 };
    }
}
