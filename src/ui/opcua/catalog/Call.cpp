#include "Call.hpp"
#include "Wire.hpp"
#include "ui/app/Services.hpp"
#include <algorithm>

namespace ui::opcua::catalog
{
    namespace
    {
        bool same(const services::Command& a, const services::Command& b)
        {
            return a.kind == b.kind && a.axis == b.axis && a.position == b.position && a.speed == b.speed &&
                   a.acceleration == b.acceleration && a.deceleration == b.deceleration && a.jerk == b.jerk &&
                   a.timeout == b.timeout && a.duration == b.duration && a.latch == b.latch &&
                   a.buffer == b.buffer && a.continuous == b.continuous && a.confirmed == b.confirmed &&
                   a.job == b.job;
        }
        template<std::size_t N, std::size_t M>
        void copy(std::array<char, N>& out, const std::array<char, M>& in)
        {
            const auto end = std::ranges::find(in, '\0');
            const auto length = std::min(N - 1, static_cast<std::size_t>(end - in.begin()));
            std::copy_n(in.begin(), length, out.begin());
            out[length] = 0;
        }
    }
    std::uint64_t Call::begin()
    {
        if (m_services.remoteAuthorized(m_session.source))
            return m_session.source;
        const auto source{ m_services.openRemote() };
        if (!source)
            check(UA_STATUSCODE_BADUSERACCESSDENIED);
        m_session.source = source;
        m_session.lastRequest = 0;
        m_session.next = 0;
        m_session.previous = {};
        return source;
    }
    bool Call::heartbeat(std::uint64_t generation, const std::array<std::uint64_t, 8>& held)
    {
        if (!generation || generation != m_session.source)
            check(UA_STATUSCODE_BADINVALIDSTATE);
        std::array<std::uint64_t, 8> active{};
        auto end{ std::copy_if(held.begin(), held.end(), active.begin(), [](auto id) { return id != 0; }) };
        return m_services.renewRemote(generation, { active.begin(), end });
    }
    Receipt Call::submit(std::uint64_t generation, std::uint64_t request, const services::Command& command)
    {
        if (!generation || generation != m_session.source || !m_services.remoteAuthorized(m_session.source))
            check(UA_STATUSCODE_BADUSERACCESSDENIED);
        if (!request)
            check(UA_STATUSCODE_BADSEQUENCENUMBERINVALID);
        if (request <= m_session.lastRequest) {
            for (const auto& entry : m_session.previous)
                if (entry.request == request) {
                    if (!same(command, entry.command))
                        check(UA_STATUSCODE_BADINVALIDARGUMENT);
                    return entry.receipt;
                }
            check(UA_STATUSCODE_BADSEQUENCENUMBERINVALID);
        }
        // Consume the request before submission, including explicit rejections.
        // A timeout must never make an uncertain retry execute a second time.
        m_session.lastRequest = request;
        auto& entry{ m_session.previous[m_session.next++ % m_session.previous.size()] };
        entry = {};
        entry.request = request;
        entry.command = command;
        entry.receipt = Receipt::from(m_services.submit(command, m_session.source));
        return entry.receipt;
    }
    Receipt Call::result(std::uint64_t operation)
    {
        if (!m_session.source)
            check(UA_STATUSCODE_BADNODATA);
        const auto result{ m_services.operation(operation, m_session.source) };
        if (!result)
            check(UA_STATUSCODE_BADNODATA);
        return Receipt::from(*result);
    }
    JobPage Call::jobs(std::uint32_t offset, bool previews)
    {
        if (offset > services::limits::JOB_HISTORY)
            check(UA_STATUSCODE_BADOUTOFRANGE);
        JobPage page{};
        page.offset = offset;
        std::array<services::DetailedJob, 1> rows{};
        while (page.records.count < page.records.values.size()) {
            const auto count{ m_services.detailedJobs(offset + page.records.count, rows, previews) };
            for (unsigned i{}; i < count; ++i) {
                auto& out{ page.records[page.records.count++] };
                const auto& in{ rows[i] };
                out.id = in.id;
                out.source = in.source;
                out.state = in.state;
                out.family = in.family;
                out.axes = in.axes;
                out.terminal = in.terminal;
                out.preview = in.preview;
                out.busy_owner = in.busy;
                out.duration = from_wire<Units::s>(in.seconds);
                out.endpoint_steps = in.endpoint;
                copy(out.detail, in.detail);
                out.relative = in.relative;
                using enum services::RequestSpace;
                const unsigned motor = in.axes & 1 ? 0 : in.axes & 2 ? 1 : 2;
                const unsigned axis = in.requested_axis;
                auto joints = in.requested;
                switch (in.space) {
                    case Shaft:
                        out.requested.kind = CoordinateKind::Motor;
                        out.requested.motor[motor] = from_wire<Units::deg>(in.requested[0]);
                        break;
                    case Rotary:
                    case Linear:
                        if (axis >= 3)
                            break;
                        joints = {};
                        joints[axis] = in.requested[0];
                        [[fallthrough]];
                    case Joints:
                        out.requested.kind = CoordinateKind::Joints;
                        out.requested.joints = JointPosition::fromWire(joints);
                        break;
                    case Point:
                        out.requested.kind = CoordinateKind::Cartesian;
                        out.requested.cartesian = CartesianPosition::fromWire(in.requested);
                        break;
                    case Home:
                        out.requested.kind = CoordinateKind::Reference;
                        break;
                    case AxisJog:
                        if (axis >= 3)
                            break;
                        joints = {};
                        joints[axis] = in.requested[0];
                        out.requested.kind = CoordinateKind::JointJog;
                        out.requested.velocity = JointVelocity::fromWire(joints);
                        out.requested.duration = from_wire<Units::s>(in.requested[1]);
                        out.requested.held = in.requested[2] != 0;
                        break;
                    case CartesianJog:
                        out.requested.kind = CoordinateKind::CartesianJog;
                        out.requested.direction = from_wire<Units::fraction>(in.requested);
                        break;
                    case None:
                        break;
                }
            }
            if (count < rows.size())
                break;
        }
        return page;
    }
    HeapSnapshot Call::heap()
    {
        services::MemoryPage source{};
        m_services.memoryPage(0, source);
        HeapSnapshot out{};
        out.available = source.available && !source.stacks;
        out.busy = source.busy;
        out.io = source.io;
        out.shared = source.shared;
        out.age = source.age_ms;
        copy(out.error, source.error);
        if (!out.available)
            return out;
        const auto& h = source.heap;
        out.allocator = unsigned(h.allocator);
        out.capacity = h.capacity;
        out.reserved = h.reserved;
        out.used = h.used;
        out.available_bytes = h.available;
        out.releasable = h.releasable;
        out.mapped_bytes = h.mapped_bytes;
        out.free_blocks = h.free_blocks;
        out.mapped_regions = h.mapped_regions;
        const auto denominator = h.capacity ? h.capacity : h.reserved;
        out.usage = from_wire<Units::fraction>(denominator ? static_cast<double>(h.used) / denominator : 0.);
        return out;
    }
    StackPage Call::stacks(std::uint32_t offset)
    {
        if (offset > 64)
            check(UA_STATUSCODE_BADOUTOFRANGE);
        services::MemoryPage source{};
        m_services.memoryPage(offset, source);
        StackPage out{};
        out.available = source.available && source.stacks;
        out.busy = source.busy;
        out.io = source.io;
        out.shared = source.shared;
        out.age = source.age_ms;
        copy(out.error, source.error);
        out.offset = offset;
        out.total = source.total;
        out.omitted = source.omitted;
        if (!out.available)
            return out;
        out.records.count = source.count;
        for (unsigned i{}; i < source.count; ++i) {
            const auto& t = source.threads[i];
            out.records[i] = { t.name, t.prio, t.stack_size, t.current_stack_usage, t.peak_stack_usage };
        }
        return out;
    }
    PreviewResult Call::preview(std::uint64_t job)
    {
        const auto value{ m_services.previewResult(job) };
        return { value.available,
                 value.state,
                 value.error,
                 value.segments,
                 value.id,
                 value.source,
                 from_wire<Units::s>(value.duration),
                 from_wire<Units::mm>(value.approximation_mm),
                 from_wire<Units::mm>(value.quantization_mm),
                 JointPosition::fromWire(value.endpoint_joints),
                 from_wire<Units::mm>(value.endpoint_tcp),
                 from_wire<Units::Hz>(value.peak_velocity),
                 from_wire<Units::Hz_s>(value.peak_acceleration),
                 from_wire<Units::Hz_s2>(value.peak_jerk) };
    }
    bool Call::refreshDiagnostics(bool io, bool stacks) { return m_services.refreshDiagnostics(io, stacks); }
    MessagePage Call::messages(std::uint32_t offset)
    {
        if (offset > services::limits::MESSAGE_HISTORY)
            check(UA_STATUSCODE_BADOUTOFRANGE);
        MessagePage out{};
        std::array<services::Message, opcua::limits::PAGE_ROWS> rows{};
        out.records.count = m_services.messages(offset, rows, &out.revision);
        for (unsigned i{}; i < out.records.count; ++i) {
            const auto& row{ rows[i] };
            out.records[i] = { row.sequence, row.time_ms,      row.operation,
                               row.severity, row.acknowledged, row.text };
        }
        return out;
    }
    Graphics Call::graphics()
    {
        const auto value{ m_services.graphics() };
        return { value.available,       value.brightness,        value.frames,          value.presented,
                 value.underruns,       value.dma_errors,        value.render_failures, value.queue_overflow,
                 value.scene_presented, value.maximum_render_us, value.scene_latency_us };
    }
    FrontendQueues Call::queues()
    {
        const auto value{ m_services.queues() };
        return { value.pending,         value.urgent, value.capacity,
                 value.urgent_capacity, value.peak,   value.rejected };
    }
    Configuration Call::configuration()
    {
        const auto value{ m_services.configuration() };
        Configuration out{};
        template for (constexpr auto field : fields<Configuration>())
        {
            constexpr auto source{ [] consteval {
                for (auto candidate : fields<services::Configuration>())
                    if (std::meta::identifier_of(candidate) == std::meta::identifier_of(field))
                        return candidate;
                throw "Configuration presentation field missing";
            }() };
            using Target = typename[:std::meta::type_of(field):];
            if constexpr (requires { Target::fromWire(value.[:source:]); })
                out.[:field:] = Target::fromWire(value.[:source:]);
            else if constexpr (std::meta::is_same_type(std::meta::type_of(field), std::meta::type_of(source)))
                out.[:field:] = value.[:source:];
            else
                out.[:field:] = from_wire<field_metadata<field>().unit>(value.[:source:]);
        }
        return out;
    }
    MotorDefaults Call::motorDefaults(unsigned motor)
    {
        if (motor >= 3)
            check(UA_STATUSCODE_BADOUTOFRANGE);
        services::Snapshot value{};
        m_services.read(value);
        const auto& axis{ value.motor(motor) };
        return { value.connected && value.fresh && !value.failed,
                 from_wire<Units::rpm_s>(axis.acceleration),
                 from_wire<Units::rpm_s>(axis.deceleration),
                 from_wire<Units::rpm_s2>(axis.jerk) };
    }
    NetworkDiagnostics Call::network()
    {
        const auto n{ m_services.network() };
        return { n.wifi,
                 n.connected,
                 n.busy,
                 n.saved,
                 n.state,
                 n.address,
                 n.error,
                 n.capacity,
                 n.used,
                 n.peak,
                 n.failures,
                 n.packets,
                 n.available_packets,
                 n.empty_packet_requests,
                 n.packet_suspensions,
                 n.invalid_packet_releases,
                 n.receive_packets,
                 n.receive_available,
                 n.receive_empty_requests };
    }
}
