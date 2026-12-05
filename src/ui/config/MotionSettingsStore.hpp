#pragma once

#include "MotionProfile.hpp"
#include <expected>
#include <memory>
#include <mutex>

namespace ui::config
{
    // Called after physical flash mounts. Returns zero on success or an errno value.
    [[nodiscard]] int ensure_commissioning_template() noexcept;

#if defined(HAL_PLATFORM_LINUX)
    [[nodiscard]] int install_demo_profile(std::string_view document) noexcept;
#endif

    struct SettingsSnapshot
    {
        std::uint64_t revision{}, hardware{};
        ::motion::trajectory::Capabilities capabilities{};
        std::optional<motion::RobotConfiguration::Purpose> required_purpose;
        std::shared_ptr<const MotionProfile> profile{};
        MotionTuning tuning{};
        std::optional<motion::RobotConfiguration> mechanics{};
        std::string status{};
    };

    using SettingsView = std::shared_ptr<const SettingsSnapshot>;

    class MotionSettingsStore final
    {
      public:
        [[nodiscard]] SettingsView load(const ::motion::trajectory::Capabilities& hardware,
                                        std::optional<motion::RobotConfiguration::Purpose> required_purpose,
                                        const motion::ConfigurationProvider& plant = {});
        [[nodiscard]] SettingsView current() const;
        [[nodiscard]] std::expected<void, std::string> validate(std::uint64_t expected_revision,
                                                                const MotionTuning& tuning) const;
        [[nodiscard]] std::expected<void, std::string> save(std::uint64_t expected_revision,
                                                            const MotionTuning& tuning);

      private:
        void publish(SettingsView settings);
        // FileX transactions take the writer lock. Snapshot readers only take the publication lock.
        std::mutex m_writer;
        mutable std::mutex m_publication;
        SettingsView m_active{};
        std::expected<std::size_t, int> m_profileStamp{}, m_tuningStamp{};
        bool m_primaryValid{};
    };
}
