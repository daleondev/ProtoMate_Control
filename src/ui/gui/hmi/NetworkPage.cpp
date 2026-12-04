#include "View.hpp"
#include <cstring>
#include <texts/TextKeysAndLanguages.hpp>

namespace ui::gui::hmi
{
    namespace
    {
        // Keep the signal strength on the second line even for a 32-byte SSID.
        // The edit field always retains the original name.
        void scan_caption(std::span<char> output, const NetworkEntry& entry)
        {
            std::array<touchgfx::Unicode::UnicodeChar, 34> name{};
            touchgfx::Unicode::fromUTF8(
              reinterpret_cast<const std::uint8_t*>(entry.ssid.data()), name.data(), name.size() - 1);
            auto length{ touchgfx::Unicode::strlen(name.data()) };
            for (int i{}; i < length; ++i) {
                if (name[i] < ' ')
                    name[i] = '?';
            }
            const auto* font{ touchgfx::TypedText(T_CAPTIONCENTER).getFont() };
            constexpr int text_width{ 210 - 2 * 8 - 2 };
            while (length && font->getStringWidth(touchgfx::TEXT_DIRECTION_LTR, name.data()) > text_width) {
                name[length] = 0;
                name[--length] = u'…';
            }
            std::array<std::uint8_t, 40> display{};
            touchgfx::Unicode::toUTF8(name.data(), display.data(), display.size());
            format(output, "{}\n{} dBm", reinterpret_cast<const char*>(display.data()), entry.signal);
        }
    }

    void View::networkDialog()
    {
        const auto& form{ m_model.network };
        const bool password{ form.editing == 2 };
        const auto length{ std::strlen(form.editor.data()) };
        label(password ? "Wi-Fi password" : "Network name", 128, 88, 680, 34, true);
        std::array<char, 48> counter{};
        format(counter, "{} / {}", length, password ? 63 : 32);
        value(counter.data(), 820, 92, 172);

        card(0, { 120, 126, 880, 48 }, theme::FIELD);
        label(form.editorLabel(), 136, 136, 840, 32);
        label(password ? "8 to 63 printable characters. Local profiles store passwords unencrypted."
                       : "1 to 32 bytes. Case-sensitive.",
              128,
              179,
              864,
              26,
              false,
              touchgfx::LEFT,
              Typography::Small,
              theme::MUTED);

        m_keyboard.setPosition(128, 207, 864, 242);
        m_keyboard.configure(*presenter, form.layer, m_model.editor_revision);

        button(TextShift,
               "Shift",
               128,
               458,
               98,
               56,
               form.layer != KeyboardLayer::Symbols,
               form.layer == KeyboardLayer::Upper);
        button(TextSymbols, form.layer == KeyboardLayer::Symbols ? "ABC" : "#+=", 234, 458, 98, 56);
        button(TextSpace, "Space", 340, 458, 222);
        button(TextDelete, "Delete", 570, 458, 126, 56, length != 0);
        button(TextApply, "Apply", 704, 458, 138, 56, form.validEntry(), false, theme::SELECTED);
        button(TextCancel, "Cancel", 850, 458, 142);
    }

    void View::networkPage()
    {
        const auto status{ m_model.backend ? m_model.backend->networkStatus() : NetworkStatus{} };
        const auto& form{ m_model.network };
        std::array<char, 128> text{};
        card(0, { 112, 150, 896, 135 });
        format(text, "OPC UA {}", status.server ? "online" : "stopped");
        label(text.data(), 128, 156, 520, 36, true);
        format(text,
               "{} {}  ·  Remote control {}",
               status.clients,
               status.clients == 1 ? "client" : "clients",
               status.remote ? "on" : "off");
        label(text.data(), 660, 163, 332, 26, false, touchgfx::RIGHT, Typography::Caption, theme::MUTED);

        if (status.wifi && status.connected && status.address)
            format(text,
                   "Wi-Fi connected  ·  opc.tcp://{}.{}.{}.{}:4840",
                   status.address >> 24,
                   (status.address >> 16) & 255,
                   (status.address >> 8) & 255,
                   status.address & 255);
        else if (!status.wifi)
            format(text, "Host network  ·  OPC UA port 4840");
        else
            format(text,
                   "Wi-Fi {}  ·  {}",
                   status.connected ? "connected" : "offline",
                   status.saved ? "Profile saved" : "No saved profile");
        label(text.data(), 128, 193, 864, 28, false, touchgfx::LEFT, Typography::Caption, theme::MUTED);
        button(status.remote ? RemoteRevoke : RemoteAllow,
               status.remote ? "Revoke remote control" : "Allow remote control",
               128,
               226,
               426);
        button(status.server ? ServerStop : ServerStart,
               status.server ? "Stop server" : "Start server",
               564,
               226,
               428);
        if (!status.wifi)
            return;

        card(1, { 112, 288, 896, 228 }, theme::FIELD);
        const auto ssid{ form.selectedSsid(status) };
        if (ssid.empty())
            format(text, "Enter Wi-Fi network name");
        else
            format(text, "Wi-Fi network: {}", ssid);
        button(NetworkSSID, text.data(), 128, 292, 426, 56, !status.busy);
        button(NetworkPassword,
               form.password[0] ? "Password: ********" : "Enter password",
               564,
               292,
               428,
               56,
               !status.busy);
        button(NetworkConnect,
               form.usesSavedProfile(status) ? "Connect saved" : "Connect and save",
               128,
               356,
               208,
               56,
               form.canConnect(status));
        button(NetworkDisconnect, "Disconnect", 344, 356, 208, 56, status.connected && !status.busy);
        button(NetworkForget, "Forget profile", 560, 356, 208, 56, status.saved && !status.busy);
        button(NetworkScan, status.scanning ? "Scanning…" : "Scan Wi-Fi", 776, 356, 216, 56, !status.busy);

        const unsigned page{ form.scanPage(status.scan_count) };
        const unsigned offset{ page * NETWORKS_PER_PAGE };
        const unsigned end{ std::min(offset + NETWORKS_PER_PAGE, status.scan_count) };
        for (unsigned index{ offset }; index < end; ++index) {
            NetworkEntry entry{};
            if (m_model.backend->networkEntry(index, entry)) {
                scan_caption(text, entry);
                const auto column{ index - offset };
                button(NetworkEntry0 + column,
                       text.data(),
                       128 + int(column) * 218,
                       421,
                       210,
                       56,
                       !status.busy,
                       ssid == entry.ssid.data());
            }
        }
        if (status.scan_count > NETWORKS_PER_PAGE) {
            button(NetworkScanPrevious, "Prev", 782, 421, 100, 56, page > 0 && !status.busy);
            button(NetworkScanNext, "Next", 890, 421, 102, 56, end < status.scan_count && !status.busy);
        }

        if (status.scanning)
            format(text, "Scanning for Wi-Fi networks…");
        else if (status.busy)
            format(text, "Updating Wi-Fi connection…");
        else if (status.error)
            format(text, "Wi-Fi connection error ({})", status.error);
        else if (status.scan_error)
            format(text, "Wi-Fi scan failed ({})", status.scan_error);
        else if (status.scan_count && status.scan_omitted)
            format(text,
                   "Networks {}–{} of {} · {} more omitted by the radio",
                   offset + 1,
                   end,
                   status.scan_count,
                   status.scan_omitted);
        else if (status.scan_count)
            format(text, "Networks {}–{} of {}", offset + 1, end, status.scan_count);
        else
            format(text, "No Wi-Fi scan results");
        const auto color{ status.error || status.scan_error ? theme::AMBER : theme::MUTED };
        label(text.data(),
              128,
              status.scan_count ? 485 : 435,
              864,
              26,
              false,
              touchgfx::LEFT,
              Typography::Small,
              color);
    }
}
