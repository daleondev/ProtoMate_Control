#include "hal/drivers/factory/intercore.hpp"
#include "hal/util/InterCoreMemory.hpp"
#include "runtime/synchronization/Notification.hpp"
#include "simulation/Client.hpp"
#include <array>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace
{
    using Channel = hal::IInterCoreChannel;
    using Frame = std::array<std::byte, 2>;

    void require(bool condition, const char* message)
    {
        if (!condition) {
            throw std::runtime_error(message);
        }
    }

    void probe_intercore()
    {
        using Lane = Channel::Lane;
        using namespace std::chrono_literals;
        const Frame urgent{ std::byte{ 17 }, std::byte{ 42 } };
        // This one probe ELF runs in either role; the production M4 entry
        // performs this handshake before starting its ThreadX scheduler.
        require(simulation::client::wait_for_release(), "waiting for M7 to release M4");
        runtime::Notification notification;
        auto channel{ hal::intercore::create() };
        require(channel != nullptr, "opening local endpoint after boot release");
        require(!hal::intercore::create(), "duplicate endpoint must be rejected");
        channel->setNotification([&notification]() noexcept { notification.signal(); });
        const auto wait_for{ [&](auto ready) {
            const auto deadline{ std::chrono::steady_clock::now() + 2s };
            while (!ready()) {
                require(notification.waitUntil(deadline), "timed out waiting for an ICC doorbell");
            }
        } };
        const auto receive{ [&](Lane lane, const Frame& expected) {
            Frame buffer{};
            const auto size{ channel->tryReceive(buffer, lane) };
            require(size && *size == buffer.size() && buffer == expected, "incorrect ICC frame");
        } };
        using Queue = hal::util::InterCoreQueue;
        auto& state{ simulation::client::intercore_memory()->state };
        if (simulation::client::role() == simulation::CoreRole::M4) {
            for (unsigned i{}; i < Queue::CAPACITY; ++i) {
                require(channel->trySend(Frame{ std::byte(i) }, Lane::Normal).has_value(),
                        "normal lane fill");
            }
            require(channel->trySend(urgent, Lane::Normal) == std::unexpected(Channel::Error::WouldBlock),
                    "full normal lane must backpressure");
            require(channel->trySend(urgent, Lane::Urgent).has_value(), "urgent lane must remain writable");
            wait_for([&] { return channel->readiness().receive[std::to_underlying(Lane::Urgent)]; });
            receive(Lane::Urgent, urgent);
            channel->close();
            wait_for([&] { return simulation::acquire(state[1]) == 2U; });
        }
        else {
            wait_for([&] { return channel->readiness().receive[std::to_underlying(Lane::Urgent)]; });
            Frame buffer{};
            require(channel->tryReceive(buffer, Lane::Normal) == std::unexpected(Channel::Error::WouldBlock),
                    "urgent lane must be serviced first");
            require(channel->tryReceive(std::span(buffer).first(1), Lane::Urgent) ==
                      std::unexpected(Channel::Error::BufferTooSmall),
                    "short receive must preserve the frame");
            receive(Lane::Urgent, urgent);
            for (unsigned i{}; i < Queue::CAPACITY; ++i) {
                receive(Lane::Normal, Frame{ std::byte(i) });
            }
            require(channel->trySend(urgent, Lane::Urgent).has_value(), "sending reply");
            wait_for([&] { return simulation::acquire(state[0]) == 2U; });
            require(channel->tryReceive(buffer, Lane::Normal) ==
                      std::unexpected(Channel::Error::Disconnected),
                    "peer closure must wake and disconnect the receiver");
            channel->close();
        }
        require(!hal::intercore::create(), "a closed endpoint cannot reopen during the same boot");
        std::puts("PASS: intercore channel");
    }
}

int main(int argc, char** argv)
{
    using namespace simulation;
    const std::string_view mode{ argc > 1 ? argv[1] : "" };
    if (mode == "invalid-session") {
        return !client::connected() && client::failed() ? 0 : 1;
    }
    if (!client::connected() || client::failed()) {
        return 2;
    }
    if (mode == "intercore") {
        try {
            probe_intercore();
            return 0;
        } catch (const std::exception& error) {
            std::fprintf(stderr, "intercore probe: %s\n", error.what());
            return 1;
        }
    }
    if (mode == "scheduling") {
        // A slow runnable controller must finish handling the current virtual
        // instant before more timer interrupts wake higher-priority work.
        std::this_thread::sleep_for(std::chrono::milliseconds{ 2 });
        const auto simulated{ client::now() };
        std::timespec rtc_before{};
        if (std::timespec_get(&rtc_before, TIME_UTC) != TIME_UTC) {
            return 13;
        }
        const auto wall{ host_now() };
        while (host_now() - wall < 50'000'000ULL) {
            if (client::now() != simulated) {
                return 10;
            }
        }
        // A standard UTC read follows the paused controller RTC, even as the host's clock advances.
        std::timespec rtc_after{};
        if (std::timespec_get(&rtc_after, TIME_UTC) != TIME_UTC || rtc_after.tv_sec != rtc_before.tv_sec ||
            rtc_after.tv_nsec != rtc_before.tv_nsec) {
            return 14;
        }
        // Register requests remain serviced while logical time is held.
        if (client::command(Operation::Hello).status || client::now() != simulated) {
            return 11;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{ 10 });
        if (client::now() < simulated + 10'000'000ULL) {
            return 12;
        }
        std::puts("PASS: simulation client regression");
        return 0;
    }
    client::Transaction transaction{};
    if (mode == "deferred") {
        bool dispatched{};
        client::set_step_callback([&dispatched] {
            std::array<std::byte, sizeof(hal::util::StepBuffer)> bytes{};
            for (unsigned i{}; i < 4; ++i) {
                put(bytes, 0, i + 100, 4);
                if (!client::publish_bank(0, 0, bytes)) {
                    std::terminate();
                }
            }
            dispatched = true;
        });
        auto& endpoint{ client::memory()->endpoint(client::role()) };
        release(endpoint.irq_flags, 2U);
        release(endpoint.irq_sequence, acquire(endpoint.irq_sequence) + 1U);
        if (protomate_sim_wait_interrupt() == 2) {
            protomate_sim_dispatch_interrupt();
            protomate_sim_ack_interrupt();
        }
        client::set_step_callback({});
        if (!dispatched || client::failed() || client::command(Operation::Hello).status) {
            return 3;
        }
    }
    else if (mode == "corrupt") {
        auto& queue{ client::memory()->endpoint(client::role()).registers[0] };
        release(queue.written, acquire(queue.read) + static_cast<std::uint32_t>(QUEUE_CAPACITY) + 1U);
        const auto before{ host_now() };
        if (!client::command(Operation::Hello).status || !client::failed()) {
            return 4;
        }
        if (host_now() - before > 500'000'000ULL) {
            return 5;
        }
    }
    else if (mode == "reply") {
        auto& shared{ *client::memory() };
        const auto frame{ encode(
          { .operation = Operation::Power, .sequence = 999, .session = shared.session }) };
        if (enqueue(shared.endpoint(client::role()).registers[1], frame) != QueueResult::Success) {
            return 6;
        }
        if (!client::command(Operation::Hello).status || !client::failed()) {
            return 7;
        }
    }
    else if (mode == "startup") {
        if (client::command(Operation::Hello).status) {
            return 8;
        }
    }
    else {
        return 9;
    }
    std::puts("PASS: simulation client regression");
    return 0;
}
