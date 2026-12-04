#include "app/Application.hpp"
#include "common/icc/transport/InterCoreTransport.hpp"
#include "config/MotionSettingsStore.hpp"
#include "hal/core/core.hpp"

#include <cerrno>
#include <cstdio>
#include <memory>

int main()
{
    if (const int error{ ui::config::ensure_commissioning_template() }; error != 0) {
        errno = error;
        std::perror("Unable to install /flash/robot.toml commissioning template");
    }
    // Each firmware constructs only its own application, inside its own runtime.
    icc::InterCoreTransport transport{ hal::core::create_intercore_channel() };
    auto application{ std::make_unique<ui::Application>(transport) };
    application->start();
    application->join();
    return 0;
}
