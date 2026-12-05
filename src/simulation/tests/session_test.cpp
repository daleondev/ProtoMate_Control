#include "../Catalog.hpp"
#include "../Session.hpp"
#include "../SharedTransport.hpp"
#include "common/icc/bridge/Bridge.hpp"
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <gtest/gtest.h>
#include <signal.h>
#include <string_view>
#include <thread>
#include <unistd.h>

namespace
{
    int late_control(simulation::SharedMemory& memory)
    {
        using namespace std::chrono_literals;
        // A live controller may be using the HAL register channel for an entire
        // handshake interval before FileX finishes mounting. Keep its process
        // heartbeat running exactly as that register traffic would.
        simulation::release(memory.endpoint(simulation::CoreRole::Host).client_ready, 1U);
        std::jthread heartbeat{ [&](const std::stop_token& stop) {
            while (!stop.stop_requested()) {
                simulation::release(memory.endpoint(simulation::CoreRole::Host).client_heartbeat,
                                    simulation::host_now());
                std::this_thread::sleep_for(20ms);
            }
        } };
        std::this_thread::sleep_for(icc::ConnectionOptions::DEFAULT_STARTUP_TIMEOUT + 300ms);
        pnm::msg::Bus bus;
        pnm::coro::Context context;
        simulation::SharedTransport transport{ memory, 1, context };
        std::jthread runner{ [&](const std::stop_token& stop) {
            std::stop_callback finish{ stop, [&] { context.stop(); } };
            context.run();
        } };
        icc::Bridge bridge{ bus, context, transport };
        bridge.registerServices<simulation::Catalog>(simulation::Provider::Controller);
        bridge.start();
        const auto response{ bus.service<^^simulation::Catalog::control>()
                               .request(simulation::Packet{ .operation = simulation::Operation::State }, 2s)
                               .get() };
        bridge.stop(100ms);
        return response && response->status == 0 ? 0 : 1;
    }

    class SimulationSession : public testing::TestWithParam<const char*>
    {
    };

    TEST_P(SimulationSession, ControlLifecyclePreservesExitStatusAndDisablesPlant)
    {
        const std::string_view scenario{ GetParam() };
        simulation::Session session{ { .trace_path = scenario == "trace" ? "/dev/full" : "" } };
        const int fd{ open("/proc/self/exe", O_RDONLY | O_CLOEXEC) };
        ASSERT_GE(fd, 0);
        char mode[]{ "--session-child" };
        std::array arguments{ mode, const_cast<char*>(GetParam()) };
        try {
            session.launch(fd, arguments);
        } catch (...) {
            close(fd);
            throw;
        }
        close(fd);
        session.start();
        EXPECT_THROW(session.start(), std::logic_error);
        const auto deadline{ std::chrono::steady_clock::now() +
                             std::chrono::seconds{ scenario == "late" ? 10 : 5 } };
        while (session.running() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds{ 10 });
        ASSERT_FALSE(session.running()) << "Session failed to reap its child";
        const int expected{ scenario == "late"    ? 0
                            : scenario == "exit"  ? 42
                            : scenario == "trace" ? 1
                                                  : 128 + SIGKILL };
        EXPECT_EQ(session.childStatus(), expected);
        EXPECT_FALSE(session.snapshot().enabled);
        EXPECT_FALSE(session.snapshot().connected);
    }

    INSTANTIATE_TEST_SUITE_P(ChildTermination,
                             SimulationSession,
                             testing::Values("exit", "stall", "trace", "late"),
                             [](const auto& info) { return info.param; });
}

int main(int argc, char** argv)
{
    // This ELF doubles as the child fixture; GoogleTest flags must never enter child mode.
    if (argc == 3 && std::string_view{ argv[1] } == "--session-child") {
        const char* fd{ std::getenv("PROTOMATE_SIM_FD") };
        if (!fd)
            return 2;
        const std::string_view value{ fd };
        int descriptor{};
        const auto result{ std::from_chars(value.data(), value.data() + value.size(), descriptor) };
        if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || descriptor < 0)
            return 2;
        simulation::Mapping mapping{ descriptor };
        if (std::string_view{ argv[2] } == "late") {
            return late_control(mapping.memory());
        }
        simulation::release(mapping.memory().closed, 1U);
        if (std::string_view{ argv[2] } == "stall")
            raise(SIGSTOP);
        std::this_thread::sleep_for(std::chrono::milliseconds{ 200 });
        return std::string_view{ argv[2] } == "trace" ? 0 : 42;
    }
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
