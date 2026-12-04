#pragma once
#include "ui/app/services/Limits.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace ui::gui::hmi
{
    enum class KeyboardLayer : std::uint8_t
    {
        Lower,
        Upper,
        Symbols
    };
    inline constexpr unsigned NETWORKS_PER_PAGE{ 3 };
    enum class NetworkAction : std::uint8_t
    {
        Scan,
        Connect,
        Disconnect,
        Forget,
        StartServer,
        StopServer,
        AllowRemote,
        RevokeRemote
    };
    struct NetworkStatus
    {
        bool wifi{}, connected{}, busy{}, saved{}, server{}, remote{}, scanning{};
        unsigned clients{}, scan_count{}, scan_omitted{};
        int error{}, scan_error{};
        std::uint32_t address{};
        std::array<char, services::limits::WIFI_SSID_BYTES + 1> ssid{};
    };
    struct NetworkEntry
    {
        std::array<char, services::limits::WIFI_SSID_BYTES + 1> ssid{};
        int signal{};
        unsigned channel{};
    };
    // Only the active GUI editor holds a private copy. Nothing is sent to
    // message history, telemetry, snapshots, or the OPC UA address space.
    struct NetworkForm
    {
        std::array<char, services::limits::WIFI_SSID_BYTES + 1> ssid{};
        std::array<char, services::limits::WIFI_PASSWORD_MAX_BYTES + 1> password{}, editor{};
        KeyboardLayer layer{ KeyboardLayer::Lower };
        std::uint8_t editing{};
        unsigned scan_page{};
        unsigned scanPage(unsigned count) const noexcept
        {
            return count ? std::min(scan_page, (count - 1) / NETWORKS_PER_PAGE) : 0;
        }
        bool validEntry() const noexcept
        {
            const auto length{ std::string_view{ editor.data() }.size() };
            return editing == 1 ? length != 0
                                : editing == 2 && length >= services::limits::WIFI_PASSWORD_MIN_BYTES;
        }
        const char* editorLabel() const noexcept
        {
            if (editing == 2) {
                return editor[0] ? "********" : "Enter password";
            }
            return editor[0] ? editor.data() : "Enter SSID";
        }
        std::string_view selectedSsid(const NetworkStatus& status) const noexcept
        {
            return ssid[0] ? ssid.data() : status.ssid.data();
        }
        bool usesSavedProfile(const NetworkStatus& status) const noexcept
        {
            return status.saved && !password[0] && selectedSsid(status) == status.ssid.data();
        }
        bool canConnect(const NetworkStatus& status) const noexcept
        {
            return !status.busy &&
                   (usesSavedProfile(status) || (!selectedSsid(status).empty() && password[0]));
        }
        void selectSsid(std::string_view name) noexcept
        {
            if (name == ssid.data()) {
                return;
            }
            if (ssid[0]) {
                wipe(password);
            }
            ssid.fill(0);
            std::copy_n(name.begin(), std::min(name.size(), ssid.size() - 1), ssid.begin());
        }
        void clear() noexcept
        {
            clearEditor();
            wipe(password);
            ssid.fill(0);
            scan_page = 0;
        }
        void clearEditor() noexcept
        {
            wipe(editor);
            editing = 0;
            layer = KeyboardLayer::Lower;
        }

      private:
        static void wipe(std::array<char, services::limits::WIFI_PASSWORD_MAX_BYTES + 1>& secret) noexcept
        {
            for (auto& c : secret) {
                *static_cast<volatile char*>(&c) = 0;
            }
        }
    };
}
