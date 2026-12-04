#include "Presenter.hpp"
#include "Text.hpp"
#include <cstring>

namespace ui::gui::hmi
{
    void Presenter::editText(char key)
    {
        auto& form{ m_model.network };
        if (!form.editing) {
            return;
        }
        const auto length{ std::strlen(form.editor.data()) };
        const auto capacity{ form.editing == 1 ? form.ssid.size() : form.password.size() };
        if (key == '\x1b') {
            form.clearEditor();
        }
        else if (key == '\b' || key == '\x7f') {
            if (length) {
                const auto start{ utf8_boundary({ form.editor.data(), length }, length - 1) };
                std::fill(form.editor.begin() + start, form.editor.begin() + length, '\0');
            }
        }
        else if (key == '\n') {
            if (form.validEntry()) {
                if (form.editing == 1) {
                    form.selectSsid(form.editor.data());
                }
                else {
                    form.password = form.editor;
                }
                form.clearEditor();
            }
            else {
                m_model.report(form.editing == 1 ? "Enter a network name."
                                                 : "Enter a password of 8 to 63 characters.",
                               Severity::Warning);
            }
        }
        else if (key >= ' ' && key <= '~' && length + 1 < capacity) {
            form.editor[length] = key;
            form.editor[length + 1] = 0;
            if (form.layer == KeyboardLayer::Upper) {
                form.layer = KeyboardLayer::Lower;
            }
        }
        m_pending.changed = true;
    }
    void Presenter::openNetworkEditor(Action a)
    {
        auto& form{ m_model.network };
        releaseHeld();
        form.clearEditor();
        form.editing = a == NetworkSSID ? 1 : 2;
        const auto status{ m_model.backend ? m_model.backend->networkStatus() : NetworkStatus{} };
        if (a == NetworkSSID) {
            const auto ssid{ form.selectedSsid(status) };
            std::ranges::copy(ssid, form.editor.begin());
        }
        else {
            if (!form.ssid[0]) {
                form.selectSsid(status.ssid.data());
            }
            form.editor = form.password;
        }
        if (++m_model.editor_revision == 0) {
            ++m_model.editor_revision;
        }
        m_pending.changed = true;
    }
    bool Presenter::networkKeyboardAction(Action a)
    {
        auto& form{ m_model.network };
        switch (a) {
            case TextSpace:
                editText(' ');
                return true;
            case TextDelete:
                editText('\b');
                return true;
            case TextApply:
                editText('\n');
                return true;
            case TextCancel:
                editText('\x1b');
                return true;
            case TextShift:
                form.layer = form.layer == KeyboardLayer::Lower ? KeyboardLayer::Upper : KeyboardLayer::Lower;
                m_pending.changed = true;
                return true;
            case TextSymbols:
                form.layer =
                  form.layer == KeyboardLayer::Symbols ? KeyboardLayer::Lower : KeyboardLayer::Symbols;
                m_pending.changed = true;
                return true;
            default:
                return false;
        }
    }
    bool Presenter::networkActions(Action a)
    {
        auto& form{ m_model.network };
        if (a == SettingsNetwork) {
            releaseHeld();
            m_model.settings_tab = 3;
            m_pending.changed = true;
            return true;
        }
        if (a == NetworkSSID || a == NetworkPassword) {
            openNetworkEditor(a);
            return true;
        }
        if (networkKeyboardAction(a)) {
            return true;
        }
        if (!m_model.backend) {
            return false;
        }
        if (a == NetworkScanNext || a == NetworkScanPrevious) {
            const auto status{ m_model.backend->networkStatus() };
            const unsigned page{ form.scanPage(status.scan_count) };
            if (a == NetworkScanNext) {
                form.scan_page = (page + 1) * NETWORKS_PER_PAGE < status.scan_count ? page + 1 : page;
            }
            else {
                form.scan_page = page ? page - 1 : 0;
            }
            m_pending.changed = true;
            return true;
        }
        if (a >= NetworkEntry0 && a <= NetworkEntry2) {
            const auto status{ m_model.backend->networkStatus() };
            const auto index{ (form.scanPage(status.scan_count) * NETWORKS_PER_PAGE) + (a - NetworkEntry0) };
            NetworkEntry entry{};
            if (!status.busy && index < status.scan_count && m_model.backend->networkEntry(index, entry)) {
                form.selectSsid(entry.ssid.data());
            }
            m_pending.changed = true;
            return true;
        }
        return submitNetworkAction(a);
    }
    bool Presenter::submitNetworkAction(Action a)
    {
        auto& form{ m_model.network };
        bool accepted{};
        switch (a) {
            case NetworkConnect: {
                const auto status{ m_model.backend->networkStatus() };
                if (form.canConnect(status)) {
                    accepted =
                      form.usesSavedProfile(status)
                        ? m_model.backend->networkAction(NetworkAction::Connect)
                        : m_model.backend->configureNetwork(form.selectedSsid(status), form.password.data());
                }
                if (accepted) {
                    form.clear();
                }
                break;
            }
            case NetworkDisconnect:
                accepted = m_model.backend->networkAction(NetworkAction::Disconnect);
                break;
            case NetworkForget:
                accepted = m_model.backend->networkAction(NetworkAction::Forget);
                if (accepted) {
                    form.clear();
                }
                break;
            case NetworkScan:
                accepted = m_model.backend->networkAction(NetworkAction::Scan);
                form.scan_page = 0;
                break;
            case RemoteAllow:
                accepted = m_model.backend->networkAction(NetworkAction::AllowRemote);
                break;
            case RemoteRevoke:
                accepted = m_model.backend->networkAction(NetworkAction::RevokeRemote);
                break;
            case ServerStart:
                accepted = m_model.backend->networkAction(NetworkAction::StartServer);
                break;
            case ServerStop:
                accepted = m_model.backend->networkAction(NetworkAction::StopServer);
                break;
            default:
                return false;
        }
        m_model.report(accepted ? "Local network/control request accepted"
                                : "Request rejected: check credentials or wait for network manager",
                       accepted ? Severity::Info : Severity::Warning);
        m_pending.changed = true;
        return true;
    }
}
