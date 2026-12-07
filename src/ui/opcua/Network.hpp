#pragma once
#include "ui/app/services/Types.hpp"
#include "util/WifiProfile.hpp"
#include <array>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <stop_token>
#include <string_view>

namespace ui::opcua
{
    class Network final
    {
      public:
        enum class State : std::uint8_t
        {
            Starting,
            Unavailable,
            Idle,
            Connecting,
            Connected,
            Failed
        };
        struct Status
        {
            State state{ State::Starting };
            std::uint32_t address{};
            int result{}, stations{};
            bool saved{}, busy{}, enabled{};
            std::array<char, services::limits::WIFI_SSID_BYTES + 1> ssid{};
        };
        bool configure(std::string_view ssid, std::string_view password);
        bool enable();
        bool disable();
        bool rotate();
        bool reveal(decltype(util::WifiCredentials::password)& password) const;
        Status status() const;
        services::NetworkDiagnostics diagnostics() const;
        // The server holds the NetX interface until its listener and all sessions have closed.
        bool acquireInterface();
        void releaseInterface();
        void failed();
        void run(const std::stop_token& stop, std::function_ref<void()> revoke);

      private:
        enum class Request : std::uint8_t
        {
            None,
            Enable,
            Disable,
            Configure,
            Rotate
        };
        bool request(Request operation);
        void publishProfile(const util::WifiProfile& profile);
        void restoreProfile();
        void applyRequest(Request operation, std::function_ref<void()> revoke);
        void stopAccessPoint(std::function_ref<void()> revoke);
        void startAccessPoint();
        mutable std::mutex m_mutex;
        std::condition_variable_any m_changed;
        util::WifiProfile m_profile{};
        util::WifiCredentials m_pending{};
        Status m_status{};
        Request m_request{};
        bool m_ready{}, m_attached{}, m_radioStarted{};
    };
}
