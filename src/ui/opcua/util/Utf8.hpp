#pragma once
#include <cstdint>
#include <span>
namespace ui::opcua::util
{
    // UA String is UTF-8, not an arbitrary byte buffer. Reject NUL, overlong
    // encodings, surrogate code points and values beyond Unicode's range.
    constexpr bool valid_utf8(std::span<const std::uint8_t> text)
    {
        for (std::size_t i{}; i < text.size();) {
            const auto first{ text[i++] };
            if (first == 0)
                return false;
            if (first < 0x80)
                continue;
            unsigned remaining{};
            std::uint32_t code{}, minimum{};
            if (first >= 0xC2 && first <= 0xDF) {
                remaining = 1;
                code = first & 0x1F;
                minimum = 0x80;
            }
            else if (first >= 0xE0 && first <= 0xEF) {
                remaining = 2;
                code = first & 0x0F;
                minimum = 0x800;
            }
            else if (first >= 0xF0 && first <= 0xF4) {
                remaining = 3;
                code = first & 7;
                minimum = 0x10000;
            }
            else
                return false;
            if (text.size() - i < remaining)
                return false;
            while (remaining--) {
                const auto next{ text[i++] };
                if ((next & 0xC0) != 0x80)
                    return false;
                code = (code << 6) | (next & 0x3F);
            }
            if (code < minimum || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF))
                return false;
        }
        return true;
    }
}
