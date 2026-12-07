#pragma once
#include "ui/app/services/Limits.hpp"
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace ui::opcua::util
{
    struct WifiCredentials
    {
        std::array<char, services::limits::WIFI_SSID_BYTES + 1> ssid{};
        std::array<char, services::limits::WIFI_PASSWORD_MAX_BYTES + 1> password{};
        [[nodiscard]] static bool valid(std::string_view ssid, std::string_view password) noexcept;
    };
    struct WifiProfile
    {
        static constexpr std::size_t SSID_OFFSET{ sizeof(std::uint32_t) + sizeof(std::uint64_t) };
        static constexpr std::size_t PASSWORD_OFFSET{ SSID_OFFSET + services::limits::WIFI_SSID_BYTES + 1 };
        static constexpr std::size_t CRC_OFFSET{ PASSWORD_OFFSET + services::limits::WIFI_PASSWORD_MAX_BYTES +
                                                 1 };
        using Record = std::array<unsigned char, CRC_OFFSET + sizeof(std::uint32_t)>;
        WifiCredentials credentials{};
        std::uint64_t generation{};
        bool enabled{ true };
        [[nodiscard]] Record encode() const noexcept;
        [[nodiscard]] static bool decode(std::span<const unsigned char> record, WifiProfile& output) noexcept;
    };
    // Erase credential temporaries even with optimization enabled.
    void erase_credentials(void* memory, std::size_t size) noexcept;
}
