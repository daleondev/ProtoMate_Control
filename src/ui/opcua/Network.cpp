#include "Network.hpp"
#include "runtime/filesystem.hpp"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <fstream>
#include <limits>
#include <ranges>
#include <thread>
#include <utility>
#if defined(CORE_CM7)
#include "network/Memory.h"
#include "network/Wifi.h"
#endif

namespace ui::opcua
{
    namespace
    {
        constexpr const char* PROFILE{ "/flash/network.cfg" };
        constexpr std::array<const char*, 2> PROFILE_SLOTS{ "/flash/network0.cfg", "/flash/network1.cfg" };
        using util::erase_credentials;
#if defined(CORE_CM7)
        constexpr auto REQUEST_INTERVAL{ std::chrono::milliseconds{ 100 } };
        constexpr auto SCAN_INTERVAL{ std::chrono::milliseconds{ 20 } };
        constexpr auto SCAN_TIMEOUT{ std::chrono::seconds{ 10 } };
        constexpr auto RETRY_INTERVAL{ std::chrono::seconds{ 5 } };
#endif
        constexpr unsigned BITS_PER_BYTE{ std::numeric_limits<unsigned char>::digits };
        constexpr std::size_t SSID_OFFSET{ sizeof(std::uint32_t) };
        constexpr std::size_t PASSWORD_OFFSET{ SSID_OFFSET + services::limits::WIFI_SSID_BYTES + 1 };
        constexpr std::size_t CRC_OFFSET{ PASSWORD_OFFSET + services::limits::WIFI_PASSWORD_MAX_BYTES + 1 };
        using LegacyRecord = std::array<unsigned char, CRC_OFFSET + sizeof(std::uint32_t)>;

        int remove_profile(const char* path)
        {
            if constexpr (PROTOMATE_NETWORK_STORAGE) {
                // A credential file can be replaced from the shell. Preserve directories atomically.
                return runtime::filesystem::remove_file(path);
            }
            return ENODEV;
        }

        bool read_record(const char* path, std::span<unsigned char> record)
        {
            std::ifstream file{};
            // Each fixed-size credential record fits in one read. Keep it out of an extra stream buffer.
            file.rdbuf()->pubsetbuf(nullptr, 0);
            file.open(path, std::ios::binary);
            // The stream's byte interface takes char; the record format uses unsigned bytes.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            file.read(reinterpret_cast<char*>(record.data()), static_cast<std::streamsize>(record.size()));
            const bool exact{ file && file.peek() == std::char_traits<char>::eof() && file.eof() &&
                              !file.bad() };
            file.close();
            return exact && !file.fail();
        }

        bool read_profile(const char* path, util::WifiProfile& result)
        {
            util::WifiProfile::Record record{};
            const bool valid{ read_record(path, record) && util::WifiProfile::decode(record, result) };
            erase_credentials(record.data(), record.size());
            return valid;
        }

        bool read_legacy_profile(util::WifiCredentials& credentials)
        {
            LegacyRecord record{};
            std::uint32_t expected{};
            const bool read{ read_record(PROFILE, record) };
            for (std::size_t i{}; i < sizeof(expected); ++i) {
                expected |= static_cast<std::uint32_t>(record[CRC_OFFSET + i]) << (i * BITS_PER_BYTE);
            }
            constexpr std::uint32_t fnv_offset{ 2166136261U };
            constexpr std::uint32_t fnv_prime{ 16777619U };
            auto checksum{ fnv_offset };
            for (auto byte : std::span{ record }.first(CRC_OFFSET)) {
                checksum = (checksum ^ byte) * fnv_prime;
            }
            bool valid{ read && record[0] == 1 && !record[1] && !record[2] && !record[3] &&
                        !record[PASSWORD_OFFSET - 1] && !record[CRC_OFFSET - 1] && checksum == expected };
            if (valid) {
                util::WifiCredentials candidate{};
                std::copy_n(record.begin() + SSID_OFFSET, candidate.ssid.size(), candidate.ssid.begin());
                std::copy_n(
                  record.begin() + PASSWORD_OFFSET, candidate.password.size(), candidate.password.begin());
                const std::string_view ssid{ candidate.ssid.data() };
                const std::string_view password{ candidate.password.data() };
                valid = util::WifiCredentials::valid(ssid, password);
                if (valid) {
                    credentials = {};
                    std::ranges::copy(ssid, credentials.ssid.begin());
                    std::ranges::copy(password, credentials.password.begin());
                }
                erase_credentials(&candidate, sizeof(candidate));
            }
            erase_credentials(record.data(), record.size());
            return valid;
        }

        int write_record(const char* slot, std::span<const unsigned char> record)
        {
            std::ofstream file{};
            file.rdbuf()->pubsetbuf(nullptr, 0);
            file.open(slot, std::ios::binary | std::ios::trunc);
            if (!file) {
                return errno ? -errno : -EIO;
            }
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            if (!file.write(reinterpret_cast<const char*>(record.data()),
                            static_cast<std::streamsize>(record.size()))) {
                return errno ? -errno : -EIO;
            }
            // Closing a writable FileX stream flushes the medium before publishing the new generation.
            file.close();
            return file ? 0 : (errno ? -errno : -EIO);
        }
    }
    Network::Status Network::status() const
    {
        std::scoped_lock lock{ m_mutex };
        return m_status;
    }
    services::NetworkDiagnostics Network::diagnostics() const
    {
        const auto value{ status() };
        services::NetworkDiagnostics out{ .connected = value.state == State::Connected,
                                          .busy = value.busy,
                                          .saved = value.saved,
                                          .state = static_cast<std::uint32_t>(value.state),
                                          .address = value.address,
                                          .error = value.result };
#if defined(CORE_CM7)
        out.wifi = true;
        const auto memory{ network_memory_stats() };
        out.capacity = memory.capacity;
        out.used = memory.used;
        out.peak = memory.peak;
        out.failures = memory.failures;
        if (value.state == State::Connected) {
            if (auto* pool{ wifi_packet_pool() }) {
                ULONG total{};
                ULONG available{};
                ULONG empty{};
                ULONG suspensions{};
                ULONG invalid{};
                if (nx_packet_pool_info_get(pool, &total, &available, &empty, &suspensions, &invalid) ==
                    NX_SUCCESS) {
                    out.packets = total;
                    out.available_packets = available;
                    out.empty_packet_requests = empty;
                    out.packet_suspensions = suspensions;
                    out.invalid_packet_releases = invalid;
                }
            }
            if (auto* pool{ wifi_receive_pool() }) {
                ULONG total{};
                ULONG available{};
                ULONG empty{};
                ULONG suspensions{};
                ULONG invalid{};
                if (nx_packet_pool_info_get(pool, &total, &available, &empty, &suspensions, &invalid) ==
                    NX_SUCCESS) {
                    out.receive_packets = total;
                    out.receive_available = available;
                    out.receive_empty_requests = empty;
                }
            }
        }
#endif
        return out;
    }
    void Network::failed()
    {
        std::scoped_lock lock{ m_mutex };
        m_ready = false;
        m_status.busy = false;
        m_status.address = 0;
        m_status.state = State::Failed;
        m_status.result = -1;
    }
    bool Network::configure(std::string_view ssid, std::string_view password, bool persist)
    {
        if (!Credentials::valid(ssid, password)) {
            return false;
        }
        std::scoped_lock lock{ m_mutex };
        if (!m_ready || m_status.busy || m_request != Request::None) {
            return false;
        }
        if (ssid != m_credentials.ssid.data() || password != m_credentials.password.data()) {
            m_status.saved = false;
        }
        erase_credentials(&m_credentials, sizeof(m_credentials));
        std::ranges::copy(ssid, m_credentials.ssid.begin());
        std::ranges::copy(password, m_credentials.password.begin());
        m_persist = persist;
        m_request = Request::Connect;
        m_changed.notify_all();
        return true;
    }
    bool Network::request(Request value)
    {
        std::scoped_lock lock{ m_mutex };
        if (!m_ready || m_status.busy || m_request != Request::None ||
            (value == Request::Connect && !m_credentials.ssid.front())) {
            return false;
        }
        m_request = value;
        m_changed.notify_all();
        return true;
    }
    bool Network::connect() { return request(Request::Connect); }
    bool Network::disconnect() { return request(Request::Disconnect); }
    bool Network::forget() { return request(Request::Forget); }
    bool Network::scan() { return request(Request::Scan); }
    Network::Scan Network::scanStatus() const
    {
        std::scoped_lock lock{ m_mutex };
        return m_scan;
    }
    bool Network::load()
    {
        if constexpr (!PROTOMATE_NETWORK_STORAGE) {
            return false;
        }
        util::WifiProfile latest{};
        for (const auto* path : PROFILE_SLOTS) {
            util::WifiProfile candidate{};
            if (read_profile(path, candidate) && candidate.generation > latest.generation) {
                latest = candidate;
            }
            erase_credentials(&candidate, sizeof(candidate));
        }
        if (latest.generation) {
            m_credentials = latest.credentials;
            m_profileGeneration = latest.generation;
            erase_credentials(&latest, sizeof(latest));
            return true;
        }
        return read_legacy_profile(m_credentials);
    }

    int Network::save(const Credentials& value)
    {
        if constexpr (!PROTOMATE_NETWORK_STORAGE) {
            return -ENODEV;
        }
        if (m_profileGeneration == std::numeric_limits<std::uint64_t>::max()) {
            return -EOVERFLOW;
        }
        util::WifiProfile profile{ .credentials = value, .generation = m_profileGeneration + 1 };
        auto record{ profile.encode() };
        // Replace the older slot so the previous generation survives a partial write.
        const auto result{ write_record(PROFILE_SLOTS[profile.generation % PROFILE_SLOTS.size()], record) };
        if (!result) {
            m_profileGeneration = profile.generation;
            static_cast<void>(remove_profile(PROFILE));
        }
        erase_credentials(&profile, sizeof(profile));
        erase_credentials(record.data(), record.size());
        return result;
    }

#if defined(CORE_CM7)
    void Network::runScan(const std::stop_token& stop)
    {
        {
            std::scoped_lock lock{ m_mutex };
            m_scan = {};
            m_scan.running = true;
        }
        int result{ wifi_scan_start() };
        WifiScan scan{};
        const auto deadline{ std::chrono::steady_clock::now() + SCAN_TIMEOUT };
        while (!result) {
            wifi_scan_snapshot(&scan);
            if (!scan.running) {
                break;
            }
            if (stop.stop_requested() || std::chrono::steady_clock::now() >= deadline) {
                static_cast<void>(wifi_scan_stop());
                result = stop.stop_requested() ? -ECANCELED : -ETIMEDOUT;
                break;
            }
            std::this_thread::sleep_for(SCAN_INTERVAL);
        }
        {
            std::scoped_lock lock{ m_mutex };
            m_scan.count = std::min<unsigned>(scan.count, m_scan.entries.size());
            m_scan.omitted = scan.omitted;
            m_scan.running = false;
            m_scan.result = result;
            for (unsigned i{}; i < m_scan.count; ++i) {
                std::ranges::copy(scan.entries[i].ssid, m_scan.entries[i].ssid.begin());
                m_scan.entries[i].signal = scan.entries[i].rssi;
                m_scan.entries[i].channel = scan.entries[i].channel;
            }
        }
    }

    Network::Request Network::waitForRequest(const std::stop_token& stop,
                                             bool retry,
                                             Credentials& credentials)
    {
        std::unique_lock lock{ m_mutex };
        m_changed.wait_for(lock, stop, REQUEST_INTERVAL, [this] { return m_request != Request::None; });
        if (stop.stop_requested()) {
            return Request::None;
        }
        auto operation{ std::exchange(m_request, Request::None) };
        const bool connected{ wifi_connected() != 0 };
        if (m_status.state == State::Connected && !connected) {
            m_status.state = State::Idle;
            m_status.address = 0;
        }
        if (operation == Request::None && retry) {
            if (!connected) {
                operation = Request::Connect;
            }
            else if (m_persist) {
                operation = Request::Save;
            }
        }
        if (operation != Request::None) {
            m_status.busy = true;
        }
        if (operation == Request::Connect || operation == Request::Save) {
            credentials = m_credentials;
        }
        if (operation == Request::Connect) {
            m_status.state = State::Connecting;
            m_status.address = 0;
            m_status.ssid = credentials.ssid;
        }
        return operation;
    }

    void Network::persist(const Credentials& credentials)
    {
        const auto result{ save(credentials) };
        std::scoped_lock lock{ m_mutex };
        m_status.result = result;
        if (!result) {
            m_persist = false;
            m_status.saved = true;
        }
    }

    void Network::runConnect(const Credentials& credentials)
    {
        if (wifi_connected()) {
            static_cast<void>(wifi_disconnect());
        }
        const int result{ wifi_join(credentials.ssid.data(), credentials.password.data()) };
        bool save_profile{};
        {
            std::scoped_lock lock{ m_mutex };
            m_status.result = result;
            m_status.state = result ? State::Failed : State::Connected;
            if (!result) {
                ULONG address{};
                ULONG mask{};
                if (nx_ip_address_get(wifi_ip(), &address, &mask) == NX_SUCCESS) {
                    m_status.address = address;
                }
                save_profile = m_persist;
            }
        }
        if (save_profile) {
            persist(credentials);
        }
    }

    void Network::runDisconnect(Request operation)
    {
        int result{ wifi_connected() ? wifi_disconnect() : 0 };
        if (operation == Request::Forget) {
            const auto remove{ [&](const char* path) {
                if (const int error{ remove_profile(path) }; error && error != ENOENT) {
                    result = -error;
                }
            } };
            remove(PROFILE);
            for (const auto* path : PROFILE_SLOTS) {
                remove(path);
            }
            wifi_forget_credentials();
        }
        std::scoped_lock lock{ m_mutex };
        m_status.result = result;
        m_status.state = result ? State::Failed : State::Idle;
        m_status.address = 0;
        if (operation == Request::Forget) {
            erase_credentials(&m_credentials, sizeof(m_credentials));
            m_persist = false;
            m_profileGeneration = 0;
            m_status.saved = result && load();
            m_status.ssid = m_credentials.ssid;
        }
    }
#endif

    void Network::run(const std::stop_token& stop)
    {
#if defined(CORE_CM7)
        const int initialized{ wifi_initialize() };
        {
            std::scoped_lock lock{ m_mutex };
            m_status.state = initialized ? State::Failed : State::Idle;
            m_status.result = initialized;
            m_ready = initialized == 0;
            if (!initialized && load()) {
                m_status.saved = true;
                m_request = Request::Connect;
            }
        }
        if (initialized) {
            return;
        }
        bool reconnect{};
        auto next_retry{ std::chrono::steady_clock::now() };
        while (!stop.stop_requested()) {
            Credentials credentials{};
            const auto operation{ waitForRequest(
              stop, reconnect && std::chrono::steady_clock::now() >= next_retry, credentials) };
            switch (operation) {
                case Request::None:
                    continue;
                case Request::Scan:
                    runScan(stop);
                    break;
                case Request::Connect:
                    runConnect(credentials);
                    reconnect = true;
                    next_retry = std::chrono::steady_clock::now() + RETRY_INTERVAL;
                    break;
                case Request::Save:
                    persist(credentials);
                    next_retry = std::chrono::steady_clock::now() + RETRY_INTERVAL;
                    break;
                case Request::Disconnect:
                case Request::Forget:
                    reconnect = false;
                    runDisconnect(operation);
                    break;
            }
            erase_credentials(&credentials, sizeof(credentials));
            std::scoped_lock lock{ m_mutex };
            m_status.busy = false;
        }
        static_cast<void>(wifi_disconnect());
#else
        std::unique_lock lock{ m_mutex };
        m_status.state = State::Connected;
        constexpr std::uint32_t loopback_address{ 0x7F000001U };
        m_status.address = loopback_address;
        m_changed.wait(lock, stop, [] { return false; });
#endif
    }
}
