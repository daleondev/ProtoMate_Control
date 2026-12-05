#include "Machine.hpp"
#include "hal/devices/util/Tmc2209Protocol.hpp"
#include "hal/drivers/itf/ITimer.hpp"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>

namespace simulation
{
    namespace
    {
        namespace tmc = hal::device::util::tmc2209;
        constexpr std::int64_t ENCODER_COUNTS_PER_REVOLUTION{ 1600 };
        constexpr double DEGREES_PER_REVOLUTION{ 360.0 }, ENCODER_ROUNDING_TOLERANCE{ 1e-9 };
        constexpr double FULL_STEP_DEGREES{ 1.8 };
        constexpr unsigned ELECTRICAL_PHASE_STEPS{ 1024 }, INDEX_HIGH_STEPS{ 256 };
        constexpr unsigned ENCODER_A_PIN{ pin(1, 4) }, ENCODER_B_PIN{ pin(0, 7) }, ENCODER_Z_PIN{ pin(6, 7) };
        constexpr std::uint64_t DIRECTION_MARGIN_NS{ 5000 }, MINIMUM_PULSE_HIGH_NS{ 2500 };
        constexpr std::size_t PUBLICATION_CUT_ARGUMENT{ 5 };
        constexpr double MAX_SHAFT_SLIP_DEGREES{ 36000 };
        constexpr std::uint32_t MIN_PUBLICATION_LEAD{ 20'000 };
        std::int64_t encoder(double degrees)
        {
            return static_cast<std::int64_t>(
              std::floor((degrees * double(ENCODER_COUNTS_PER_REVOLUTION) / DEGREES_PER_REVOLUTION) +
                         ENCODER_ROUNDING_TOLERANCE));
        }
    }
    Machine::Machine(SharedMemory& memory,
                     Profile profile,
                     const std::filesystem::path& media,
                     std::shared_ptr<Media> retained_media)
      : m_memory{ memory }
      , m_profile{ profile }
      , m_kinematics{ profile }
      , m_contacts{ profile }
      , m_time{ acquire(memory.time_ns) }
      , m_stepClock{ m_time }
      , m_edgeEpoch{ m_time }
      , m_media{ retained_media ? std::move(retained_media) : std::make_shared<Media>(media) }
      , m_peripherals{ m_memory,
                       [this](unsigned index, bool high, std::uint64_t time) { output(index, high, time); } }
    {
        m_profile.validate();
        output(ENABLE_PIN, true, m_time);
        m_step.trace_edges = false;
        m_step.interrupt = [this] {
            m_interrupt |= 2U;
            m_step.yield_requested = true;
        };
        m_step.edge_callback = [this](const auto& value) { edge(value); };
        sensors();
        publish();
    }
    void Machine::record(std::uint64_t time, unsigned index, bool high) noexcept
    {
        if (!m_traceEnabled) {
            return;
        }
        if (m_traceCount == m_trace.size()) {
            m_traceOverflow = true;
            return;
        }
        m_trace[m_traceCount++] = { .time_ns = time, .pin = index, .high = high };
    }
    void Machine::input(unsigned index, bool value)
    {
        if (acquire(m_memory.gpio[index]) != std::uint32_t(value)) {
            record(m_time, index, value);
            release(m_memory.gpio[index], std::uint32_t(value));
            m_interrupt |= 4U;
            m_step.yield_requested = true;
        }
    }
    void Machine::sensors()
    {
        const auto joints{ m_kinematics.joints(m_shaft) };
        for (unsigned i{}; i < 3; ++i) {
            m_reference[i] = m_contacts.update(i, joints[i]);
            input(REF_PINS[i],
                  m_reference[i] || m_fault[i] == Fault::ReferenceStuck ||
                    m_fault[i] == Fault::ReferenceDisconnected);
            input(ALARM_PINS[i], m_fault[i] == Fault::DriverAlarm);
            if (i) {
                auto status{ m_tmc->getRegister(i - 1, tmc::DRV_STATUS) };
                status = m_fault[i] == Fault::DriverAlarm ? (status | (1U << 2)) : (status & ~(1U << 2));
                m_tmc->setRegister(i - 1, tmc::DRV_STATUS, status);
            }
        }
        const auto count{ encoder(m_shaft[0]) };
        const auto phase{ static_cast<unsigned>((count % 4 + 4) % 4) };
        if (m_fault[0] != Fault::EncoderDisconnected) {
            if (m_encoderRunning) {
                m_encoderCount += count - m_encoderLast;
            }
            // A/B are decoded locally by the emulated hardware counter; only Z is an EXTI source.
            release(m_memory.gpio[ENCODER_A_PIN], std::uint32_t(phase == 1 || phase == 2));
            release(m_memory.gpio[ENCODER_B_PIN], std::uint32_t(phase == 2 || phase == 3));
            input(ENCODER_Z_PIN,
                  ((count % ENCODER_COUNTS_PER_REVOLUTION + ENCODER_COUNTS_PER_REVOLUTION) %
                   ENCODER_COUNTS_PER_REVOLUTION) < 4);
        }
        m_encoderLast = count;
        release(m_memory.encoder_count, std::bit_cast<std::uint64_t>(m_encoderCount));
        for (unsigned i{ 1 }; i < 3; ++i) {
            const auto phase_steps{ static_cast<std::int64_t>(
              std::floor(m_electrical[i] / FULL_STEP_DEGREES * double(tmc::MAX_MICROSTEPS))) };
            const auto phase256{ static_cast<unsigned>(
              (phase_steps % ELECTRICAL_PHASE_STEPS + ELECTRICAL_PHASE_STEPS) % ELECTRICAL_PHASE_STEPS) };
            m_tmc->setRegister(i - 1, tmc::MSCNT, phase256);
            input(INDEX_PINS[i - 1], phase256 < INDEX_HIGH_STEPS);
        }
    }
    void Machine::output(unsigned index, bool high, std::uint64_t time)
    {
        if (m_driveInhibited && index == ENABLE_PIN && !high) {
            return;
        }
        if (acquire(m_memory.gpio[index]) == std::uint32_t(high)) {
            return;
        }
        for (unsigned i{}; i < 3; ++i) {
            if (index == DIR_PINS[i]) {
                if (acquire(m_memory.gpio[STEP_PINS[i]]) ||
                    (m_rise[i] && time - m_rise[i] < DIRECTION_MARGIN_NS)) {
                    ++m_rejectedPulses[i];
                    m_pendingStep[i] = false;
                }
                m_directionTime[i] = time;
            }
        }
        m_outputs[index] = high;
        record(time, index, high);
        release(m_memory.gpio[index], std::uint32_t(high));
        if (index == ENABLE_PIN && high) {
            m_pendingStep = {};
        }
        for (unsigned i{}; i < 3; ++i) {
            if (index == STEP_PINS[i]) {
                stepEdge(i, high, time);
            }
        }
    }
    void Machine::edge(const hal::util::SimulatedStepHardware::Edge& edge)
    {
        output(STEP_PINS[edge.axis], edge.high, m_edgeEpoch + (edge.tick * hal::util::STEP_TICK_NS));
    }
    void Machine::stepEdge(unsigned axis, bool high, std::uint64_t t)
    {
        if (!high) {
            if (!m_pendingStep[axis]) {
                return;
            }
            m_pendingStep[axis] = false;
            if (t < m_rise[axis] || t - m_rise[axis] < MINIMUM_PULSE_HIGH_NS) {
                ++m_rejectedPulses[axis];
                return;
            }
            if (!m_power || m_outputs[ENABLE_PIN] || m_fault[axis] == Fault::DriverAlarm) {
                return;
            }
            // An ideal accepted pulse advances mechanics after its minimum high time.
            // Timing violations do not invent an ALARM output on the physical driver.
            const int direction{ m_pendingDirection[axis] };
            const double delta{ direction * FULL_STEP_DEGREES / m_pendingResolution[axis] };
            m_steps[axis] += direction;
            m_electrical[axis] += delta;
            if (m_fault[axis] != Fault::LostStep) {
                m_shaft[axis] += delta;
            }
            const auto previous{ m_time };
            m_time = t;
            sensors();
            m_time = previous;
            return;
        }
        m_rise[axis] = t;
        m_pendingStep[axis] = false;
        if (!m_power || m_outputs[ENABLE_PIN] || m_fault[axis] == Fault::DriverAlarm) {
            return;
        }
        if (t < m_directionTime[axis] || t - m_directionTime[axis] < DIRECTION_MARGIN_NS) {
            ++m_rejectedPulses[axis];
            return;
        }
        unsigned resolution{ m_profile.dm542_microsteps };
        if (axis) {
            resolution = m_tmc->microsteps(axis - 1);
        }
        m_pendingDirection[axis] = m_outputs[DIR_PINS[axis]] ? 1 : -1;
        m_pendingResolution[axis] = resolution;
        m_pendingStep[axis] = true;
        sensors();
    }
    void Machine::advance(std::uint64_t nanoseconds)
    {
        if (leased() || m_disconnected) {
            return;
        }
        if (nanoseconds > UINT64_MAX - m_time) {
            throw std::overflow_error{ "simulation time overflow" };
        }
        const auto end{ m_peripherals.deadline(m_time, m_time + nanoseconds) };
        if (m_step.registers.running) {
            const auto before{ m_step.elapsed };
            m_edgeEpoch = m_stepClock - (before * hal::util::STEP_TICK_NS);
            m_step.yield_requested = false;
            m_step.advance((end - m_stepClock) / hal::util::STEP_TICK_NS);
            m_stepClock += (m_step.elapsed - before) * hal::util::STEP_TICK_NS;
            m_time = m_step.yield_requested ? m_stepClock : end;
        }
        else {
            m_time = end;
        }
        publish();
    }
    void Machine::publish()
    {
        const auto sample{ m_step.sample() };
        release(m_memory.time_ns, m_time);
        release(m_memory.step_sample[0], sample.tick);
        release(m_memory.step_sample[1], std::uint32_t(sample.running));
        release(m_memory.step_sample[2], std::uint32_t(sample.error));
        for (unsigned i{}; i < 3; ++i) {
            const auto& c{ sample.channels[i] };
            const auto offset{ step_wire::HEADER_WORDS + (i * step_wire::CHANNEL_WORDS) };
            release(m_memory.step_sample[offset], c.tick);
            release(m_memory.step_sample[offset + 1], c.compare);
            release(m_memory.step_sample[offset + 2], c.remaining);
            release(m_memory.step_sample[offset + 3], std::uint32_t(c.target));
            release(m_memory.step_sample[offset + 4], std::uint32_t(c.transfer_complete));
            release(m_memory.step_sample[offset + step_wire::PENDING_FIELD],
                    std::uint32_t(c.compare_pending));
            release(m_memory.step_sample[offset + step_wire::HIGH_FIELD], std::uint32_t(c.high));
        }
        m_interrupt |= m_peripherals.advance(m_time);
        ++m_sequence;
    }
    PlantSnapshot Machine::snapshot() const
    {
        PlantSnapshot result{ .time_ns = m_time,
                              .sequence = m_sequence,
                              .session = m_memory.session,
                              .shaft_degrees = m_shaft,
                              .accepted_steps = m_steps };
        result.joints = m_kinematics.joints(m_shaft);
        result.tcp_mm = Kinematics::tcp(m_profile, result.joints);
        for (unsigned i{}; i < 3; ++i) {
            if (acquire(m_memory.gpio[REF_PINS[i]])) {
                result.references |= 1U << i;
            }
            if (m_fault[i] != Fault::None) {
                result.faults |= 1U << i;
            }
        }
        result.enabled = !m_outputs[ENABLE_PIN];
        result.powered = m_power;
        result.connected = !m_disconnected && acquire(m_memory.endpoint(CoreRole::M7).client_ready) != 0;
        return result;
    }
    Machine::PhysicalState Machine::physicalState() const
    {
        return { .time = m_time,
                 .shaft = m_shaft,
                 .electrical = m_electrical,
                 .steps = m_steps,
                 .rejected = m_rejectedPulses,
                 .faults = m_fault,
                 .drivers = m_tmc,
                 .powered = m_power };
    }

    void Machine::restorePhysicalState(const PhysicalState& state)
    {
        m_time = state.time;
        m_stepClock = state.time;
        m_edgeEpoch = state.time;
        m_shaft = state.shaft;
        m_electrical = state.electrical;
        m_steps = state.steps;
        m_rejectedPulses = state.rejected;
        m_fault = state.faults;
        m_tmc = state.drivers;
        m_power = state.powered;
        for (unsigned i{}; i < m_fault.size(); ++i) {
            m_step.hold_dma[i] = m_fault[i] == Fault::DmaDelay;
        }
        m_step.interrupts_enabled =
          std::ranges::none_of(m_fault, [](auto f) { return f == Fault::InterruptDelay; });
        sensors();
        publish();
    }

    void Machine::coreLost(CoreRole role) noexcept
    {
        m_leases[role == CoreRole::M4 ? 0 : 1] = false;
        if (role == CoreRole::M4) {
            m_driveInhibited = true;
            inhibitDrive();
            m_peripherals.stop(m_time, role);
            publish();
        }
    }

    void Machine::inhibitDrive() noexcept
    {
        // Withdraw drive before forcing STEP low: cleanup must not invent a
        // final mechanical step from a half-finished pulse.
        m_pendingStep = {};
        if (!m_outputs[ENABLE_PIN]) {
            record(m_time, ENABLE_PIN, true);
        }
        m_outputs[ENABLE_PIN] = 1;
        release(m_memory.gpio[ENABLE_PIN], 1U);
        m_edgeEpoch = m_time - (m_step.elapsed * hal::util::STEP_TICK_NS);
        m_step.stop();
        for (const auto index : STEP_PINS) {
            output(index, false, m_time);
        }
    }

    void Machine::disconnect() noexcept
    {
        if (m_disconnected) {
            return;
        }
        m_disconnected = true;
        inhibitDrive();
        m_peripherals.stop(m_time);
        m_leases = {};
        publish();
        m_interrupt = 0;
    }
    bool Machine::stepCommand(const Packet& q, Packet& r)
    {
        const auto axis{ q.arguments[0] };
        switch (q.operation) {
            case Operation::Reset:
                m_pendingStep = {};
                m_edgeEpoch = m_time - (m_step.elapsed * hal::util::STEP_TICK_NS);
                m_step.stop();
                m_step.reset();
                break;
            case Operation::Start:
                if (axis > UINT32_MAX) {
                    r.status = EINVAL;
                    break;
                }
                m_stepClock = m_time;
                m_step.start(static_cast<std::uint32_t>(axis));
                break;
            case Operation::Guard:
                if (axis > UINT32_MAX) {
                    r.status = EINVAL;
                    break;
                }
                m_step.guard(static_cast<std::uint32_t>(axis));
                break;
            case Operation::Watch:
                if (axis > 1) {
                    r.status = EINVAL;
                    break;
                }
                m_step.completionWatch(axis != 0);
                break;
            case Operation::Sample:
                break;
            case Operation::Arm:
                if (axis >= 3 || q.arguments[1] > UINT32_MAX ||
                    q.arguments[2] > hal::util::STEP_BUFFER_EDGES || q.arguments[2] == 0 ||
                    !m_step.arm(axis,
                                static_cast<std::uint32_t>(q.arguments[1]),
                                static_cast<std::uint32_t>(q.arguments[2]))) {
                    r.status = EINVAL;
                }
                break;
            case Operation::Acknowledge:
                if (axis < 3) {
                    m_step.acknowledge(axis);
                }
                else {
                    r.status = EINVAL;
                }
                break;
            case Operation::FinishAxis:
                if (axis < 3) {
                    m_step.finishAxis(axis);
                }
                else {
                    r.status = EINVAL;
                }
                break;
            case Operation::StopAxis:
                if (axis < 3) {
                    m_step.stopAxis(axis);
                }
                else {
                    r.status = EINVAL;
                }
                break;
            case Operation::Stop:
                m_step.stop();
                break;
            default:
                return false;
        }
        return true;
    }
    bool Machine::gpioCommand(const Packet& q, Packet& r)
    {
        const auto axis{ q.arguments[0] };
        switch (q.operation) {
            case Operation::GpioConfigure:
                if (axis >= m_outputs.size()) {
                    r.status = EINVAL;
                    break;
                }
                m_isOutput[axis] = q.arguments[1] != 0;
                if (m_isOutput[axis]) {
                    output(static_cast<unsigned>(axis), q.arguments[2] != 0, m_time);
                }
                else {
                    sensors();
                }
                break;
            case Operation::GpioRead:
                if (axis < m_outputs.size()) {
                    r.arguments[0] = acquire(m_memory.gpio[axis]);
                }
                else {
                    r.status = EINVAL;
                }
                break;
            case Operation::GpioWrite:
                if (axis >= m_outputs.size()) {
                    r.status = EINVAL;
                    break;
                }
                output(static_cast<unsigned>(axis), q.arguments[1] != 0, m_time);
                break;
            case Operation::EncoderRun:
                if (axis > 1) {
                    r.status = EINVAL;
                    break;
                }
                m_encoderRunning = axis != 0;
                m_encoderLast = encoder(m_shaft[0]);
                break;
            case Operation::EncoderRead:
                r.arguments[0] = std::bit_cast<std::uint64_t>(m_encoderCount);
                break;
            case Operation::EncoderReset:
                m_encoderCount = std::bit_cast<std::int64_t>(axis);
                release(m_memory.encoder_count, axis);
                break;
            default:
                return false;
        }
        return true;
    }
    bool Machine::validFuturePublication(const Packet& q, std::span<const std::byte> bytes) const
    {
        const auto axis{ q.arguments[0] };
        const auto bank{ q.arguments[1] };
        const auto cut{ std::uint32_t(q.arguments[PUBLICATION_CUT_ARGUMENT]) };
        const auto future{ [cut](std::uint32_t tick) {
            const auto distance{ hal::util::step_distance(cut, tick) };
            return tick == hal::util::STEP_PARK || (distance && distance < hal::util::STEP_HORIZON);
        } };
        const auto lead{ hal::util::step_distance(m_step.registers.tick, cut) };
        if (q.arguments[PUBLICATION_CUT_ARGUMENT] > UINT32_MAX || lead < MIN_PUBLICATION_LEAD ||
            lead >= hal::util::STEP_HORIZON) {
            return false;
        }
        // A parked, LOW channel may rebase its pulse buffers
        // before a future Arm. Active DMA still protects every
        // already committed entry, including its prefetched word.
        for (unsigned i{ 0 }; m_step.active[axis] && i < m_step.entries[axis]; ++i) {
            const auto previous{ m_step.memory[axis][bank][i] };
            const auto replacement{ std::uint32_t(get(bytes, static_cast<std::size_t>(i) * 4, 4)) };
            if (previous != replacement && (!future(previous) || !future(replacement))) {
                return false;
            }
        }
        return true;
    }
    void Machine::retargetCommand(const Packet& q, Packet& r)
    {
        const auto axis{ q.arguments[0] };
        if (axis >= 3 || q.arguments[1] > UINT32_MAX || q.arguments[2] > UINT32_MAX) {
            r.status = EINVAL;
            return;
        }
        const auto cut{ std::uint32_t(q.arguments[2]) };
        const auto future{ [cut](std::uint32_t tick) {
            const auto distance{ hal::util::step_distance(cut, tick) };
            return tick == hal::util::STEP_PARK || (distance && distance < hal::util::STEP_HORIZON);
        } };
        const auto lead{ hal::util::step_distance(m_step.registers.tick, cut) };
        if (lead < MIN_PUBLICATION_LEAD || lead >= hal::util::STEP_HORIZON ||
            !future(m_step.registers.channels[axis].compare) || !future(std::uint32_t(q.arguments[1]))) {
            r.status = EINVAL;
        }
        else {
            m_step.retarget(axis, std::uint32_t(q.arguments[1]));
        }
    }
    bool Machine::publicationCommand(const Packet& q, Packet& r)
    {
        const auto axis{ q.arguments[0] };
        switch (q.operation) {
            case Operation::PublishFuture:
            case Operation::Publish: {
                const auto bank{ q.arguments[1] };
                const auto slot{ q.arguments[2] };
                if (axis >= 3 || bank >= 2 || slot >= BULK_COUNT ||
                    acquire(m_memory.bulk_generation[slot]) != q.arguments[3]) {
                    r.status = EINVAL;
                    break;
                }
                if (q.operation == Operation::Publish && m_step.active[axis] &&
                    m_step.registers.channels[axis].target == bank) {
                    r.status = EBUSY;
                    break;
                }
                const auto bytes{ std::span{ m_memory.bulk[slot] }.first(sizeof(hal::util::StepBuffer)) };
                if (checksum(bytes) != q.arguments[4]) {
                    r.status = EILSEQ;
                    break;
                }
                if (q.operation == Operation::PublishFuture) {
                    if (!validFuturePublication(q, bytes)) {
                        r.status = EINVAL;
                    }
                    if (r.status) {
                        break;
                    }
                }
                for (std::size_t i{}; i < hal::util::STEP_BUFFER_EDGES; ++i) {
                    m_step.memory[axis][bank][i] =
                      static_cast<std::uint32_t>(get(bytes, i * wire::U32_BYTES, wire::U32_BYTES));
                }
                break;
            }
            case Operation::Retarget:
                retargetCommand(q, r);
                break;
            default:
                return false;
        }
        return true;
    }
    bool Machine::driverCommand(const Packet& q, Packet& r)
    {
        const auto axis{ q.arguments[0] };
        switch (q.operation) {
            case Operation::Uart:
                uartCommand(q, r);
                break;
            case Operation::Fault:
                faultCommand(q, r);
                break;
            case Operation::Power:
                if (axis > 1) {
                    r.status = EINVAL;
                    break;
                }
                m_power = axis != 0;
                // This is the motor supply, not an MCU reset or an enable
                // command. Controller counters, GPIO and driver logic remain
                // live. A pulse spanning a supply loss cannot move the plant.
                if (!m_power) {
                    m_pendingStep = {};
                }
                break;
            default:
                return false;
        }
        return true;
    }
    bool Machine::systemCommand(const Packet& q, Packet& r, CoreRole role)
    {
        switch (q.operation) {
            case Operation::Hello:
                r.arguments = { VERSION, hal::util::STEP_TICK_NS, 3, m_profile.dm542_microsteps };
                break;
            case Operation::Begin:
                m_leases[role == CoreRole::M4 ? 0 : 1] = true;
                break;
            case Operation::End:
                m_leases[role == CoreRole::M4 ? 0 : 1] = false;
                break;
            case Operation::State: {
                const auto s{ snapshot() };
                r.arguments[0] = s.references;
                r.arguments[1] = s.faults;
                r.arguments[2] = s.enabled;
                r.arguments[3] = s.powered;
                for (unsigned i{}; i < 3; ++i) {
                    put(r.data,
                        static_cast<std::size_t>(i) * state_wire::VALUE_BYTES,
                        std::bit_cast<std::uint64_t>(s.shaft_degrees[i]),
                        state_wire::VALUE_BYTES);
                    put(r.data,
                        state_wire::JOINT + (std::size_t(i) * state_wire::VALUE_BYTES),
                        std::bit_cast<std::uint64_t>(s.joints[i]),
                        state_wire::VALUE_BYTES);
                    put(r.data,
                        state_wire::TCP + (std::size_t(i) * state_wire::VALUE_BYTES),
                        std::bit_cast<std::uint64_t>(s.tcp_mm[i]),
                        state_wire::VALUE_BYTES);
                }
                for (unsigned i{}; i < 3; ++i) {
                    put(r.data,
                        state_wire::REJECTED + (std::size_t(i) * state_wire::VALUE_BYTES),
                        m_rejectedPulses[i],
                        state_wire::VALUE_BYTES);
                }
                r.size = state_wire::BYTES;
                break;
            }
            case Operation::Shutdown:
                disconnect();
                release(m_memory.closed, 1U);
                break;
            case Operation::PwmConfigure:
            case Operation::PwmStart:
            case Operation::PwmStop:
            case Operation::TimerConfigure:
            case Operation::TimerRead:
            case Operation::TimerStart:
            case Operation::TimerStop:
                m_peripherals.execute(q, r, m_time, role);
                break;
            case Operation::MediaInfo:
            case Operation::MediaFlush:
            case Operation::MediaRead:
            case Operation::MediaWrite:
            case Operation::MediaErase:
                m_media->execute(q, r);
                break;
            default:
                return false;
        }
        return true;
    }
    void Machine::uartCommand(const Packet& q, Packet& r)
    {
        const auto axis{ q.arguments[0] };
        if (q.size > tmc::FRAME_BYTES || axis > tmc::FRAME_BYTES) {
            r.status = EINVAL;
            return;
        }
        std::array<std::uint8_t, tmc::FRAME_BYTES> tx{};
        std::array<std::uint8_t, tmc::FRAME_BYTES> rx{};
        for (unsigned i{}; i < q.size; ++i) {
            tx[i] = std::to_integer<std::uint8_t>(q.data[i]);
        }
        const auto result{ m_tmc->exchange(
          std::span{ tx }.first(q.size), std::span{ rx }.first(axis), tmc::TRANSACTION_TIMEOUT) };
        if (!result) {
            r.status = static_cast<std::uint32_t>(result.error().value());
        }
        else {
            r.size = static_cast<std::uint32_t>(axis);
            for (unsigned i{}; i < r.size; ++i) {
                r.data[i] = std::byte{ rx[i] };
            }
            if (q.size >= 2 && tx[1] < 2 && m_fault[tx[1] + 1] == Fault::UartCorrupt && r.size) {
                r.data[r.size - 1] ^= std::byte{ 1 };
            }
        }
    }
    void Machine::faultCommand(const Packet& q, Packet& r)
    {
        const auto axis{ q.arguments[0] };
        if (axis >= 3 || q.arguments[1] > std::to_underlying(Fault::UartCorrupt)) {
            r.status = EINVAL;
            return;
        }
        if ((q.arguments[1] == std::to_underlying(Fault::EncoderDisconnected) && axis != 0) ||
            ((q.arguments[1] == std::to_underlying(Fault::UartDisconnected) ||
              q.arguments[1] == std::to_underlying(Fault::UartCorrupt)) &&
             axis == 0)) {
            r.status = EINVAL;
            return;
        }
        if (q.arguments[1] == std::to_underlying(Fault::ShaftSlip)) {
            const auto slip{ std::bit_cast<double>(q.arguments[2]) };
            if (!std::isfinite(slip) || std::abs(slip) > MAX_SHAFT_SLIP_DEGREES) {
                r.status = EINVAL;
                return;
            }
            m_shaft[axis] += slip;
        }
        m_fault[axis] = static_cast<Fault>(q.arguments[1]);
        m_step.interrupts_enabled =
          std::ranges::none_of(m_fault, [](Fault f) { return f == Fault::InterruptDelay; });
        if (axis) {
            m_tmc->setConnected(static_cast<unsigned>(axis - 1), m_fault[axis] != Fault::UartDisconnected);
        }
        m_step.hold_dma[axis] = m_fault[axis] == Fault::DmaDelay;
        sensors();
    }
    namespace
    {
        bool owns_register(CoreRole role, const Packet& q) noexcept
        {
            if (role == CoreRole::Host) {
                return true;
            }
            const auto resource{ q.arguments[0] };
            switch (q.operation) {
                case Operation::Begin:
                case Operation::End:
                case Operation::Hello:
                    return true;
                case Operation::GpioConfigure:
                case Operation::GpioWrite:
                case Operation::GpioRead: {
                    constexpr std::array feedback_and_bus{
                        ENCODER_A_PIN, ENCODER_B_PIN, ENCODER_Z_PIN, pin(5, 6)
                    };
                    const bool motor_pin{ resource == ENABLE_PIN ||
                                          std::ranges::contains(feedback_and_bus, resource) ||
                                          std::ranges::contains(STEP_PINS, resource) ||
                                          std::ranges::contains(DIR_PINS, resource) ||
                                          std::ranges::contains(REF_PINS, resource) ||
                                          std::ranges::contains(ALARM_PINS, resource) ||
                                          std::ranges::contains(INDEX_PINS, resource) };
                    return motor_pin == (role == CoreRole::M4);
                }
                case Operation::TimerConfigure:
                case Operation::TimerStart:
                case Operation::TimerStop:
                case Operation::TimerRead:
                    // The runtime timers on the board are TIM5 for IO and TIM12 for UI.
                    return (resource == std::to_underlying(hal::timer::Peripheral::Tim12) ||
                            resource == std::to_underlying(hal::timer::Peripheral::Tim8))
                             ? role == CoreRole::M7
                             : role == CoreRole::M4;
                case Operation::MediaInfo:
                case Operation::MediaFlush:
                case Operation::MediaRead:
                case Operation::MediaWrite:
                case Operation::MediaErase:
                    return role == CoreRole::M7;
                case Operation::Fault:
                case Operation::Power:
                case Operation::State:
                case Operation::Shutdown:
                    // Only the simulator's separate control link owns machine operations.
                    return false;
                default:
                    return role == CoreRole::M4;
            }
        }
    }

    Packet Machine::execute(const Packet& q, CoreRole role)
    {
        auto& cache{ m_requests[role == CoreRole::M4 ? 0 : 1] };
        Packet r{ q };
        r.status = 0;
        r.time_ns = m_time;
        r.size = 0;
        if (m_disconnected && q.operation != Operation::State) {
            r.status = ENOTCONN;
            return r;
        }
        if (q.status || q.size > PAYLOAD_BYTES) {
            r.status = EINVAL;
            return r;
        }
        if (q.session != m_memory.session) {
            r.status = ESTALE;
            return r;
        }
        if (!owns_register(role, q)) {
            r.status = EPERM;
            return r;
        }
        if (q.sequence && q.sequence == cache.sequence) {
            if (encode(q) == encode(cache.command)) {
                return cache.reply;
            }
            r.status = EILSEQ;
            return r;
        }
        if (q.sequence && q.sequence < cache.sequence) {
            r.status = ESTALE;
            return r;
        }
        try {
            if (!(stepCommand(q, r) || gpioCommand(q, r) || publicationCommand(q, r) || driverCommand(q, r) ||
                  systemCommand(q, r, role))) {
                r.status = ENOTSUP;
            }
        } catch (const std::exception&) {
            r.status = EINVAL;
        }
        publish();
        r.time_ns = m_time;
        if (q.sequence) {
            cache.sequence = q.sequence;
            cache.command = q;
            cache.reply = r;
        }
        return r;
    }
}
