#include "filesystem.hpp"

#include <algorithm>

namespace ui::cli::filesystem
{
    auto resolve_path(std::string_view /*value*/, std::string_view /*argument_name*/) -> PathResult
    {
        return std::unexpected(CallbackError{ .message = "filesystem unavailable", .exit_code = 1 });
    }

    auto expand_wildcards(std::string_view pattern, std::span<const std::uint8_t> wildcard_mask)
      -> WildcardResult
    {
        if (std::ranges::any_of(wildcard_mask, [](auto active) { return active != 0; })) {
            return std::unexpected(CallbackError{ .message = "filesystem unavailable", .exit_code = 1 });
        }
        return std::vector<std::string>{ std::string{ pattern } };
    }

    void setup(Parser& /*parser*/) {}
}
