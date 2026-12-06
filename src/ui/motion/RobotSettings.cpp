#include "Robot.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace ui::motion
{
    config::SettingsView Robot::motionSettings() const { return m_settings->store.current(); }

    std::optional<config::ReferenceTuning> Robot::motorReference(unsigned motor, const std::stop_token& stop)
    {
        if (!m_client) {
            return std::nullopt;
        }
        const auto settings{ loadSettings(m_client->inspect(stop).capabilities) };
        if (!settings->mechanics) {
            return std::nullopt;
        }
        const auto& mapping{ settings->mechanics->motor_for_joint };
        const auto* const joint{ std::ranges::find(mapping, motor) };
        if (joint == mapping.end()) {
            return std::nullopt;
        }
        return settings->tuning.reference[static_cast<std::size_t>(joint - mapping.begin())];
    }

    config::SettingsView Robot::loadSettings(const ::motion::trajectory::Capabilities& hardware)
    {
#if defined(GIGA_MOTION_API_TEST)
        const auto active{ m_settings->store.load(
          hardware, RobotConfiguration::Purpose::Simulation, electrical_fixture_configuration) };
#elif defined(HAL_PLATFORM_LINUX)
        const auto active{ m_settings->store.load(hardware, std::nullopt) };
#else
        const auto active{ m_settings->store.load(hardware, RobotConfiguration::Purpose::Physical) };
#endif
        // CLI commands can arrive before the first telemetry-driven model refresh.
        // Pin these admissions to the first profile observed for this connection.
        std::scoped_lock lock{ m_mutex };
        for (std::size_t i{}; i < m_arena->pending.size(); ++i) {
            if (m_arena->pending[i].id && !m_settings->pending[i]) {
                m_settings->pending[i] = active;
            }
        }
        for (auto& slot : m_arena->slots) {
            if ((slot.job.state == JobState::Queued || slot.job.state == JobState::Planning) &&
                !slot.settings_revision) {
                slot.settings_revision = active->revision;
            }
        }
        return active;
    }

    void Robot::saveMotionSettings(std::uint64_t revision,
                                   const config::MotionTuning& tuning,
                                   SettingsCompletion complete,
                                   std::uint64_t source)
    {
        std::scoped_lock lock{ m_mutex };
        if (m_stopped) {
            throw std::runtime_error("Settings worker has stopped");
        }
        if (m_settings->save) {
            throw std::runtime_error("A settings save is already queued");
        }
        m_settings->save.emplace(revision, tuning, source, std::move(complete));
        m_changed.notify_one();
    }

    void Robot::processSettingsSave()
    {
        std::optional<SaveRequest> request{};
        {
            std::scoped_lock lock{ m_mutex };
            request = std::exchange(m_settings->save, std::nullopt);
        }
        if (!request) {
            return;
        }
        std::expected<void, std::string> result{};
        try {
            if (request->source && (!m_client || !m_client->remoteAuthorized(request->source))) {
                throw std::runtime_error("Remote control generation expired before saving settings");
            }
            result = m_settings->store.save(request->revision, request->tuning);
            if (result) {
                const auto active{ motionSettings() };
                std::scoped_lock lock{ m_mutex };
                if (m_connected && active && active->mechanics) {
                    m_presentationModel.emplace(*active->mechanics, active->capabilities);
                }
                for (auto& slot : m_arena->slots) {
                    if (slot.job.model == Model::Physical && slot.job.id && active &&
                        slot.settings_revision != active->revision &&
                        (slot.job.state == JobState::Preview || slot.job.state == JobState::Queued)) {
                        slot.job.state = JobState::Rejected;
                        slot.job.error = RobotError::Configuration;
                    }
                }
            }
        } catch (const std::exception& e) {
            result = std::unexpected(e.what());
        }
        if (request->complete) {
            request->complete(result);
        }
    }
}
