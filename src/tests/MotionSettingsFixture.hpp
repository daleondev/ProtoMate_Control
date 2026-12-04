#pragma once

#include "ui/config/MotionSettingsStore.hpp"
#include <numbers>

namespace motion_settings_fixture
{
    inline ::motion::trajectory::Capabilities hardware()
    {
        ::motion::trajectory::Capabilities config;
        config.step_radians.fill(std::numbers::pi / 1600);
        config.reference_steps.fill(1200);
        config.limits.fill({ -1e8, 1e8, 99999, 1e6, 1e6, 1e7 });
        config.coordinated_execution = true;
        config.hardware_fingerprint = ::motion::trajectory::fingerprint(config);
        return config;
    }

    inline std::optional<ui::motion::RobotConfiguration> plant(const ::motion::trajectory::Capabilities& hw)
    {
        using namespace pnm::units::literals;
        auto model{ ui::motion::simulation_configuration(hw) };
        model.neutral_position = ui::motion::JointPosition{ 0_deg, 80_deg, 30_mm };
        return model;
    }

    inline ui::config::SettingsView load(ui::config::MotionSettingsStore& store)
    {
        return store.load(hardware(), ui::motion::RobotConfiguration::Purpose::Simulation, plant);
    }
    inline std::string simulator_file()
    {
        static constexpr unsigned char CONTENT[]{
#embed "../../docs/robot/profiles/simulator.toml"
        };
        return { reinterpret_cast<const char*>(CONTENT), sizeof(CONTENT) };
    }
    inline ::motion::trajectory::Capabilities simulator_hardware()
    {
        namespace tr = ::motion::trajectory;
        using namespace pnm::units::literals;
        tr::Capabilities hw;
        hw.reference_forward_mask = 4;
        hw.coordinated_execution = true;
        for (std::size_t m{}; m < hw.limits.size(); ++m) {
            hw.step_radians[m] = (1.8_deg).get() / ::motion::operating::MICROSTEPS[m];
            hw.reference_steps[m] = (135_deg).get() / hw.step_radians[m];
            hw.limits[m] = {
                -tr::MAX_POSITION, tr::MAX_POSITION, ::motion::operating::STEP_RATE, 1e8, 1e8, 1e10
            };
        }
        hw.hardware_fingerprint = tr::fingerprint(hw);
        return hw;
    }
}
