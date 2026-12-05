#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <pneumo/logging.hpp>
#include <string>
#include <string_view>

namespace reports
{
    enum class Kind : std::uint8_t
    {
        Log,
        Crash
    };
    enum class Core : std::uint8_t
    {
        UI,
        IO
    };

    struct Fault
    {
        std::uint32_t pc{}, lr{}, sp{}, cfsr{}, hfsr{}, bfar{}, mmfar{}, ipsr{}, flags{};
        std::string detail{};
    };

    struct Event
    {
        Kind kind{ Kind::Log };
        Core core{ Core::UI };
        pnm::log::Level level{ pnm::log::Level::Error };
        std::uint64_t boot_id{}, event_id{}, uptime_ms{};
        std::optional<std::int64_t> utc_ms{};
        std::string build_id{}, message{}, file{}, function{}, context{};
        std::uint32_t line{}, column{};
        bool truncated{};
        std::optional<Fault> fault{};
    };

    inline constexpr std::array<std::string_view, 7> LEVEL_NAMES{ "off",  "trace", "debug",   "info",
                                                                  "warn", "error", "critical" };

    [[nodiscard]] constexpr std::string_view level_name(pnm::log::Level level) noexcept
    {
        const auto i{ static_cast<std::size_t>(level) };
        return i < LEVEL_NAMES.size() ? LEVEL_NAMES[i] : std::string_view{};
    }

    [[nodiscard]] constexpr std::optional<pnm::log::Level> parse_level(std::string_view name) noexcept
    {
        for (std::size_t i{}; i < LEVEL_NAMES.size(); ++i) {
            if (name == LEVEL_NAMES[i]) {
                return static_cast<pnm::log::Level>(i);
            }
        }
        return {};
    }
}
