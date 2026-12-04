#pragma once
#include "ui/app/services/Text.hpp"
#include <string_view>
namespace ui::gui::hmi
{
    namespace text_capacity = services::text_capacity;
    using services::format;
    using services::Text;

    inline void message_summary(Text<text_capacity::LABEL>& result, std::string_view text, unsigned limit)
    {
        if (text.size() <= limit) {
            format(result, "{}", text);
            return;
        }
        auto end{ text.substr(0, limit).rfind(' ') };
        if (end == std::string_view::npos || end < limit / 2) {
            end = limit;
            while (end && (static_cast<unsigned char>(text[end]) & 0xc0U) == 0x80U)
                --end;
        }
        auto prefix{ text.substr(0, end) };
        while (prefix.ends_with('.') || prefix.ends_with(' '))
            prefix.remove_suffix(1);
        if (prefix.ends_with("…"))
            prefix.remove_suffix(std::string_view{ "…" }.size());
        format(result, "{}…", prefix);
    }
}
