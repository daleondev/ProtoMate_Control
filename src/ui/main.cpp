#include "app/Application.hpp"
#include "common/icc/transport/InterCoreTransport.hpp"
#include "config/MotionSettingsStore.hpp"
#include "hal/core/core.hpp"
#if defined(HAL_PLATFORM_LINUX)
#include "simulation/ControllerLink.hpp"
#endif

#include <cerrno>
#include <cstdio>
#include <memory>

int main()
{
#if defined(HAL_PLATFORM_LINUX)
    simulation::ControllerLink simulator{};
    const int error{ simulation::prepare_commissioning() };
#else
    const int error{ ui::config::ensure_commissioning_template() };
#endif
    if (error != 0) {
        errno = error;
        std::perror("Unable to install /flash/robot.toml commissioning template");
    }
    // Each firmware constructs only its own application, inside its own runtime.
    icc::InterCoreTransport transport{ hal::core::create_intercore_channel() };
    auto application{ std::make_unique<ui::Application>(transport) };
    application->start();
    application->join();
#if defined(HAL_PLATFORM_LINUX)
    return app::exit_status({ application->state(), application->systemState().combined },
                            application->connectionStatus().state == icc::ConnectionState::Failed);
#else
    return 0;
#endif
}
