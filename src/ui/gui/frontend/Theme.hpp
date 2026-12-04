#pragma once
#include <cstdint>
namespace ui::gui::theme
{
    inline constexpr std::uint32_t BACKGROUND{ 0x13171c }, SURFACE{ 0x1e232a }, BORDER{ 0x343b45 };
    inline constexpr std::uint32_t LABEL{ 0xd7dfe7 }, TEXT{ 0xf1f4f7 }, MUTED{ 0xabb7c4 };
    inline constexpr std::uint32_t CONTROL{ 0x2a313a }, CONTROL_BORDER{ 0x47535f }, FIELD{ 0x181e25 };
    inline constexpr std::uint32_t ACCENT{ 0x79baff }, PRIMARY{ 0x205d9e }, PRESSED{ 0x324f6b };
    inline constexpr std::uint32_t SELECTED{ 0x283b50 }, SELECTED_BORDER{ 0x5983a9 };
    inline constexpr std::uint32_t DISABLED{ 0x20262d }, DISABLED_TEXT{ 0x84919d };
    inline constexpr std::uint32_t DANGER{ 0x96383f }, DANGER_BORDER{ 0xd6777c };
    inline constexpr std::uint32_t GREEN{ 0x76d7ac }, AMBER{ 0xf3c276 }, RED{ 0xff9399 };
    inline constexpr std::uint32_t X_AXIS{ 0xa63247 }, Y_AXIS{ 0x207a4b }, Z_AXIS{ 0x185fb2 };
    inline constexpr int CONTROL_RADIUS{ 7 }, LABEL_HEIGHT{ 32 }, FIELD_WIDTH{ 200 };
    inline constexpr int SPACING{ 16 }, RADIUS{ 10 }, TOUCH_TARGET{ 56 }, ANIMATION_FRAMES{ 120 };
    inline constexpr int NAV_WIDTH{ 88 }, CONTENT_X{ 104 }, CONTENT_WIDTH{ 912 };
    inline constexpr int VIEW_X{ 112 }, VIEW_Y{ 100 }, VIEW_WIDTH{ 640 }, VIEW_HEIGHT{ 400 };
}
