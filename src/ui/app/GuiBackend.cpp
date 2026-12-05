#include "GuiBackend.hpp"
#include "hal/drivers/factory/rtc.hpp"
#include "ui/config/MotionSettingsStore.hpp"
#include "ui/opcua/Network.hpp"
#include "ui/opcua/Server.hpp"
#include "ui/reports/Archive.hpp"
namespace ui
{
    namespace hmi = gui::hmi;
    namespace
    {
        constexpr auto JOG_INPUT_DEADLINE{ std::chrono::milliseconds{ 200 } };
        constexpr auto INPUT_MAX_AGE{ std::chrono::milliseconds{ 100 } };
    }
    std::optional<hmi::ReportStatus> GuiBackend::reportStatus() const
    {
        const auto* archive{ m_services.reportArchive() };
        if (!archive) {
            return {};
        }
        const auto state{ archive->status() };
        return hmi::ReportStatus{ .level = state.level,
                                  .utc_valid = hal::rtc::snapshot().utc_ms.has_value(),
                                  .saving = state.saving_level,
                                  .pending = state.pending,
                                  .dropped = state.dropped,
                                  .last_id = state.last_id,
                                  .error = state.last_error,
                                  .crash_io_unavailable = state.m4_crash_armed == false,
                                  .crash_ui_unavailable = state.m7_crash_armed == false };
    }
    bool GuiBackend::saveReportLevel(pnm::log::Level level)
    {
        auto* archive{ m_services.reportArchive() };
        return archive && archive->requestLevel(level);
    }
    void GuiBackend::connection(icc::ConnectionStatus state, const char* detail)
    {
        m_services.connection(state, detail);
        if (state.state == icc::ConnectionState::Failed ||
            state.reason == icc::ConnectionReason::PeerStopped) {
            release();
        }
    }
    void GuiBackend::read(hmi::Snapshot& result)
    {
        m_services.read(result);
        if (const auto next{ m_services.nextOutcome(m_outcomeSequence, 0) }) {
            m_outcomeSequence = next->sequence;
            result.outcome = *next;
        }
    }
    hmi::Outcome GuiBackend::submit(const hmi::Command& command)
    {
        if (command.kind == hmi::Kind::Disable || command.kind == hmi::Kind::Stop ||
            command.kind == hmi::Kind::Abort) {
            release();
        }
        return m_services.submit(command);
    }
    unsigned GuiBackend::jobs(unsigned offset, std::span<hmi::Job> output, bool previews, unsigned* total)
    {
        return m_services.jobs(offset, output, previews, total);
    }
    void GuiBackend::diagnostics(unsigned offset, hmi::DiagnosticPage& result)
    {
        m_services.diagnostics(offset, result);
    }
    hmi::Outcome GuiBackend::hold(const hmi::Command& c, hmi::layout::Bounds bounds)
    {
        const auto [x, y, w, h]{ bounds };
        release();
        std::uint64_t gesture{};
        {
            std::scoped_lock lock{ m_mutex };
            m_holding = true;
            gesture = ++m_gesture;
            m_x = x;
            m_y = y;
            m_width = w;
            m_height = h;
            m_inputDeadline = std::chrono::steady_clock::now() + JOG_INPUT_DEADLINE;
        }
        return submitHeld(c, gesture);
    }
    hmi::Outcome GuiBackend::submitHeld(const hmi::Command& c, std::uint64_t gesture)
    {
        auto result{ submit(c) };
        bool abandoned{};
        {
            std::scoped_lock lock{ m_mutex };
            const auto now{ std::chrono::steady_clock::now() };
            abandoned = !m_holding || gesture != m_gesture || now >= m_inputDeadline;
            if (!abandoned && result.accepted) {
                m_holdJob = result.job;
                m_client.superviseJog(result.job);
            }
            else if (gesture == m_gesture) {
                m_holding = false;
            }
        }
        if (abandoned && result.job) {
            m_client.cancelAsync(result.job);
        }
        return result;
    }
    void GuiBackend::input(const hmi::Input& input)
    {
        std::scoped_lock lock{ m_mutex };
        if (!m_holding) {
            return;
        }
        const auto now{ std::chrono::steady_clock::now() };
        const bool stop{ now >= m_inputDeadline || !input.valid || !input.down || input.x < m_x ||
                         input.y < m_y || input.x >= m_x + m_width || input.y >= m_y + m_height ||
                         now - input.sampled > INPUT_MAX_AGE };
        if (stop) {
            m_holding = false;
            const auto job{ m_holdJob };
            m_holdJob = 0;
            ++m_gesture;
            m_client.releaseJogInput();
            if (job) {
                m_client.cancelAsync(job);
            }
        }
        else {
            m_inputDeadline = now + JOG_INPUT_DEADLINE;
            if (m_holdJob) {
                m_client.renewJogInput(m_holdJob);
            }
        }
    }
    void GuiBackend::release()
    {
        {
            std::scoped_lock lock{ m_mutex };
            m_holding = false;
            const auto job{ m_holdJob };
            m_holdJob = 0;
            ++m_gesture;
            m_client.releaseJogInput();
            if (job) {
                m_client.cancelAsync(job);
            }
        }
    }
}

namespace ui
{
    namespace
    {
        using namespace pnm::units;
        using namespace pnm::units::literals;

        hmi::MotionValues display_values(const config::MotionTuning& tuning)
        {
            hmi::MotionValues result{};
            for (std::size_t i{}; i < tuning.reference.size(); ++i) {
                const auto& reference{ tuning.reference[i] };
                result.reference[i] = { .seek_rpm = reference.seek.get<AngularVelocityUnits::rpm>(),
                                        .latch_rpm = reference.latch.get<AngularVelocityUnits::rpm>(),
                                        .timeout_s = reference.timeout.get() };
                result.rotary_steps_deg[i] = tuning.rotary_steps[i].get<AngleUnits::deg>();
                result.linear_steps_mm[i] = tuning.linear_steps[i].get<DistanceUnits::mm>();
            }
            result.return_speed = { tuning.return_speed.shoulder.get<AngularVelocityUnits::deg_s>(),
                                    tuning.return_speed.elbow.get<AngularVelocityUnits::deg_s>(),
                                    tuning.return_speed.z.get<VelocityUnits::mm_s>() };
            result.feed_mm_s = tuning.feed.get<VelocityUnits::mm_s>();
            return result;
        }

        // Preserve the exact commissioned values for fields the operator did not edit.
        config::MotionTuning apply_edits(config::MotionTuning tuning, const hmi::MotionValues& draft)
        {
            const auto prior{ display_values(tuning) };
            const auto edit{ [](auto& value, double next, double old, auto unit) {
                if (next != old) {
                    value = next * unit;
                }
            } };
            for (std::size_t i{}; i < tuning.reference.size(); ++i) {
                auto& reference{ tuning.reference[i] };
                edit(reference.seek, draft.reference[i].seek_rpm, prior.reference[i].seek_rpm, 1_rpm);
                edit(reference.latch, draft.reference[i].latch_rpm, prior.reference[i].latch_rpm, 1_rpm);
                edit(reference.timeout, draft.reference[i].timeout_s, prior.reference[i].timeout_s, 1_s);
                edit(tuning.rotary_steps[i], draft.rotary_steps_deg[i], prior.rotary_steps_deg[i], 1_deg);
                edit(tuning.linear_steps[i], draft.linear_steps_mm[i], prior.linear_steps_mm[i], 1_mm);
            }
            edit(tuning.return_speed.shoulder, draft.return_speed[0], prior.return_speed[0], 1_deg_s);
            edit(tuning.return_speed.elbow, draft.return_speed[1], prior.return_speed[1], 1_deg_s);
            edit(tuning.return_speed.z, draft.return_speed[2], prior.return_speed[2], 1_mm_s);
            edit(tuning.feed, draft.feed_mm_s, prior.feed_mm_s, 1_mm_s);
            return tuning;
        }
    }

    void GuiBackend::readMotionSettings(hmi::MotionSettings& result) const
    {
        const auto snapshot{ m_services.motionSettings() };
        if (!snapshot) {
            if (result.revision) {
                result = {};
            }
            return;
        }
        if (snapshot->revision == result.revision) {
            return;
        }
        result = { .revision = snapshot->revision, .hardware = snapshot->hardware };
        hmi::format(result.status, "{}", snapshot->status);
        if (!snapshot->profile || !snapshot->mechanics) {
            return;
        }
        const auto& profile{ *snapshot->profile };
        hmi::format(result.profile, "{}  ·  Revision {}", profile.id, profile.revision);
        result.available = true;
        result.values = display_values(snapshot->tuning);
        result.max_feed_mm_s = profile.maximum_feed.get<VelocityUnits::mm_s>();
        const motion::RobotModel model{ *snapshot->mechanics,
                                        snapshot->capabilities,
                                        motion::RobotModel::Scope::Axes };
        const auto limits{ model.jointLimits() };
        for (unsigned i{}; i < limits.size(); ++i) {
            result.joint_for_motor[profile.mechanics.motor_for_joint[i]] = i;
            result.max_seek_rpm[i] = profile.maximum_seek[i].get<AngularVelocityUnits::rpm>();
            result.max_return_speed[i] =
              i == 2 ? Velocity::create(limits[i].velocity).get<VelocityUnits::mm_s>()
                     : AngularVelocity::create(limits[i].velocity).get<AngularVelocityUnits::deg_s>();
        }
        const auto travel{ [&](unsigned joint) { return limits[joint].maximum - limits[joint].minimum; } };
        result.max_rotary_step_deg = Angle::create(std::min(travel(0), travel(1))).get<AngleUnits::deg>();
        result.max_linear_step_mm = Distance::create(travel(2)).get<DistanceUnits::mm>();
    }

    hmi::Outcome GuiBackend::saveMotionSettings(std::uint64_t revision, const hmi::MotionValues& draft)
    {
        const auto snapshot{ m_services.motionSettings() };
        if (!snapshot || !snapshot->profile || snapshot->revision != revision) {
            hmi::Outcome outcome{};
            hmi::format(outcome.message, "Active profile changed. Discard the draft to reload.");
            return outcome;
        }
        return m_services.saveMotionSettings(revision, apply_edits(snapshot->tuning, draft));
    }
    gui::hmi::NetworkStatus GuiBackend::networkStatus() const
    {
        if (!m_network || !m_server) {
            return {};
        }
        const auto network{ m_network->status() };
        const auto server{ m_server->status() };
        const auto scan{ m_network->scanStatus() };
        return { .wifi = opcua::Network::wifiSupported(),
                 .connected = network.state == opcua::Network::State::Connected,
                 .busy = network.busy,
                 .saved = network.saved,
                 .server = server.running,
                 .remote = m_services.remotePermission(),
                 .scanning = scan.running,
                 .clients = server.clients,
                 .scan_count = scan.count,
                 .scan_omitted = scan.omitted,
                 .error = network.result,
                 .scan_error = scan.result,
                 .address = network.address,
                 .ssid = network.ssid };
    }
    bool GuiBackend::networkEntry(unsigned offset, gui::hmi::NetworkEntry& out) const
    {
        if (!m_network) {
            return false;
        }
        const auto scan{ m_network->scanStatus() };
        if (offset >= scan.count) {
            return false;
        }
        const auto& row{ scan.entries[offset] };
        out = { .ssid = row.ssid, .signal = row.signal, .channel = row.channel };
        return true;
    }
    bool GuiBackend::configureNetwork(std::string_view ssid, std::string_view password)
    {
        return m_network && m_network->configure(ssid, password, true);
    }
    bool GuiBackend::networkAction(gui::hmi::NetworkAction action)
    {
        using enum gui::hmi::NetworkAction;
        if (!m_network || !m_server) {
            return false;
        }
        switch (action) {
            case Scan:
                return m_network->scan();
            case Connect:
                return m_network->connect();
            case Disconnect:
                return m_network->disconnect();
            case Forget:
                return m_network->forget();
            case StartServer:
                m_server->enabled(true);
                return true;
            case StopServer:
                m_server->enabled(false);
                return true;
            case AllowRemote:
                m_services.remotePermission(true);
                return m_services.remotePermission();
            case RevokeRemote:
                m_services.remotePermission(false);
                return true;
        }
        return false;
    }
}
