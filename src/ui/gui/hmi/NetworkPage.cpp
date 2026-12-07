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
        constexpr int SERVER_ACTION_Y{ SERVER_CARD.y + SERVER_CARD.height - CARD_INSET -
                                       theme::TOUCH_TARGET };
        constexpr int CREDENTIAL_Y{ WIFI_CARD.y + CARD_INSET },
          CONNECTION_Y{ CREDENTIAL_Y + theme::TOUCH_TARGET + GAP },
          RESULTS_Y{ CONNECTION_Y + theme::TOUCH_TARGET + GAP };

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

    void View::networkServerCard(const NetworkStatus& status)
    {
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
            format(text, "opc.tcp://{}.{}.{}.{}:4840", octets[0], octets[1], octets[2], octets[3]);
        }
        else if (!status.wifi) {
            format(text, "Network unavailable");
        }
        else {
            format(text,
                   "Hotspot {}  ·  {}",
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
               HALF_WIDTH,
               theme::TOUCH_TARGET,
               status.remote || (status.server && status.connected && !status.busy));
        button(status.server ? ServerStop : ServerStart,
               status.server ? "Stop server" : "Start server",
               RIGHT_COLUMN,
               SERVER_ACTION_Y,
               HALF_WIDTH);
    }

    void View::networkPage()
    {
        const auto status{ m_model.backend ? m_model.backend->networkStatus() : NetworkStatus{} };
        networkServerCard(status);
        if (!status.wifi) {
            return;
        }

        const auto& form{ m_model.network };
        Text<text_capacity::MESSAGE> text{};
        const bool can_edit{ status.saved && !status.busy };
        const bool hotspot_enabled{ status.connected || status.enabled };
        card(1, WIFI_CARD, theme::FIELD);
        const auto ssid{ form.selectedSsid(status) };
        format(text, "Name: {}", ssid.empty() ? "Unavailable" : ssid);
        button(NetworkSSID, text.data(), LEFT, CREDENTIAL_Y, HALF_WIDTH, theme::TOUCH_TARGET, can_edit);
        button(NetworkPassword,
               form.password[0] ? "New passphrase entered" : "Change passphrase",
               RIGHT_COLUMN,
               CREDENTIAL_Y,
               HALF_WIDTH,
               theme::TOUCH_TARGET,
               can_edit);
        button(HotspotSave,
               "Save changes",
               LEFT,
               CONNECTION_Y,
               CELL_WIDTH,
               theme::TOUCH_TARGET,
               form.canSave(status));
        button(hotspot_enabled ? HotspotDisable : HotspotEnable,
               hotspot_enabled ? "Disable hotspot" : "Enable hotspot",
               LEFT + CELL_STEP,
               CONNECTION_Y,
               CELL_WIDTH,
               theme::TOUCH_TARGET,
               can_edit);
        button(HotspotRotate,
               "Generate new key",
               LEFT + (2 * CELL_STEP),
               CONNECTION_Y,
               CELL_WIDTH,
               theme::TOUCH_TARGET,
               !status.busy);
        button(HotspotReveal,
               form.revealed[0] ? "Hide key" : "Show key",
               LEFT + (3 * CELL_STEP),
               CONNECTION_Y,
               CELL_WIDTH,
               theme::TOUCH_TARGET,
               can_edit);
        if (form.revealed[0]) {
            // Long custom passphrases span two lines.
            const std::string_view key{ form.revealed.data() };
            constexpr std::size_t line_width{ 32 };
            const auto split{ std::min(key.size(), line_width) };
            format(text, "{}{}{}", key.substr(0, split), split < key.size() ? "\n" : "", key.substr(split));
        }
        else if (status.busy) {
            format(text, "Updating hotspot…");
        }
        else if (status.error) {
            format(text, "Hotspot error ({})", status.error);
        }
        else if (status.connected && status.stations >= 0) {
            format(text,
                   "Hotspot ready  ·  {} Wi-Fi {}",
                   status.stations,
                   status.stations == 1 ? "device" : "devices");
        }
        else {
            format(text, "{}", status.connected ? "Hotspot ready" : "Hotspot disabled");
        }
        label(text.data(),
              LEFT,
              RESULTS_Y,
              INNER_WIDTH,
              theme::TOUCH_TARGET,
              false,
              touchgfx::LEFT,
              Typography::Small,
              status.error ? theme::AMBER : theme::MUTED);
    }
}
