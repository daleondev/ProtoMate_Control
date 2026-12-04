#pragma once
#include "ui/app/services/Types.hpp"
#include "util/WifiProfile.hpp"
#include <array>
#include <condition_variable>
#include <cstdint>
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
        static constexpr bool wifiSupported()
        {
#if defined(CORE_CM7)
            return true;
#else
            return false;
#endif
        }
        struct Status
        {
            State state{ State::Starting };
            std::uint32_t address{};
            int result{};
            bool saved{}, busy{};
            std::array<char, services::limits::WIFI_SSID_BYTES + 1> ssid{};
        };
        bool configure(std::string_view ssid, std::string_view password, bool persist);
        bool connect();
        bool disconnect();
        bool forget();
        struct AccessPoint
        {
            std::array<char, services::limits::WIFI_SSID_BYTES + 1> ssid{};
            int signal{};
            unsigned channel{};
        };
        struct Scan
        {
            std::array<AccessPoint, services::limits::WIFI_SCAN_ENTRIES> entries{};
            unsigned count{}, omitted{};
            bool running{};
            int result{};
        };
        bool scan();
        Scan scanStatus() const;
        Status status() const;
        services::NetworkDiagnostics diagnostics() const;
        void failed();
        void run(const std::stop_token& stop);

      private:
        enum class Request : std::uint8_t
        {
            None,
            Connect,
            Disconnect,
            Forget,
            Save,
            Scan
        };
        using Credentials = util::WifiCredentials;
        std::uint64_t m_profileGeneration{};
        bool request(Request value);
        bool load();
        int save(const Credentials& value);
#if defined(CORE_CM7)
        Request waitForRequest(const std::stop_token& stop, bool retry, Credentials& credentials);
        void runConnect(const Credentials& credentials);
        void runDisconnect(Request operation);
        void persist(const Credentials& credentials);
        void runScan(const std::stop_token& stop);
#endif
        mutable std::mutex m_mutex;
        std::condition_variable_any m_changed;
        Credentials m_credentials{};
        Status m_status{};
        Scan m_scan{};
        Request m_request{};
        bool m_persist{};
        bool m_ready{};
    };
}
