#include "hal/linux/DisplayHost.hpp"
#include <atomic>
#include <thread>
#include <unistd.h>
extern "C" void hmi_native_observe(void*, const hal::display::State&, std::uint32_t);
extern "C" void hmi_native_close();
namespace
{
    // The application thread may run static destructors as soon as both SDL
    // and its native observer have released their state.
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
    std::atomic_bool closed{};
}
// Native SDL cleanup precedes process-wide C++ destruction. The latter must
// execute on the ThreadX application thread because our runtime owns std::mutex.
extern "C" int runtime_host_main(void (*kernel)())
{
    const auto status{ hal::linux::display::run(kernel, hmi_native_observe) };
    hmi_native_close();
    if (!hal::linux::display::cleanup_complete()) {
        return status;
    }
    closed.store(true, std::memory_order_release);
    for (;;) {
        ::pause(); // The native SDL thread parks until the application thread exits the process.
    }
}
extern "C" void runtime_host_completed(int status)
{
    hal::linux::display::completed(status);
    while (!closed.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }
}
