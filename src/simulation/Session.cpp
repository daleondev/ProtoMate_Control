#include "Session.hpp"
#include "Catalog.hpp"
#include "Machine.hpp"
#include "SharedTransport.hpp"
#include "common/icc/bridge/Bridge.hpp"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <optional>
#include <poll.h>
#include <sys/eventfd.h>
#include <termios.h>
#include <unistd.h>
#include <utility>

namespace simulation
{
    namespace
    {
        constexpr std::uint64_t TICK_NS{ 1'000'000 }, SNAPSHOT_NS{ 10'000'000 },
          STARTUP_NS{ 10'000'000'000ULL }, HEARTBEAT_NS{ 1'000'000'000ULL };
        constexpr unsigned REGISTER_BATCH{ 64 }, PINS_PER_PORT{ 16 };
        constexpr auto BRIDGE_HEARTBEAT{ std::chrono::milliseconds{ 250 } };
        constexpr auto BRIDGE_TIMEOUT{ std::chrono::seconds{ 10 } };
        constexpr auto BRIDGE_STOP{ std::chrono::milliseconds{ 100 } };
        // Signal handler handoff; the static assertion below requires lock-free atomic operations.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
        std::atomic_bool stopping{};
        static_assert(std::atomic_bool::is_always_lock_free);
        void signal_stop(int /*unused*/) { stopping.store(true, std::memory_order_relaxed); }
        void drain_trace(std::ofstream& trace, Machine& machine)
        {
            if (!trace.is_open()) {
                return;
            }
            if (machine.traceOverflow()) {
                throw std::runtime_error{ "signal trace overflow" };
            }
            for (const auto& event : machine.trace()) {
                trace << event.time_ns << ',' << char('A' + (event.pin / PINS_PER_PORT)) << ','
                      << event.pin % PINS_PER_PORT << ',' << event.high << '\n';
            }
            machine.clearTrace();
        }
    }
    bool stop_requested() noexcept { return stopping.load(std::memory_order_relaxed); }
    void install_signal_handlers()
    {
        struct sigaction action{};
        action.sa_handler = signal_stop;
        sigemptyset(&action.sa_mask);
        sigaction(SIGINT, &action, nullptr);
        sigaction(SIGTERM, &action, nullptr);
    }
    // A killed curses process cannot call endwin(). Keep the launcher's original terminal
    // mode across M7 process death and explicit resets, including its shared file status flags.
    struct Session::Terminal
    {
        termios original{};
        bool available{ isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &original) == 0 };
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
        int flags{ available ? fcntl(STDIN_FILENO, F_GETFL) : -1 };
        void restore() const noexcept
        {
            if (!available) {
                return;
            }
            termios current{};
            if (tcgetattr(STDIN_FILENO, &current) != 0) {
                return;
            }
            const bool raw{ ((current.c_lflag ^ original.c_lflag) & (ICANON | ECHO)) != 0 };
            static_cast<void>(tcsetattr(STDIN_FILENO, TCSANOW, &original));
            if (flags >= 0) {
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
                static_cast<void>(fcntl(STDIN_FILENO, F_SETFL, flags));
            }
            if (raw && isatty(STDOUT_FILENO)) {
                constexpr std::string_view restore_screen{
                    "\x1b[?1000l\x1b[?1002l\x1b[?1003l\x1b[?1006l\x1b[?1l\x1b[?25h\x1b[?1049l"
                };
                static_cast<void>(write(STDOUT_FILENO, restore_screen.data(), restore_screen.size()));
            }
        }
    };

    struct Session::Child
    {
        CoreRole role{ CoreRole::Host };
        ControllerProcess process;
        std::array<int, 4> events{ -1, -1, -1, -1 };
        bool active{};
        std::uint64_t started{}, last_progress{};
        std::uint32_t last_idle{}, last_doorbell{};
        Child() = default;
        Child(const Child&) = delete;
        Child& operator=(const Child&) = delete;
        Child(Child&&) = delete;
        Child& operator=(Child&&) = delete;
        const char* timeout(const CoreEndpoint& ep, const Machine& machine, std::uint64_t wall) noexcept;
        std::optional<int> outcome(SharedMemory& shared, const Machine& machine, std::uint64_t wall) noexcept;
        ~Child()
        {
            for (int fd : events) {
                if (fd >= 0) {
                    close(fd);
                }
            }
        }
        void openEvents()
        {
            for (auto& fd : events) {
                fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
                if (fd < 0) {
                    throw std::system_error{ errno, std::generic_category(), "simulation eventfd" };
                }
            }
        }
    };
    struct Session::Board
    {
        Mapping mapping;
        std::array<Child, 2> children{};
        std::uint64_t survivor_deadline{}, survivor_device_deadline{};
        bool paired{};
        void waitForEvents() const;
        bool survivorExpired(const Machine& machine, std::uint64_t wall) const
        {
            return (survivor_deadline && wall >= survivor_deadline) ||
                   (survivor_device_deadline && machine.time() >= survivor_device_deadline &&
                    !machine.snapshot().enabled);
        }
    };
    struct Session::BootTime
    {
        std::uint64_t epoch{}, device{};
        std::int64_t rtc_offset{};
    };
    struct Session::Clock
    {
        std::uint64_t next_tick{}, next_wall{};
    };

    Session::Session(SessionOptions options)
      : m_options{ std::move(options) }
    {
        m_options.profile.validate();
    }
    Session::~Session()
    {
        stop();
        for (const int image : m_images) {
            if (image >= 0) {
                close(image);
            }
        }
    }
    void Session::launch(int executable_fd, std::span<char*> arguments)
    {
        launchImages({ -1, executable_fd }, arguments);
    }
    void Session::launch(int m4_fd, int m7_fd, std::span<char*> arguments)
    {
        if (m4_fd < 0) {
            throw std::invalid_argument{ "missing M4 executable" };
        }
        launchImages({ m4_fd, m7_fd }, arguments);
    }
    void Session::launchImages(std::array<int, 2> images, std::span<char*> arguments)
    {
        if (m_board || m_started || m_images[1] >= 0) {
            throw std::logic_error{ "session already launched" };
        }
        if (images[1] < 0) {
            throw std::invalid_argument{ "missing controller executable" };
        }
        if (images[0] >= 0) {
            m_terminal = std::make_unique<Terminal>();
        }
        for (auto* argument : arguments) {
            m_arguments.emplace_back(argument);
        }
        for (std::size_t i{}; i < images.size(); ++i) {
            if (images[i] < 0) {
                continue;
            }
            // Keep the images available for an explicit whole-board reset.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
            m_images[i] = fcntl(images[i], F_DUPFD_CLOEXEC, 3);
            if (m_images[i] < 0) {
                throw std::system_error{ errno, std::generic_category(), "retain controller image" };
            }
        }
        const auto epoch{ static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch() /
                                                     std::chrono::nanoseconds{ 1 }) };
        launchBoard({ .epoch = epoch });
    }
    void Session::launchBoard(BootTime time)
    {
        auto boot{ std::make_unique<Board>() };
        boot->paired = m_images[0] >= 0;
        auto& shared{ boot->mapping.memory() };
        shared.demo_profile = m_options.demo_profile;
        shared.epoch_ns = time.epoch;
        shared.time_ns = time.device;
        shared.rtc_offset_ns = time.rtc_offset;
        boot->children[0].role = CoreRole::M4;
        boot->children[1].role = boot->paired ? CoreRole::M7 : CoreRole::Host;
        std::vector<char*> arguments{};
        arguments.reserve(m_arguments.size());
        for (auto& argument : m_arguments) {
            arguments.push_back(argument.data());
        }
        for (unsigned i{}; i < boot->children.size(); ++i) {
            if (m_images[i] >= 0) {
                boot->children[i].openEvents();
            }
        }
        try {
            for (unsigned i{}; i < boot->children.size(); ++i) {
                if (m_images[i] < 0) {
                    continue;
                }
                auto& child{ boot->children[i] };
                const auto& events{ child.events };
                child.process.launch(m_images[i],
                                     arguments,
                                     { boot->mapping.fd(), events[0], events[1], events[2], events[3] },
                                     child.role,
                                     boot->children[1 - i].events[2]);
                child.active = true;
            }
        } catch (...) {
            release(shared.closed, 1U);
            for (auto& child : boot->children) {
                child.process.finish(std::chrono::milliseconds{ 0 });
            }
            throw;
        }
        m_board = std::move(boot);
    }
    void Session::start()
    {
        if (m_started || !m_board) {
            throw std::logic_error{ "launch controllers before starting the session once" };
        }
        m_started = true;
        m_running = true;
        try {
            m_worker = std::jthread{ [this](const std::stop_token& stop) {
                try {
                    work(stop);
                } catch (const std::exception& e) {
                    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,modernize-use-std-print)
                    std::fprintf(stderr, "simulation: %s\n", e.what());
                    recordFailure(1);
                }
                finishBoard(false);
                m_running = false;
            } };
        } catch (...) {
            m_running = false;
            throw;
        }
    }
    void Session::recordFailure(int status) noexcept
    {
        if (status && !m_childStatus.load()) {
            m_childStatus = status;
        }
    }
    void Session::finishBoard(bool resetting) noexcept
    {
        if (!m_board) {
            return;
        }
        release(m_board->mapping.memory().closed, 1U);
        for (auto& child : m_board->children) {
            for (int fd : child.events) {
                if (fd >= 0) {
                    notify(fd);
                }
            }
        }
        for (auto& child : m_board->children) {
            const int status{ child.process.finish(resetting ? std::chrono::milliseconds{ 0 }
                                                             : ControllerProcess::SHUTDOWN_GRACE) };
            if (!resetting) {
                recordFailure(status);
            }
            child.active = false;
        }
        if (m_terminal) {
            m_terminal->restore();
        }
    }
    void Session::stop() noexcept
    {
        // Only the worker accesses the current boot while reset can replace its mapping.
        m_worker.request_stop();
        if (m_worker.joinable()) {
            m_worker.join();
        }
        else if (m_board) {
            finishBoard(false);
        }
        m_running = false;
    }
    PlantSnapshot Session::snapshot() const
    {
        const std::scoped_lock lock{ m_snapshotMutex };
        return m_snapshot;
    }
    void Session::work(const std::stop_token& stop)
    {
        const auto epoch{ acquire(m_board->mapping.memory().epoch_ns) };
        std::int64_t rtc_offset{};
        std::optional<Machine::PhysicalState> physical{};
        auto media{ std::make_shared<Media>(m_options.media_directory) };
        std::ofstream trace{};
        if (!m_options.trace_path.empty()) {
            trace.exceptions(std::ios::badbit | std::ios::failbit);
            trace.open(m_options.trace_path);
            trace << "time_ns,port,pin,level\n";
        }
        for (;;) {
            bool reboot{};
            {
                auto& shared{ m_board->mapping.memory() };
                Machine machine{ shared, m_options.profile, {}, media };
                if (physical) {
                    machine.restorePhysicalState(*physical);
                }
                if (trace.is_open()) {
                    machine.enableTrace();
                }
                try {
                    reboot = execute(machine, trace, stop);
                } catch (...) {
                    machine.disconnect();
                    publishSnapshot(machine);
                    throw;
                }
                machine.disconnect();
                publishSnapshot(machine);
                drain_trace(trace, machine);
                if (trace.is_open()) {
                    trace.flush();
                }
                if (reboot) {
                    physical = machine.physicalState();
                    rtc_offset = acquire(shared.rtc_offset_ns);
                }
            }
            if (!reboot || stop.stop_requested() || stop_requested()) {
                break;
            }
            finishBoard(true);
            launchBoard({ .epoch = epoch, .device = physical->time, .rtc_offset = rtc_offset });
        }
    }
    PlantSnapshot Session::publishSnapshot(const Machine& machine)
    {
        auto state{ machine.snapshot() };
        state.published_host_ns = host_now();
        const std::scoped_lock lock{ m_snapshotMutex };
        m_snapshot = state;
        return state;
    }
    void Session::serviceRegisters(Machine& machine, Child& child)
    {
        auto& endpoint{ m_board->mapping.memory().endpoint(child.role) };
        for (unsigned batch{}; batch < REGISTER_BATCH; ++batch) {
            std::array<std::byte, FRAME_BYTES> bytes{};
            std::size_t size{};
            const auto received{ dequeue(endpoint.registers[0], bytes, size) };
            if (received == QueueResult::Empty) {
                break;
            }
            if (received != QueueResult::Success) {
                throw std::runtime_error{ "corrupt hardware queue" };
            }
            auto request{ decode(std::span{ bytes }.first(size)) };
            const auto encoded{ encode(machine.execute(request, child.role)) };
            if (enqueue(endpoint.registers[1], encoded) != QueueResult::Success) {
                throw std::runtime_error{ "hardware reply queue overflow" };
            }
            // FileX can perform sustained I/O on fresh media before the bootstrap
            // thread can sleep. Each complete request/reply proves forward progress.
            child.last_progress = host_now();
            notify(child.events[1]);
        }
    }
    void Session::advanceClock(Machine& machine, Clock& clock, std::uint64_t wall)
    {
        auto& shared{ m_board->mapping.memory() };
        if (machine.leased() || wall < clock.next_wall) {
            return;
        }
        std::array<bool, 2> participating{};
        for (std::size_t i{}; i < participating.size(); ++i) {
            const auto& child{ m_board->children[i] };
            if (!child.active || (child.role == CoreRole::M4 && !acquire(shared.m4_released))) {
                continue;
            }
            const auto& ep{ shared.endpoint(child.role) };
            if (!acquire(ep.client_ready)) {
                return;
            }
            participating[i] = true;
            const auto irq{ acquire(ep.irq_sequence) };
            const auto bell{ acquire(ep.doorbell) };
            if (irq != acquire(ep.irq_ack) || acquire(ep.idle_epoch) != irq + 1U ||
                bell != acquire(ep.doorbell_ack) || bell != acquire(ep.idle_doorbell)) {
                return;
            }
        }
        if (!participating[0] && !participating[1]) {
            return;
        }
        machine.advance(clock.next_tick - machine.time());
        const unsigned flags{ machine.takeInterrupt() };
        const bool tick{ machine.time() == clock.next_tick };
        if (tick) {
            clock.next_tick += TICK_NS;
            clock.next_wall = std::max(clock.next_wall + TICK_NS, wall);
        }
        for (std::size_t i{}; i < participating.size(); ++i) {
            const auto& child{ m_board->children[i] };
            if (!participating[i]) {
                continue;
            }
            auto& ep{ shared.endpoint(child.role) };
            unsigned pending{ child.role == CoreRole::M7 ? (flags >> M7_IRQ_SHIFT)
                                                         : (flags & ((1U << M7_IRQ_SHIFT) - 1U)) };
            if (tick) {
                pending |= 1U;
            }
            if (pending) {
                release(ep.irq_flags, pending);
                release(ep.irq_sequence, acquire(ep.irq_sequence) + 1U);
                notify(child.events[2]);
            }
        }
    }
    const char* Session::Child::timeout(const CoreEndpoint& ep,
                                        const Machine& machine,
                                        std::uint64_t wall) noexcept
    {
        if (!started) {
            started = wall;
            last_progress = wall;
        }
        const auto idle{ acquire(ep.idle_epoch) };
        const auto doorbell{ acquire(ep.doorbell_ack) };
        if (idle != last_idle || doorbell != last_doorbell) {
            last_idle = idle;
            last_doorbell = doorbell;
            last_progress = wall;
        }
        if (!acquire(ep.client_ready)) {
            return wall - started > STARTUP_NS ? "startup" : nullptr;
        }
        const auto heartbeat{ acquire(ep.client_heartbeat) };
        if (heartbeat && wall > heartbeat && wall - heartbeat > HEARTBEAT_NS) {
            return "heartbeat";
        }
        if (role == CoreRole::Host || wall <= last_progress || wall - last_progress <= STARTUP_NS) {
            return nullptr;
        }
        const auto irq{ acquire(ep.irq_sequence) };
        const bool pending{ irq != acquire(ep.irq_ack) || idle != irq + 1U ||
                            acquire(ep.idle_doorbell) != acquire(ep.doorbell) || machine.leased(role) };
        return pending ? "progress" : nullptr;
    }

    std::optional<int> Session::Child::outcome(SharedMemory& shared,
                                               const Machine& machine,
                                               std::uint64_t wall) noexcept
    {
        auto& ep{ shared.endpoint(role) };
        const auto status{ process.poll() };
        if (role != CoreRole::Host && acquire(ep.closed)) {
            // Client-detected link failures survive a successful runtime exit.
            if (!status) {
                process.finish(std::chrono::milliseconds{ 0 });
            }
            return std::max(status.value_or(1), 1);
        }
        if (status || (role == CoreRole::M4 && !acquire(shared.m4_released))) {
            return status;
        }
        const auto* reason{ timeout(ep, machine, wall) };
        if (!reason) {
            return std::nullopt;
        }
        const char* name{ "controller" };
        if (role == CoreRole::M4) {
            name = "M4";
        }
        else if (role == CoreRole::M7) {
            name = "M7";
        }
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,modernize-use-std-print)
        std::fprintf(stderr,
                     "simulation: %s %s timeout (IRQ %u, ack %u, idle %u; doorbell %u, ack %u, "
                     "idle %u; register requests %u, replies %u; lease %u)\n",
                     name,
                     reason,
                     acquire(ep.irq_sequence),
                     acquire(ep.irq_ack),
                     acquire(ep.idle_epoch),
                     acquire(ep.doorbell),
                     acquire(ep.doorbell_ack),
                     acquire(ep.idle_doorbell),
                     acquire(ep.registers[0].written),
                     acquire(ep.registers[1].written),
                     static_cast<unsigned>(machine.leased(role)));
        release(ep.closed, 1U);
        process.finish(std::chrono::milliseconds{ 0 });
        return 1;
    }

    void Session::monitor(Machine& machine, Child& child, std::uint64_t wall)
    {
        if (!child.active) {
            return;
        }
        auto& shared{ m_board->mapping.memory() };
        const auto status{ child.outcome(shared, machine, wall) };
        if (!status) {
            return;
        }
        child.active = false;
        machine.coreLost(child.role);
        release(shared.endpoint(child.role).closed, 1U);
        recordFailure(*status);
        if (child.role == CoreRole::M7) {
            if (m_terminal) {
                m_terminal->restore();
            }
            // The live M4 retains time to detect peer loss and inhibit motion itself.
            m_board->survivor_deadline = wall + STARTUP_NS;
            if (*status != 0) {
                constexpr auto detection_window{ 2 * icc::ConnectionOptions::DEFAULT_TIMEOUT };
                m_board->survivor_device_deadline =
                  machine.time() +
                  static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(detection_window).count());
            }
        }
    }

    void Session::Board::waitForEvents() const
    {
        // Eventfd wakeups are independent of simulation time, including while a lease is held.
        std::array<pollfd, 4> wakeups{};
        unsigned count{};
        for (const auto& child : children) {
            if (child.active) {
                wakeups[count++] = { .fd = child.events[0], .events = POLLIN, .revents = 0 };
                wakeups[count++] = { .fd = child.events[3], .events = POLLIN, .revents = 0 };
            }
        }
        if (poll(wakeups.data(), count, 1) > 0) {
            for (const auto& wake : wakeups) {
                if (wake.revents & POLLIN) {
                    wait_notification(wake.fd, std::chrono::milliseconds{ 0 });
                }
            }
        }
    }

    bool Session::execute(Machine& machine, std::ofstream& trace, const std::stop_token& stop)
    {
        auto& shared{ m_board->mapping.memory() };
        pnm::msg::Bus bus{};
        pnm::coro::Context context{};
        SharedTransport transport{ shared, 0, context };
        std::jthread runner{ [&](const std::stop_token& token) {
            std::stop_callback stop_context{ token, [&] { context.stop(); } };
            context.run();
        } };
        icc::Bridge bridge{
            bus, context, transport, { .heartbeat = BRIDGE_HEARTBEAT, .timeout = BRIDGE_TIMEOUT }
        };
        bridge.registerServices<Catalog>(Provider::Machine);
        auto service{ bus.service<^^Catalog::control>().serve([&](const Packet& request) {
            Packet q{ request };
            q.session = shared.session;
            q.sequence = 0;
            // Simulator controls never masquerade as HAL register writes.
            if (q.operation != Operation::State && q.operation != Operation::Fault &&
                q.operation != Operation::Power && q.operation != Operation::Hello) {
                return Packet{ .operation = q.operation, .status = EINVAL };
            }
            return machine.execute(q);
        }) };
        bool bridge_started{};
        const auto& control{ shared.incoming[0][std::to_underlying(icc::Lane::Urgent)] };
        Clock clock{ .next_tick = machine.time() + TICK_NS, .next_wall = host_now() };
        std::uint64_t last_snapshot{};
        while (!stop.stop_requested() && !stop_requested() && !acquire(shared.closed) &&
               !acquire(shared.reset_requested)) {
            const auto wall{ host_now() };
            release(shared.server_heartbeat, wall);
            for (auto& child : m_board->children) {
                if (child.active) {
                    serviceRegisters(machine, child);
                }
            }
            if (!bridge_started && acquire(control.written) != acquire(control.read)) {
                bridge.start();
                bridge_started = true;
            }
            service.poll();
            for (auto& child : m_board->children) {
                monitor(machine, child, wall);
            }
            if (std::ranges::none_of(m_board->children, [](const auto& child) { return child.active; })) {
                break;
            }
            if (m_board->survivorExpired(machine, wall)) {
                recordFailure(1);
                break;
            }
            advanceClock(machine, clock, wall);
            if (wall - last_snapshot >= SNAPSHOT_NS) {
                bus.topic<^^Catalog::state>().publish(publishSnapshot(machine));
                last_snapshot = wall;
            }
            drain_trace(trace, machine);
            m_board->waitForEvents();
        }
        const bool reset{ m_board->paired && acquire(shared.reset_requested) != 0 };
        if (reset) {
            machine.coreLost(CoreRole::M4);
        }
        bridge.stop(BRIDGE_STOP);
        return reset;
    }
}
