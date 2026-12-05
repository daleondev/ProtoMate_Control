#include "app/Application.hpp"
#include "common/icc/transport/InterCoreTransport.hpp"
#include "hal/core/core.hpp"

#include <memory>

int main()
{
    // Each firmware constructs only its own application, inside its own runtime.
    icc::InterCoreTransport transport{ hal::core::create_intercore_channel() };
    auto application{ std::make_unique<io::Application>(transport) };
    application->start();
    application->join();
#if defined(HAL_PLATFORM_LINUX)
    return app::exit_status({ application->state() },
                            application->connectionStatus().state == icc::ConnectionState::Failed);
#else
    return 0;
#endif
}
