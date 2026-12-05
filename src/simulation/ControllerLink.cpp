#include "ControllerLink.hpp"
#include "Catalog.hpp"
#include "SharedTransport.hpp"
#include "common/icc/bridge/Bridge.hpp"
#include "runtime/thread.hpp"
#include "simulation/Client.hpp"
#include "ui/cli/Parser.hpp"
#include "ui/config/MotionSettingsStore.hpp"
#include <array>
#include <cmath>
#include <map>
#include <ostream>
namespace simulation
{
    namespace
    {
        constexpr auto REQUEST_TIMEOUT{ std::chrono::seconds{ 3 } },
          PEER_TIMEOUT{ std::chrono::seconds{ 10 } };
        constexpr auto HEARTBEAT{ std::chrono::milliseconds{ 250 } },
          SHUTDOWN_TIMEOUT{ std::chrono::milliseconds{ 100 } };
        constexpr std::size_t WORKER_STACK{ 65536 }, SLIP_ARGUMENTS{ 4 };
        constexpr double MAX_SLIP_DEGREES{ 36000 }, NANOSECONDS_PER_SECOND{ 1e9 };
        // Process-local bridge binding; installed and cleared before/after its worker lifetime.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
        pnm::msg::Bus* active_bus{};
        ui::cli::CallbackResult parse_fault(const ui::cli::Arguments& args, Packet& q)
        {
            static const std::map<std::string_view, Fault> names{
                { "clear", Fault::None },
                { "alarm", Fault::DriverAlarm },
                { "reference-stuck", Fault::ReferenceStuck },
                { "reference-open", Fault::ReferenceDisconnected },
                { "encoder-open", Fault::EncoderDisconnected },
                { "lost-step", Fault::LostStep },
                { "slip", Fault::ShaftSlip },
                { "dma-delay", Fault::DmaDelay },
                { "irq-delay", Fault::InterruptDelay },
                { "uart-open", Fault::UartDisconnected },
                { "uart-corrupt", Fault::UartCorrupt }
            };
            if (args.size() < 3 || args.at(1).size() != 2 || args.at(1)[0] != 'm' || args.at(1)[1] < '1' ||
                args.at(1)[1] > '3' || !names.contains(args.at(2))) {
                return ui::cli::callback_failure(
                  "usage: sim fault m1|m2|m3 "
                  "clear|alarm|reference-stuck|reference-open|encoder-open|lost-step|slip|dma-delay|irq-"
                  "delay|uart-open|uart-corrupt [degrees]");
            }
            q.operation = Operation::Fault;
            q.arguments[0] = args.at(1)[1] - '1';
            q.arguments[1] = std::to_underlying(names.at(args.at(2)));
            if (args.at(2) == "slip") {
                if (args.size() != SLIP_ARGUMENTS) {
                    return ui::cli::callback_failure("slip requires signed shaft degrees");
                }
                std::size_t consumed{};
                const auto value{ std::stod(std::string{ args.at(3) }, &consumed) };
                if (consumed != args.at(3).size() || !std::isfinite(value) ||
                    std::abs(value) > MAX_SLIP_DEGREES) {
                    return ui::cli::callback_failure("invalid slip");
                }
                q.arguments[2] = std::bit_cast<std::uint64_t>(value);
            }
            return {};
        }
        ui::cli::CallbackResult control_command(const ui::cli::Arguments& args, std::ostream& out)
        {
            if (!active_bus) {
                return ui::cli::callback_failure("simulator is unavailable");
            }
            Packet q{ .operation = Operation::State };
            if (args.at(0) == "power") {
                if (args.size() != 2 || (args.at(1) != "on" && args.at(1) != "off")) {
                    return ui::cli::callback_failure("usage: sim power on|off");
                }
                q.operation = Operation::Power;
                q.arguments[0] = args.at(1) == "on";
            }
            else if (args.at(0) == "fault") {
                if (auto parsed{ parse_fault(args, q) }; !parsed) {
                    return parsed;
                }
            }
            else if (args.at(0) != "status") {
                return ui::cli::callback_failure("usage: sim status | sim power on|off | sim fault ...");
            }
            auto pending{ active_bus->service<^^Catalog::control>().request(q, REQUEST_TIMEOUT) };
            auto reply{ pending.get() };
            if (!reply || reply->status) {
                return ui::cli::callback_failure(
                  "simulator request failed; outcome must be reconciled with sim status");
            }
            if (q.operation == Operation::State) {
                out << "Native simulation (NOT calibrated) time="
                    << static_cast<double>(reply->time_ns) / NANOSECONDS_PER_SECOND
                    << " s enable=" << reply->arguments[2] << " power=" << reply->arguments[3]
                    << " references=" << reply->arguments[0] << " faults=" << reply->arguments[1] << '\n';
                for (unsigned i{}; i < 3; ++i) {
                    out << "m" << i + 1 << " shaft="
                        << std::bit_cast<double>(get(reply->data,
                                                     static_cast<std::size_t>(i) * state_wire::VALUE_BYTES,
                                                     state_wire::VALUE_BYTES))
                        << " deg; joint="
                        << std::bit_cast<double>(
                             get(reply->data,
                                 state_wire::JOINT + (std::size_t(i) * state_wire::VALUE_BYTES),
                                 state_wire::VALUE_BYTES))
                        << (i == 2 ? " mm" : " rad") << "; TCP " << "XYZ"[i] << "="
                        << std::bit_cast<double>(
                             get(reply->data,
                                 state_wire::TCP + (std::size_t(i) * state_wire::VALUE_BYTES),
                                 state_wire::VALUE_BYTES))
                        << " mm; rejected pulses="
                        << get(reply->data,
                               state_wire::REJECTED + (std::size_t(i) * state_wire::VALUE_BYTES),
                               state_wire::VALUE_BYTES)
                        << "\n";
                }
            }
            else {
                out << "Simulator change acknowledged at "
                    << static_cast<double>(reply->time_ns) / NANOSECONDS_PER_SECOND << " s.\n";
            }
            return {};
        }
    }
    struct ControllerLink::Impl
    {
        Impl(const Impl&) = delete;
        Impl& operator=(const Impl&) = delete;
        Impl(Impl&&) = delete;
        Impl& operator=(Impl&&) = delete;
        pnm::msg::Bus bus;
        pnm::coro::Context context;
        SharedTransport transport{ *client::memory(), 1, context };
        std::jthread runner;
        icc::Bridge bridge{ bus, context, transport, { .heartbeat = HEARTBEAT, .timeout = PEER_TIMEOUT } };
        Impl()
        {
            runner = runtime::thread::create_jthread({ .name = "sim-icc", .stack_size = WORKER_STACK },
                                                     [this](const std::stop_token& token) {
                std::stop_callback stop{ token, [this] { context.stop(); } };
                context.run();
            });
            bridge.registerServices<Catalog>(Provider::Controller);
            bridge.start();
            active_bus = &bus;
        }
        ~Impl()
        {
            active_bus = nullptr;
            bridge.stop(SHUTDOWN_TIMEOUT);
        }
    };
    ControllerLink::ControllerLink()
      : m_impl{ std::make_unique<Impl>() }
    {
    }
    ControllerLink::~ControllerLink() = default;
    int prepare_commissioning() noexcept
    {
        if (const auto* board{ client::memory() }; board && board->demo_profile) {
            static constexpr auto profile{ std::to_array<char>({
#embed "../../docs/robot/profiles/simulator.toml"
            }) };
            return ui::config::install_demo_profile(std::string_view{ profile });
        }
        return ui::config::ensure_commissioning_template();
    }

    void setup_commands(ui::cli::Parser& parser)
    {
        const auto registration{ parser.registerCommand(
          { .name = "sim",
            .description = "Native hardware simulator controls; mechanical state is provisional",
            .arguments = { { .name = "operation", .description = "status, power, fault" },
                           { .name = "values",
                             .description = "power on|off; fault m1|m2|m3 name [slip-degrees]",
                             .optional = true,
                             .variadic = true } },
            .flags = {},
            .callback = control_command }) };
        if (!registration) {
            throw std::runtime_error{ registration.error() };
        }
    }
}
