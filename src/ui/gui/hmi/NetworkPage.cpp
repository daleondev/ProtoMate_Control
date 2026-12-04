#include "Text.hpp"
#include "View.hpp"
#include "ui/app/services/Types.hpp"
#include <bit>
#include <cstring>
#include <texts/TextKeysAndLanguages.hpp>
#include <utility>

namespace ui::gui::hmi
{
    namespace
    {
        constexpr auto BODY{ layout::shell::TABBED_BODY };
        constexpr int GAP{ 8 }, CARD_INSET{ 12 }, SERVER_HEIGHT{ 132 };
        constexpr layout::Bounds SERVER_CARD{ .x = BODY.x,
                                              .y = BODY.y,
                                              .width = BODY.width,
                                              .height = SERVER_HEIGHT };
        constexpr layout::Bounds WIFI_CARD{ .x = BODY.x,
                                            .y = BODY.y + SERVER_HEIGHT + GAP,
                                            .width = BODY.width,
                                            .height = BODY.height - SERVER_HEIGHT - GAP };
        constexpr int LEFT{ BODY.x + CARD_INSET }, INNER_WIDTH{ BODY.width - (2 * CARD_INSET) };
        constexpr int HALF_WIDTH{ (INNER_WIDTH - GAP) / 2 }, RIGHT_COLUMN{ LEFT + HALF_WIDTH + GAP };
        constexpr int CELL_WIDTH{ (INNER_WIDTH - 3 * GAP) / 4 }, CELL_STEP{ CELL_WIDTH + GAP };
        constexpr int PAGING_WIDTH{ (CELL_WIDTH - GAP) / 2 };
        constexpr int SERVER_ACTION_Y{ SERVER_CARD.y + SERVER_CARD.height - CARD_INSET -
                                       theme::TOUCH_TARGET };
        constexpr int CREDENTIAL_Y{ WIFI_CARD.y + CARD_INSET },
          CONNECTION_Y{ CREDENTIAL_Y + theme::TOUCH_TARGET + GAP },
          RESULTS_Y{ CONNECTION_Y + theme::TOUCH_TARGET + GAP };

        // Keep the signal strength on the second line even for a 32-byte SSID.
        // The edit field always retains the original name.
        void scan_caption(std::span<char> output, const NetworkEntry& entry)
        {
            constexpr auto ssid_capacity{ services::limits::WIFI_SSID_BYTES + 1 };
            const auto utf8{ std::bit_cast<std::array<std::uint8_t, ssid_capacity>>(entry.ssid) };
            std::array<touchgfx::Unicode::UnicodeChar, ssid_capacity + 1> name{};
            touchgfx::Unicode::fromUTF8(utf8.data(), name.data(), name.size() - 1);
            auto length{ touchgfx::Unicode::strlen(name.data()) };
            for (int i{}; std::cmp_less(i, length); ++i) {
                if (name[i] < ' ') {
                    name[i] = '?';
                }
            }
            touchgfx::TextAreaWithOneWildcard caption{};
            caption.setTypedText(touchgfx::TypedText{ T_CAPTIONCENTER });
            caption.setWildcard(name.data());
            constexpr int text_width{ CELL_WIDTH - (2 * GAP) - 2 };
            while (length && caption.getTextWidth() > text_width) {
                name[length] = 0;
                name[--length] = u'…';
            }
            constexpr auto display_capacity{ ssid_capacity + std::string_view{ "…" }.size() };
            std::array<std::uint8_t, display_capacity> display{};
            touchgfx::Unicode::toUTF8(name.data(), display.data(), display.size());
            const auto text{ std::bit_cast<std::array<char, display_capacity>>(display) };
            format(output, "{}\n{} dBm", text.data(), entry.signal);
        }
    }

    void View::networkDialog()
    {
        const auto& form{ m_model.network };
        const bool password{ form.editing == 2 };
        const auto length{ std::strlen(form.editor.data()) };
        label(password ? "Wi-Fi password" : "Network name", layout::network::EDITOR_TITLE, true);
        Text<text_capacity::CONTROL> counter{};
        format(counter,
               "{} / {}",
               length,
               password ? services::limits::WIFI_PASSWORD_MAX_BYTES : services::limits::WIFI_SSID_BYTES);
        value(counter.data(), layout::network::EDITOR_COUNT);

        card(0, layout::network::EDITOR_FIELD, theme::FIELD);
        label(form.editorLabel(), layout::network::EDITOR_VALUE);
        label(password ? "8 to 63 printable characters. Local profiles store passwords unencrypted."
                       : "1 to 32 bytes. Case-sensitive.",
              layout::network::EDITOR_HELP,
              false,
              touchgfx::LEFT,
              Typography::Small,
              theme::MUTED);

        layout::position(m_keyboard, layout::network::KEYBOARD);
        m_keyboard.configure(*presenter, form.layer, m_model.editor_revision);

        button(TextShift,
               "Shift",
               layout::network::SHIFT,
               form.layer != KeyboardLayer::Symbols,
               form.layer == KeyboardLayer::Upper);
        button(TextSymbols, form.layer == KeyboardLayer::Symbols ? "ABC" : "#+=", layout::network::SYMBOLS);
        button(TextSpace, "Space", layout::network::SPACE);
        button(TextDelete, "Delete", layout::network::DELETE_KEY, length != 0);
        button(TextApply, "Apply", layout::network::APPLY, form.validEntry(), false, theme::SELECTED);
        button(TextCancel, "Cancel", layout::network::CANCEL);
    }

    void View::networkPage()
    {
        const auto status{ m_model.backend ? m_model.backend->networkStatus() : NetworkStatus{} };
        const auto& form{ m_model.network };
        Text<text_capacity::MESSAGE> text{};
        card(0, SERVER_CARD);
        format(text, "OPC UA {}", status.server ? "online" : "stopped");
        label(text.data(), layout::network::SERVER_TITLE, true);
        format(text,
               "{} {}  ·  Remote control {}",
               status.clients,
               status.clients == 1 ? "client" : "clients",
               status.remote ? "on" : "off");
        label(text.data(),
              layout::network::SERVER_CLIENTS,
              false,
              touchgfx::RIGHT,
              Typography::Caption,
              theme::MUTED);

        if (status.wifi && status.connected && status.address) {
            const auto octets{ services::ipv4_octets(status.address) };
            format(text,
                   "Wi-Fi connected  ·  opc.tcp://{}.{}.{}.{}:4840",
                   octets[0],
                   octets[1],
                   octets[2],
                   octets[3]);
        }
        else if (!status.wifi) {
            format(text, "Host network  ·  OPC UA port 4840");
        }
        else {
            format(text,
                   "Wi-Fi {}  ·  {}",
                   status.connected ? "connected" : "offline",
                   status.saved ? "Profile saved" : "No saved profile");
        }
        label(text.data(),
              layout::network::SERVER_ENDPOINT,
              false,
              touchgfx::LEFT,
              Typography::Caption,
              theme::MUTED);
        button(status.remote ? RemoteRevoke : RemoteAllow,
               status.remote ? "Revoke remote control" : "Allow remote control",
               LEFT,
               SERVER_ACTION_Y,
               HALF_WIDTH);
        button(status.server ? ServerStop : ServerStart,
               status.server ? "Stop server" : "Start server",
               RIGHT_COLUMN,
               SERVER_ACTION_Y,
               HALF_WIDTH);
        if (!status.wifi) {
            return;
        }

        card(1, WIFI_CARD, theme::FIELD);
        const auto ssid{ form.selectedSsid(status) };
        if (ssid.empty()) {
            format(text, "Enter Wi-Fi network name");
        }
        else {
            format(text, "Wi-Fi network: {}", ssid);
        }
        button(NetworkSSID, text.data(), LEFT, CREDENTIAL_Y, HALF_WIDTH, theme::TOUCH_TARGET, !status.busy);
        button(NetworkPassword,
               form.password[0] ? "Password: ********" : "Enter password",
               RIGHT_COLUMN,
               CREDENTIAL_Y,
               HALF_WIDTH,
               theme::TOUCH_TARGET,
               !status.busy);
        button(NetworkConnect,
               form.usesSavedProfile(status) ? "Connect saved" : "Connect and save",
               LEFT,
               CONNECTION_Y,
               CELL_WIDTH,
               theme::TOUCH_TARGET,
               form.canConnect(status));
        button(NetworkDisconnect,
               "Disconnect",
               LEFT + CELL_STEP,
               CONNECTION_Y,
               CELL_WIDTH,
               theme::TOUCH_TARGET,
               status.connected && !status.busy);
        button(NetworkForget,
               "Forget profile",
               LEFT + (2 * CELL_STEP),
               CONNECTION_Y,
               CELL_WIDTH,
               theme::TOUCH_TARGET,
               !status.busy && (status.saved || status.ssid[0]));
        button(NetworkScan,
               status.scanning ? "Scanning…" : "Scan Wi-Fi",
               LEFT + (3 * CELL_STEP),
               CONNECTION_Y,
               CELL_WIDTH,
               theme::TOUCH_TARGET,
               !status.busy);

        networkScanResults(status, ssid);
    }

    void View::networkScanResults(const NetworkStatus& status, std::string_view ssid)
    {
        Text<text_capacity::MESSAGE> text{};
        const unsigned page{ m_model.network.scanPage(status.scan_count) };
        const unsigned offset{ page * NETWORKS_PER_PAGE };
        const unsigned end{ std::min(offset + NETWORKS_PER_PAGE, status.scan_count) };
        for (unsigned index{ offset }; index < end; ++index) {
            NetworkEntry entry{};
            if (m_model.backend->networkEntry(index, entry)) {
                scan_caption(text, entry);
                const auto column{ index - offset };
                button(NetworkEntry0 + column,
                       text.data(),
                       LEFT + (int(column) * CELL_STEP),
                       RESULTS_Y,
                       CELL_WIDTH,
                       theme::TOUCH_TARGET,
                       !status.busy,
                       ssid == entry.ssid.data());
            }
        }
        if (status.scan_count > NETWORKS_PER_PAGE) {
            button(NetworkScanPrevious,
                   "Prev",
                   LEFT + (3 * CELL_STEP),
                   RESULTS_Y,
                   PAGING_WIDTH,
                   theme::TOUCH_TARGET,
                   page > 0 && !status.busy);
            button(NetworkScanNext,
                   "Next",
                   LEFT + (3 * CELL_STEP) + PAGING_WIDTH + GAP,
                   RESULTS_Y,
                   PAGING_WIDTH,
                   theme::TOUCH_TARGET,
                   end < status.scan_count && !status.busy);
        }

        if (status.scanning) {
            format(text, "Scanning for Wi-Fi networks…");
        }
        else if (status.busy) {
            format(text, "Updating Wi-Fi connection…");
        }
        else if (status.error) {
            format(text, "Wi-Fi connection error ({})", status.error);
        }
        else if (status.scan_error) {
            format(text, "Wi-Fi scan failed ({})", status.scan_error);
        }
        else if (status.scan_count && status.scan_omitted) {
            format(text,
                   "Networks {}–{} of {} · {} more omitted by the radio",
                   offset + 1,
                   end,
                   status.scan_count,
                   status.scan_omitted);
        }
        else if (status.scan_count) {
            format(text, "Networks {}–{} of {}", offset + 1, end, status.scan_count);
        }
        else {
            format(text, "No Wi-Fi scan results");
        }
        const auto color{ status.error || status.scan_error ? theme::AMBER : theme::MUTED };
        label(text.data(),
              LEFT,
              status.scan_count ? RESULTS_Y + theme::TOUCH_TARGET + 2 : RESULTS_Y,
              INNER_WIDTH,
              layout::network::STATUS_HEIGHT,
              false,
              touchgfx::LEFT,
              Typography::Small,
              color);
    }
}
