#include "Link.hpp"

namespace bench
{
    Link::Link(Publisher publisher)
    {
        bridge.registerTopics<Topics>(publisher);
        bridge.registerServices<Services>(publisher);
        worker = runtime::thread::create_jthread(
          { .name = "bench.icc", .priority = publisher == Publisher::IO ? 2 : 4, .stack_size = 32U * 1024U },
          [this](std::stop_token stop) {
            std::stop_callback cancel{ stop, [this] { context.stop(); } };
            context.run();
        });
        bridge.start();
    }
    Link::~Link()
    {
        bridge.stop();
        context.stop();
        if (worker.joinable()) {
            worker.join();
        }
    }

    void Link::serve_io(std::function_ref<Report(const Command&)> run)
    {
        using namespace std::chrono_literals;
        auto ping = bus.service<^^Services::bench_ping>().serve(
          [](std::uint32_t value) { return value ^ 0xA55AA55Au; });
        auto control_worker = runtime::thread::create_jthread(
          { .name = "bench.control", .priority = 10, .stack_size = 8192 }, [&](std::stop_token stop) {
            while (!stop.stop_requested()) {
                ping.poll(10ms);
            }
        });
        std::atomic_uint32_t received{}, errors{};
        auto load = bus.topic<^^Topics::bench_load>().subscribe([&](const Load& data) {
            ++received;
            if (data != packet(data.sequence)) {
                ++errors;
            }
            bus.topic<^^Topics::bench_echo>().publish(data);
        }, pnm::msg::SubscriptionOptions::latestOnly());
        auto load_worker = runtime::thread::create_jthread(
          { .name = "bench.load", .priority = 20, .stack_size = 8192 }, [&](std::stop_token stop) {
            while (!stop.stop_requested()) {
                load.poll(10ms);
            }
        });
        auto commands = bus.topic<^^Topics::bench_command>().subscribe([&](const Command& command) {
            const auto before = received.load();
            const auto prior_errors = errors.load();
            auto result = run(command);
            result.load_received = received.load() - before;
            result.load_errors = errors.load() - prior_errors;
            // Latest-only subscriptions may coalesce during CPU saturation. Require
            // verified bidirectional traffic during motion, not lossless delivery.
            result.passed &= result.load_errors == 0 && (command.test != 8 || result.load_received >= 10);
            bus.topic<^^Topics::bench_report>().publish(result);
        });
        for (;;) {
            commands.poll(1s);
        }
    }
}
