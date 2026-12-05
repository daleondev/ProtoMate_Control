#pragma once

#include "GuiBackend.hpp"
#include "SystemState.hpp"
#include "common/app/Application.hpp"
#include "common/icc/bridge/Bridge.hpp"
#include "runtime/ThreadGroup.hpp"
#include "ui/gui/Controller.hpp"
#include "ui/logging/ReportReceiver.hpp"
#include "ui/logging/Subscriber.hpp"
#include "ui/motion/Client.hpp"
#include "ui/motion/Robot.hpp"
#include "ui/opcua/Server.hpp"

#include <mutex>
#include <stop_token>

namespace ui
{
    class Application final
    {
      public:
        // Construction initializes logging; application workers start in start().
        // The endpoint must outlive the application.
        explicit Application(icc::ITransport& transport);
        ~Application();
        Application(const Application&) = delete;
        Application& operator=(const Application&) = delete;
        Application(Application&&) = delete;
        Application& operator=(Application&&) = delete;

        // start() is one-shot and returns after scheduling startup, without
        // waiting for the peer. Serialize start(), join() and destruction.
        void start();
        // Thread-safe, idempotent notification, also safe from bridge callbacks.
        void requestStop();
        // Waits for shutdown; does not initiate it. Never call from our workers.
        void join();
        [[nodiscard]] icc::ConnectionStatus connectionStatus() const;
        [[nodiscard]] app::State state() const { return m_systemState.snapshot().ui; }
        [[nodiscard]] SystemState::Snapshot systemState() const { return m_systemState.snapshot(); }
        void installLogSink();

      private:
        friend class runtime::ThreadGroup;
        // Priorities are local to this application's scheduler.
        static constexpr runtime::thread::Definition ICC_THREAD{ .priority = 4, .stack_size = 32UZ * 1024UZ };
        // Job dispatch and the 50 ms ownership lease must run ahead of rendering.
        static constexpr runtime::thread::Definition APPLICATION_THREAD{ .priority = 6,
                                                                         .stack_size = 16UZ * 1024UZ };
        static constexpr runtime::thread::Definition LOG_THREAD{ .priority = 20, .stack_size = 8UZ * 1024UZ };
#if defined(HAL_PLATFORM_LINUX)
        static constexpr runtime::thread::Definition CLI_THREAD{ .priority = 5, .stack_size = 64UZ * 1024UZ };
#else
        static constexpr runtime::thread::Definition CLI_THREAD{ .priority = 5, .stack_size = 16UZ * 1024UZ };
#endif

        static constexpr runtime::thread::Definition GUI_THREAD{ .priority = 8, .stack_size = 16UZ * 1024UZ };
        static constexpr runtime::thread::Definition RENDER_THREAD{ .priority = 16,
                                                                    .stack_size = 16UZ * 1024UZ };
        static constexpr runtime::thread::Definition TOUCH_THREAD{ .priority = 7,
                                                                   .stack_size = 8UZ * 1024UZ };
#if defined(CORE_CM7)
        static constexpr std::size_t PLANNER_STACK_ALIGNMENT{ 32 }, PLANNER_STACK_BYTES{ 24UZ * 1024UZ };
        struct alignas(PLANNER_STACK_ALIGNMENT) PlannerStack
        {
            std::array<std::byte, PLANNER_STACK_BYTES> bytes{};
        };
        static PlannerStack s_plannerStack;
        static constexpr runtime::thread::Definition PLANNER_THREAD{ .priority = 15,
                                                                     .stack_size = sizeof(s_plannerStack),
                                                                     .stack_storage =
                                                                       s_plannerStack.bytes.data() };
#else
        static constexpr runtime::thread::Definition PLANNER_THREAD{ .priority = 15,
                                                                     .stack_size = 64UZ * 1024UZ };
#endif
        [[= PLANNER_THREAD]] void plannerThread();
        [[= GUI_THREAD]] void guiThread();
        [[= RENDER_THREAD]] void renderThread();
        [[= TOUCH_THREAD]] void touchThread();
        [[= ICC_THREAD]] void iccThread();
        [[= APPLICATION_THREAD]] void applicationThread();
        [[= CLI_THREAD]] void cliThread();
        [[= LOG_THREAD]] void logThread();
#if defined(GIGA_APPLICATION) && defined(CORE_CM7)
        static constexpr std::size_t REPORT_STACK_ALIGNMENT{ 32 }, REPORT_STACK_BYTES{ 8UZ * 1024UZ };
        struct alignas(REPORT_STACK_ALIGNMENT) ReportStack
        {
            std::array<std::byte, REPORT_STACK_BYTES> bytes{};
        };
        static ReportStack s_reportStack;
        static constexpr runtime::thread::Definition REPORT_THREAD{ .priority = 21,
                                                                    .stack_size = REPORT_STACK_BYTES,
                                                                    .stack_storage =
                                                                      s_reportStack.bytes.data() };
#else
        static constexpr runtime::thread::Definition REPORT_THREAD{ .priority = 21,
                                                                    .stack_size = sizeof(void*) == 4
                                                                                    ? 12UZ * 1024UZ
                                                                                    : 32UZ * 1024UZ };
#endif
        [[= REPORT_THREAD]] void reportThread();
#if defined(CORE_CM7)
        static constexpr std::size_t NETWORK_STACK_ALIGNMENT{ 8 }, OPCUA_STACK_BYTES{ 14UZ * 1024UZ },
          NETWORK_STACK_BYTES{ 8UZ * 1024UZ };
        struct NetworkStacks
        {
            // The measured 12 KiB stack peaked at 78.5% before paginated
            // records. Use the remaining private DTCM for bounded call depth.
            alignas(NETWORK_STACK_ALIGNMENT) std::array<std::byte, OPCUA_STACK_BYTES> opcua;
            alignas(NETWORK_STACK_ALIGNMENT) std::array<std::byte, NETWORK_STACK_BYTES> network;
        };
        static NetworkStacks s_networkStacks;
        static constexpr runtime::thread::Definition OPCUA_THREAD{ .priority = 12,
                                                                   .stack_size =
                                                                     sizeof(s_networkStacks.opcua),
                                                                   .stack_storage =
                                                                     s_networkStacks.opcua.data() };
        static constexpr runtime::thread::Definition NETWORK_THREAD{ .priority = 14,
                                                                     .stack_size = 8UZ * 1024UZ,
                                                                     .stack_storage =
                                                                       s_networkStacks.network.data() };
#else
        static constexpr runtime::thread::Definition OPCUA_THREAD{ .priority = 12,
                                                                   .stack_size = 32UZ * 1024UZ };
        static constexpr runtime::thread::Definition NETWORK_THREAD{ .priority = 14,
                                                                     .stack_size = 8UZ * 1024UZ };
#endif
        [[= OPCUA_THREAD]] void opcuaThread();
        [[= NETWORK_THREAD]] void networkThread();
        void refreshState();
        void reportFailure(const char* worker, const char* detail, std::source_location source) noexcept;
        void reportException(const char* worker,
                             std::source_location source = std::source_location::current()) noexcept;

        pnm::msg::Bus m_bus;
        pnm::coro::Context m_iccContext;
        icc::Bridge m_bridge;
        SystemState m_systemState;
        pnm::msg::Subscription<app::State> m_ioState;
        pnm::coro::Context::Timer m_stateTimer;
        std::shared_ptr<reports::Archive> m_archive;
        std::shared_ptr<pnm::log::ISink> m_logSink;
        logging::ReportReceiver m_reportReceiver;
        logging::Subscriber m_logs;
        motion::Client m_motors;
        motion::Robot m_robot;
        Services m_services;
        GuiBackend m_guiBackend;
        gui::Controller m_gui;
        opcua::Network m_network;
        opcua::Server m_opcua{ m_network, m_services };
        std::mutex m_mutex;
        bool m_started{};
        bool m_stopping{};
        std::stop_source m_stopSource;
        runtime::ThreadGroup m_threads;
    };

    static_assert(app::Application<Application>);
}
