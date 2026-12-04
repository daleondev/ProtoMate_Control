#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <span>

namespace ui::opcua::util
{
    // Catalog strings must contain complete UTF-8 scalar values and fit a NUL-terminated buffer.
    constexpr bool valid_utf8(std::span<const std::uint8_t> text)
    {
        constexpr unsigned ascii_mask{ 0x7f };
        constexpr unsigned continuation_bits{ 6 };
        constexpr int continuation_tag{ 0b10 };
        constexpr unsigned continuation_mask{ (1U << continuation_bits) - 1 };
        constexpr std::array minimum_by_width{ 0U, 0U, 0x80U, 0x800U, 0x10000U };
        constexpr unsigned first_surrogate{ 0xd800 };
        constexpr unsigned last_surrogate{ 0xdfff };
        constexpr unsigned last_scalar{ 0x10ffff };
        while (!text.empty()) {
            const auto first{ text.front() };
            text = text.subspan(1);
            if (first == 0) {
                return false;
            }
            if (first <= ascii_mask) {
                continue;
            }
            const auto width{ static_cast<unsigned>(std::countl_one(first)) };
            if (width < 2 || width >= minimum_by_width.size() || text.size() < width - 1) {
                return false;
            }
            unsigned code{ first & (ascii_mask >> width) };
            for (const auto next : text.first(width - 1)) {
                if ((next >> continuation_bits) != continuation_tag) {
                    return false;
                }
                code = (code << continuation_bits) | (next & continuation_mask);
            }
            if (code < minimum_by_width[width] || code > last_scalar ||
                (code >= first_surrogate && code <= last_surrogate)) {
                return false;
            }
            text = text.subspan(width - 1);
        }
        return true;
    }
}
