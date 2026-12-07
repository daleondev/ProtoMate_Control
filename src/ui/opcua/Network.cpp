#include "Network.hpp"
#include "ui/app/services/Text.hpp"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <fstream>
#include <limits>
#include <random>
#include <utility>
#if defined(CORE_CM7)
#include "network/Memory.h"
#include "network/Wifi.h"
#endif

namespace ui::opcua
{
    namespace
    {
        using util::erase_credentials;
        using util::WifiProfile;
        constexpr std::array SLOTS{ "/flash/hotspot0.cfg", "/flash/hotspot1.cfg" };

        int read_profile(const char* path, WifiProfile& profile)
        {
            std::ifstream file{};
            file.rdbuf()->pubsetbuf(nullptr, 0);
            errno = 0;
            file.open(path, std::ios::binary);
            if (!file) {
                return errno ? errno : EIO;
            }
            WifiProfile::Record record{};
            // The stream accesses the unsigned-byte record through its character representation.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            file.read(reinterpret_cast<char*>(record.data()), record.size());
            const bool exact{ file && file.peek() == std::char_traits<char>::eof() };
            const bool valid{ exact && WifiProfile::decode(record, profile) };
            erase_credentials(record.data(), record.size());
            if (file.bad()) {
                return EIO;
            }
            return valid ? 0 : EINVAL;
        }

        int load_profile(WifiProfile& latest)
        {
            if constexpr (!PROTOMATE_NETWORK_STORAGE) {
                return ENODEV;
            }
            std::size_t missing{};
            for (const auto* path : SLOTS) {
                WifiProfile candidate{};
                const auto error{ read_profile(path, candidate) };
                if (!error && candidate.generation > latest.generation) {
                    latest = candidate;
                }
                erase_credentials(&candidate, sizeof(candidate));
                if (error == ENOENT) {
                    ++missing;
                }
                else if (error && error != EINVAL) {
                    return error;
                }
            }
            if (latest.generation) {
                return 0;
            }
            return missing == SLOTS.size() ? ENOENT : EINVAL;
        }

        int save_profile(WifiProfile& profile)
        {
            if constexpr (!PROTOMATE_NETWORK_STORAGE) {
                return ENODEV;
            }
            if (profile.generation == std::numeric_limits<std::uint64_t>::max()) {
                return EOVERFLOW;
            }
            ++profile.generation;
            const auto* path{ SLOTS[profile.generation % SLOTS.size()] };
            std::ofstream file{};
            file.rdbuf()->pubsetbuf(nullptr, 0);
            file.open(path, std::ios::binary | std::ios::trunc);
            if (!file) {
                return errno ? errno : EIO;
            }
            auto record{ profile.encode() };
            // The output stream writes the exact record bytes used by the CRC.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            file.write(reinterpret_cast<const char*>(record.data()), record.size());
            erase_credentials(record.data(), record.size());
            file.close();
            if (!file) {
                return errno ? errno : EIO;
            }
            WifiProfile verified{};
            const auto error{ read_profile(path, verified) };
            const bool same{ !error && verified.generation == profile.generation &&
                             verified.enabled == profile.enabled &&
                             verified.credentials.ssid == profile.credentials.ssid &&
                             verified.credentials.password == profile.credentials.password };
            erase_credentials(&verified, sizeof(verified));
            return same ? 0 : EIO;
        }

        int generate_password(util::WifiCredentials& credentials)
        {
            constexpr std::string_view alphabet{ "ABCDEFGHJKLMNPQRSTUVWXYZ23456789" };
            constexpr unsigned bits_per_character{ 5 };
            static_assert(alphabet.size() == (1U << bits_per_character));
            try {
                std::random_device entropy{};
                std::uniform_int_distribution<unsigned> index{ 0, alphabet.size() - 1 };
                credentials.password.fill(0);
                for (auto& ch : std::span{ credentials.password }.first<16>()) {
                    ch = alphabet[index(entropy)];
                }
                return 0;
            } catch (...) {
                erase_credentials(credentials.password.data(), credentials.password.size());
                return EIO;
            }
        }

        void default_name(util::WifiCredentials& credentials)
        {
#if defined(CORE_CM7)
            services::format(credentials.ssid, "ProtoMate-{:08X}", wifi_board_id());
#else
            std::ranges::copy("ProtoMate-Simulator", credentials.ssid.begin());
#endif
        }
    }
    Network::Status Network::status() const
    {
        std::scoped_lock lock{ m_mutex };
        return m_status;
    }
    services::NetworkDiagnostics Network::diagnostics() const
    {
        std::scoped_lock lock{ m_mutex };
        const auto& value{ m_status };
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
    bool Network::request(Request operation)
    {
        std::scoped_lock lock{ m_mutex };
        if (!m_ready || m_status.busy || (!m_status.saved && operation != Request::Rotate)) {
            return false;
        }
        m_request = operation;
        m_status.busy = true;
        m_changed.notify_all();
        return true;
    }

    bool Network::enable() { return request(Request::Enable); }
    bool Network::disable() { return request(Request::Disable); }
    bool Network::rotate() { return request(Request::Rotate); }

    bool Network::configure(std::string_view ssid, std::string_view password)
    {
        std::scoped_lock lock{ m_mutex };
        if (!m_ready || m_status.busy || !m_status.saved) {
            return false;
        }
        if (password.empty()) {
            password = m_profile.credentials.password.data();
        }
        if (!util::WifiCredentials::valid(ssid, password)) {
            return false;
        }
        m_pending = {};
        std::ranges::copy(ssid, m_pending.ssid.begin());
        std::ranges::copy(password, m_pending.password.begin());
        m_request = Request::Configure;
        m_status.busy = true;
        m_changed.notify_all();
        return true;
    }

    bool Network::reveal(decltype(util::WifiCredentials::password)& password) const
    {
        std::scoped_lock lock{ m_mutex };
        if (!m_status.saved || m_status.busy) {
            return false;
        }
        password = m_profile.credentials.password;
        return true;
    }

    bool Network::acquireInterface()
    {
        std::scoped_lock lock{ m_mutex };
        if (m_status.state != State::Connected) {
            return false;
        }
        m_attached = true;
        return true;
    }

    void Network::releaseInterface()
    {
        std::scoped_lock lock{ m_mutex };
        if (std::exchange(m_attached, false)) {
            m_changed.notify_all();
        }
    }

    void Network::failed()
    {
        std::scoped_lock lock{ m_mutex };
        m_status.state = State::Failed;
        m_status.result = -EIO;
        m_status.address = 0;
        m_status.busy = false;
        m_ready = false;
    }

    void Network::stopAccessPoint(std::function_ref<void()> revoke)
    {
        std::unique_lock lock{ m_mutex };
        m_status.state = State::Idle;
        m_status.address = 0;
        m_status.stations = 0;
        lock.unlock();
        revoke();
        lock.lock();
        m_changed.wait(lock, [this] { return !m_attached; });
        lock.unlock();
#if defined(CORE_CM7)
        if (m_radioStarted) {
            const int result{ wifi_stop_ap() };
            if (result) {
                lock.lock();
                m_status.result = result;
                m_status.state = State::Failed;
                return;
            }
        }
#endif
        m_radioStarted = false;
    }

    void Network::startAccessPoint()
    {
        {
            std::scoped_lock lock{ m_mutex };
            m_status.state = State::Connecting;
        }
#if defined(CORE_CM7)
        const int error{ wifi_start_ap(m_profile.credentials.ssid.data(),
                                       m_profile.credentials.password.data()) };
        constexpr std::uint32_t address{ 0xc0a80401U };
#else
        constexpr int error{};
        constexpr std::uint32_t address{ 0x7f000001U };
#endif
        m_radioStarted = !error;
        std::scoped_lock lock{ m_mutex };
        m_status.state = error ? State::Failed : State::Connected;
        m_status.result = error;
        m_status.address = error ? 0 : address;
    }

    void Network::publishProfile(const WifiProfile& profile)
    {
        std::scoped_lock lock{ m_mutex };
        m_profile = profile;
        m_status.saved = true;
        m_status.ssid = profile.credentials.ssid;
        m_status.enabled = profile.enabled;
        m_status.result = 0;
    }

    void Network::restoreProfile()
    {
        WifiProfile candidate{};
        int error{ load_profile(candidate) };
        if (error == ENOENT) {
            default_name(candidate.credentials);
            error = generate_password(candidate.credentials);
            if (!error) {
                error = save_profile(candidate);
            }
        }
        if (!error) {
            publishProfile(candidate);
            if (candidate.enabled) {
                startAccessPoint();
            }
            else {
                std::scoped_lock lock{ m_mutex };
                m_status.state = State::Idle;
            }
        }
        else {
            failed();
            std::scoped_lock lock{ m_mutex };
            m_status.result = -error;
        }
        erase_credentials(&candidate, sizeof(candidate));
    }

    void Network::applyRequest(Request operation, std::function_ref<void()> revoke)
    {
        std::unique_lock lock{ m_mutex };
        auto candidate{ m_profile };
        if (operation == Request::Configure) {
            candidate.credentials = m_pending;
            erase_credentials(&m_pending, sizeof(m_pending));
        }
        const bool saved{ m_status.saved };
        const bool failed_stop{ m_radioStarted && m_status.state == State::Failed };
        lock.unlock();
        int error{};
        if (operation == Request::Rotate) {
            if (!saved) {
                candidate = {};
                default_name(candidate.credentials);
            }
            error = generate_password(candidate.credentials);
        }
        if (operation == Request::Enable || operation == Request::Disable) {
            candidate.enabled = operation == Request::Enable;
        }
        const bool changed{ !saved || candidate.enabled != m_profile.enabled ||
                            candidate.credentials.ssid != m_profile.credentials.ssid ||
                            candidate.credentials.password != m_profile.credentials.password };
        if (!error && changed) {
            error = save_profile(candidate);
        }
        if (!error) {
            publishProfile(candidate);
            if (changed || failed_stop || (m_radioStarted && !candidate.enabled)) {
                stopAccessPoint(revoke);
            }
            if (candidate.enabled && !m_radioStarted) {
                startAccessPoint();
            }
        }
        erase_credentials(&candidate, sizeof(candidate));
        lock.lock();
        if (error) {
            m_status.result = -error;
        }
        m_status.busy = false;
    }

    void Network::run(const std::stop_token& stop, std::function_ref<void()> revoke)
    {
#if defined(CORE_CM7)
        if (const auto result{ wifi_initialize() }) {
            failed();
            std::scoped_lock lock{ m_mutex };
            m_status.result = result;
            return;
        }
#endif
        restoreProfile();
        std::unique_lock lock{ m_mutex };
        m_ready = true;
        while (!stop.stop_requested()) {
            m_changed.wait_for(
              lock, stop, std::chrono::seconds{ 1 }, [this] { return m_request != Request::None; });
            if (stop.stop_requested()) {
                break;
            }
            const auto operation{ std::exchange(m_request, Request::None) };
            if (operation == Request::None) {
#if defined(CORE_CM7)
                if (m_status.state == State::Connected) {
                    lock.unlock();
                    if (!wifi_ip()) {
                        stopAccessPoint(revoke);
                        lock.lock();
                        m_status.state = State::Failed;
                        m_status.result = -ENETDOWN;
                        continue;
                    }
                    const auto stations{ wifi_ap_clients() };
                    lock.lock();
                    m_status.stations = stations;
                }
#endif
                continue;
            }
            lock.unlock();
            applyRequest(operation, revoke);
            lock.lock();
        }
        m_ready = false;
        lock.unlock();
        stopAccessPoint(revoke);
    }
}
