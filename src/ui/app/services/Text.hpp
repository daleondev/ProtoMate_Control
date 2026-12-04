#pragma once
#include <algorithm>
#include <array>
#include <format>
#include <span>
#include <string_view>
#include <utility>

namespace ui::services
{
    namespace text_capacity
    {
        inline constexpr unsigned LABEL{ 96 }, CONTROL{ 48 }, MESSAGE{ 160 }, DETAIL{ 192 }, NAME{ 40 },
          SHORT{ 32 }, NUMBER{ 24 };
    }
    template<unsigned N>
    using Text = std::array<char, N>;

    constexpr std::size_t utf8_boundary(std::string_view text, std::size_t offset)
    {
        constexpr unsigned continuation_mask{ 0xc0U };
        constexpr unsigned continuation_tag{ 0x80U };
        while (offset && offset < text.size() &&
               (static_cast<unsigned char>(text[offset]) & continuation_mask) == continuation_tag) {
            --offset;
        }
        return offset;
    }

    // Catalog and presentation buffers retain complete UTF-8 code points when shortened.
    template<std::size_t N, std::size_t M>
    void copy_text(std::array<char, N>& output, const std::array<char, M>& input)
    {
        static_assert(N > 0);
        const std::string_view text{ input.begin(), std::ranges::find(input, '\0') };
        const auto size{ utf8_boundary(text, std::min(N - 1, text.size())) };
        std::ranges::copy(text.substr(0, size), output.begin());
        output[size] = '\0';
    }

    // Bounded, allocation-free presentation formatting, always NUL terminated.
    template<class... Args>
    void format(std::span<char> output, std::format_string<Args...> pattern, Args&&... args)
    {
        if (output.empty()) {
            return;
        }
        // Writing one lookahead byte tells us if the first omitted byte continues a character.
        const auto result{ std::format_to_n(
          output.data(), output.size(), pattern, std::forward<Args>(args)...) };
        const std::string_view written{ output.data(), result.out };
        output[utf8_boundary(written, std::min(written.size(), output.size() - 1))] = '\0';
    }
}
