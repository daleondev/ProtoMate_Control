#include "Application.hpp"
#include "common/icc/catalog/actions.hpp"
#include "common/icc/catalog/services.hpp"
#include "common/icc/catalog/topics.hpp"
#include "common/motion/OperatingEnvelope.hpp"
#include "io/logging/Sink.hpp"
#include "io/motion/ProfileMemory.hpp"

#include <stdexcept>

#if !defined(NDEBUG)
// Debugger-only qualification mailbox. The worker emits an inert diagnostic and clears it.
extern "C" {
volatile std::uint32_t protomate_io_report_probe{};
}
#endif

namespace io
{
    namespace
    {
        constexpr unsigned LOG_PRIORITY{ 20 };
        constexpr std::size_t LOG_STACK_BYTES{ 8192 };
    }
    namespace
    {
        using namespace pnm::units::literals;
        // Motor-shaft units, retaining the previous application's placeholder
        // reference coordinates until the mechanics are calibrated.
        constexpr motion::Controller::Configuration MOTOR_CONFIGURATION{
            motion::Controller::MotorConfiguration{ .reference_position = 135_deg,
                                                    .full_step_angle = 1.8_deg,
                                                    .microsteps = ::motion::operating::MICROSTEPS[0],
                                                    .reference_direction =
                                                      motion::StepperMotor::Direction::Backward },
            motion::Controller::MotorConfiguration{ .reference_position = 135_deg,
                                                    .full_step_angle = 1.8_deg,
                                                    .microsteps = ::motion::operating::MICROSTEPS[1],
                                                    .reference_direction =
                                                      motion::StepperMotor::Direction::Backward },
            motion::Controller::MotorConfiguration{ .reference_position = 135_deg,
                                                    .full_step_angle = 1.8_deg,
                                                    .microsteps = ::motion::operating::MICROSTEPS[2] }
        };
    }

    Application::Application(icc::ITransport& transport, ControllerFactory controller_factory)
      : m_bridge{ m_bus, m_iccContext, transport }
      , m_stateTopic{ m_bus.topic<^^icc::Topics::io_controller_state>() }
      , m_reports{ std::make_shared<logging::ReportSender>(m_bus) }
      , m_logSink{ std::make_shared<logging::Sink>(m_bus, m_reports) }
      , m_diagnostics{ m_bus }
      , m_controllerFactory{ std::move(controller_factory) }
    {
        m_bridge.registerTopics<icc::Topics>(icc::TopicPublisher::IO);
        m_bridge.registerServices<icc::Services>(icc::ServiceProvider::IO);
        m_bridge.registerActions<icc::Actions>(icc::ActionProvider::IO);
        m_bridge.setConnectionCallback([this](icc::ConnectionStatus status) {
            if (status.state == icc::ConnectionState::Failed) {
                m_state.fail();
            }
            if (status.state == icc::ConnectionState::Failed ||
                status.reason == icc::ConnectionReason::PeerStopped) {
                if (m_motorServer) {
                    m_motorServer->peerLost(status.reason == icc::ConnectionReason::PeerStopped);
                }
            }
        });

        runtime::thread::publish_attributes(
          { .name = "io.logging", .priority = LOG_PRIORITY, .stack_size = LOG_STACK_BYTES });
        pnm::log::initialize();
        pnm::log::info(m_logSink, "IO-Controller started");
    }

    Application::~Application()
    {
        requestStop();
        join();
        static_cast<void>(m_logSink->close());
    }

    void Application::start()
    {
        std::unique_lock lock{ m_mutex };
        if (m_started || m_stopping) {
            throw std::logic_error("IO application can only be started once, before stopping");
        }
        m_started = true;
        try {
            // Static storage maps to M4 local D2 SRAM, unlike the AXI heap.
            static motion::ProfileMemory profile_memory{};
            m_motion =
              m_controllerFactory
                ? m_controllerFactory(m_logSink, &profile_memory)
                : std::make_unique<motion::Controller>(
                    MOTOR_CONFIGURATION, motion::Controller::DriverFactory{}, m_logSink, &profile_memory);
            m_controllerFactory = {};
            m_motorServer = std::make_unique<motion::Server>(m_bus, *m_motion);
            // The lifecycle entry waits on m_mutex until bridge startup finishes.
            m_threads.start(*this, "io");
            m_bridge.start();
            m_state.ready();
        } catch (...) {
            pnm::log::error(m_logSink, "IO application startup failed");
            m_state.fail();
            lock.unlock();
            requestStop();
            join();
            throw;
        }
    }

    void Application::requestStop()
    {
        {
            std::scoped_lock lock{ m_mutex };
            m_stopping = true;
            m_state.stopping();
        }
        m_stopSource.request_stop();
    }

    void Application::join()
    {
        m_threads.join();
        if (m_stopSource.stop_requested()) {
            m_state.stopped();
        }
    }

    icc::ConnectionStatus Application::connectionStatus() const { return m_bridge.connectionStatus(); }

    void Application::installLogSink()
    {
        if (!pnm::log::set_default_sink(pnm::log::Level::Trace, pnm::log::Level::Critical, m_logSink)) {
            throw std::runtime_error("failed to configure IO logging");
        }
    }

    void Application::publishState()
    {
        try {
            m_stateTopic.publish(state());
            if (!m_stopSource.stop_requested()) {
                m_stateTimer = m_iccContext.scheduleAt(std::chrono::steady_clock::now() + app::STATE_PERIOD,
                                                       [this] { publishState(); });
            }
        } catch (...) {
            if (!m_stopSource.stop_requested()) {
                pnm::log::error(m_logSink, "IO state publication failed");
                m_state.fail();
                requestStop();
            }
        }
    }

    void Application::iccThread()
    {
        // Timer callbacks share the ICC worker; no extra thread or busy polling.
        publishState();
        m_iccContext.run();
        m_stateTimer.cancel();
    }

    void Application::diagnosticThread()
    {
        try {
            m_diagnostics.run(m_stopSource.get_token(), [this] {
#if !defined(NDEBUG)
                if (protomate_io_report_probe == 1U) {
                    protomate_io_report_probe = 0;
                    pnm::log::error(m_logSink, "Report qualification (IO)");
                }
#endif
                m_reports->poll();
            });
        } catch (...) {
            pnm::log::error(m_logSink, "IO diagnostic worker failed");
            m_state.fail();
            requestStop();
        }
    }

    void Application::applicationThread()
    {
        {
            std::scoped_lock lock{ m_mutex }; // Wait until startup has finished.
        }
        try {
            m_motorServer->run(m_stopSource.get_token());
            requestStop();
        } catch (const std::exception& error) {
            m_state.fail();
            pnm::log::error(m_logSink, "Motor service failed: {}", error.what());
            requestStop();
        } catch (...) {
            m_state.fail();
            pnm::log::error(m_logSink, "Motor service failed: unknown exception");
            requestStop();
        }
        if (m_motion) {
            m_motion->disable();
        }
        // Motion is already disabled. Give an exception report a bounded chance
        // to reach the archive while the ICC worker can still acknowledge it.
        if (state() == app::State::Fault && connectionStatus().state == icc::ConnectionState::Connected) {
            m_reports->drain(std::chrono::seconds{ 1 });
        }
        // Queued logger entries can outlive shutdown, but must no longer publish.
        static_cast<void>(m_logSink->close());
        // Best effort: topics are not acknowledged. Peer goodbye/link health
        // still governs shutdown when this final publication cannot be delivered.
        try {
            m_stateTopic.publish(state());
        } catch (...) { // NOLINT(bugprone-empty-catch): Final state is best effort; peer goodbye and link
                        // health still report shutdown.
        }
        // Keep the context alive until bridge shutdown has drained its work.
        m_bridge.stop();
        m_iccContext.stop();
    }
}
