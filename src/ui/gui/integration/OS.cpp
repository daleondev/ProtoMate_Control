#include "OS.hpp"
#include <chrono>
#include <stdexcept>
#include <thread>
#include <touchgfx/hal/OSWrappers.hpp>
#include <utility>
namespace
{
    // TouchGFX OS callback ABI has no context argument; Session owns this single binding.
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
    ui::gui::os::Session* session{};
}
namespace ui::gui::os
{
    Session::Session(std::stop_token stop)
      : m_stop{ std::move(stop) }
    {
        if (session) {
            throw std::logic_error("TouchGFX synchronization already owned");
        }
        m_framebuffer.signal();
        session = this;
    }
    Session::~Session() { session = nullptr; }
    void Session::wait(runtime::Notification& event) const
    {
        constexpr auto stop_poll_interval{ std::chrono::milliseconds{ 20 } };
        while (!m_stop.stop_requested() &&
               !event.waitUntil(std::chrono::steady_clock::now() + stop_poll_interval)) {
        }
    }
}
namespace touchgfx
{
    void OSWrappers::initialize() {}
    void OSWrappers::deinitialize() {}
    void OSWrappers::signalVSync() { session->m_vsync.signal(); }
    void OSWrappers::signalRenderingDone() { session->m_vsync.clear(); }
    void OSWrappers::waitForVSync() { session->wait(session->m_vsync); }
    bool OSWrappers::isVSyncAvailable()
    {
        return session->m_vsync.waitUntil(std::chrono::steady_clock::now());
    }
    void OSWrappers::takeFrameBufferSemaphore() { session->wait(session->m_framebuffer); }
    void OSWrappers::tryTakeFrameBufferSemaphore() { session->m_framebuffer.clear(); }
    void OSWrappers::giveFrameBufferSemaphore() { session->m_framebuffer.signal(); }
    void OSWrappers::giveFrameBufferSemaphoreFromISR() { giveFrameBufferSemaphore(); }
    void OSWrappers::taskDelay(uint16_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds{ ms }); }
    void OSWrappers::taskYield() { std::this_thread::yield(); }
#if defined(HAL_PLATFORM_LINUX)
    // The engine's printf hook is diagnostic only, never its SDL simulator.
    void simulator_printf(const char* /*unused*/, va_list /*unused*/) {}
#endif
}
#if defined(HAL_PLATFORM_STM32)
#include <touchgfx/hal/GPIO.hpp>
namespace touchgfx
{
    // No instrumentation pins are reserved; timings are recorded by Controller.
    void GPIO::init() {}
    void GPIO::set(GPIO_ID /*unused*/) {}
    void GPIO::clear(GPIO_ID /*unused*/) {}
    void GPIO::toggle(GPIO_ID /*unused*/) {}
    bool GPIO::get(GPIO_ID /*unused*/) { return false; }
}
#endif
