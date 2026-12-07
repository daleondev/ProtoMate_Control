#include "Call.hpp"
#include "Wire.hpp"
#include "ui/app/Services.hpp"
#include <algorithm>
#include <bit>

namespace ui::opcua::catalog
{
    namespace
    {
        MotionTuning tuning_values(const config::MotionTuning& values)
        {
            MotionTuning tuning{};
            for (std::size_t joint{}; joint < tuning.seek.size(); ++joint) {
                tuning.seek[joint] = values.reference[joint].seek;
                tuning.latch[joint] = values.reference[joint].latch;
                tuning.timeout[joint] = values.reference[joint].timeout;
            }
            tuning.rotary_return = { values.return_speed.shoulder, values.return_speed.elbow };
            tuning.linear_return = values.return_speed.z;
            tuning.feed = values.feed;
            tuning.rotary_steps = values.rotary_steps;
            tuning.linear_steps = values.linear_steps;
            return tuning;
        }

        // Retain original SI values when an edit sends an untouched field back in its display unit.
        // This matters for commissioned values lying exactly on a hardware limit.
        template<Units Unit, class Q>
        void edit(Q& prior, Q input)
        {
            if (input != from_wire<Unit>(to_wire<Unit>(prior))) {
                prior = input;
            }
        }

        config::MotionTuning apply_tuning_edit(const MotionTuning& draft, config::MotionTuning prior)
        {
            for (std::size_t joint{}; joint < draft.seek.size(); ++joint) {
                edit<Units::rpm>(prior.reference[joint].seek, draft.seek[joint]);
                edit<Units::rpm>(prior.reference[joint].latch, draft.latch[joint]);
                edit<Units::s>(prior.reference[joint].timeout, draft.timeout[joint]);
                edit<Units::deg>(prior.rotary_steps[joint], draft.rotary_steps[joint]);
                edit<Units::mm>(prior.linear_steps[joint], draft.linear_steps[joint]);
            }
            edit<Units::deg_s>(prior.return_speed.shoulder, draft.rotary_return[0]);
            edit<Units::deg_s>(prior.return_speed.elbow, draft.rotary_return[1]);
            edit<Units::mm_s>(prior.return_speed.z, draft.linear_return);
            edit<Units::mm_s>(prior.feed, draft.feed);
            return prior;
        }

    }
    std::uint64_t Call::begin()
    {
        if (m_services.remoteAuthorized(m_session.source)) {
            return m_session.source;
        }
        const auto source{ m_services.openRemote() };
        if (!source) {
            check(UA_STATUSCODE_BADUSERACCESSDENIED);
        }
        m_session.source = source;
        m_session.last_request = 0;
        m_session.next = 0;
        m_session.previous = {};
        return source;
    }
    bool Call::heartbeat(std::uint64_t generation, const HeldJobs& held)
    {
        if (!generation || generation != m_session.source) {
            check(UA_STATUSCODE_BADINVALIDSTATE);
        }
        HeldJobs active{};
        const auto copied{ std::ranges::copy_if(held, active.begin(), [](auto id) { return id != 0; }) };
        return m_services.renewRemote(generation, { active.begin(), copied.out });
    }
    Receipt Call::submit(RequestIdentity ids, const RequestPayload& payload)
    {
        const auto [generation, request]{ ids };
        if (!generation || generation != m_session.source || !m_services.remoteAuthorized(m_session.source)) {
            check(UA_STATUSCODE_BADUSERACCESSDENIED);
        }
        if (!request) {
            check(UA_STATUSCODE_BADSEQUENCENUMBERINVALID);
        }
        if (request <= m_session.last_request) {
            for (const auto& entry : m_session.previous) {
                if (entry.request == request) {
                    if (payload != entry.payload) {
                        check(UA_STATUSCODE_BADINVALIDARGUMENT);
                    }
                    return entry.receipt;
                }
            }
            check(UA_STATUSCODE_BADSEQUENCENUMBERINVALID);
        }
        // Consume the request before submission, including explicit rejections.
        // A timeout must never make an uncertain retry execute a second time.
        m_session.last_request = request;
        auto& entry{ m_session.previous[m_session.next++ % m_session.previous.size()] };
        entry = {};
        entry.request = request;
        entry.payload = payload;
        if (const auto* command{ std::get_if<services::Command>(&payload) }) {
            entry.receipt = Receipt::from(m_services.submit(*command, m_session.source));
        }
        else {
            const auto& change{ std::get<TuningChange>(payload) };
            const auto active{ m_services.motionSettings() };
            const auto tuning{ apply_tuning_edit(change.tuning,
                                                 active ? active->tuning : config::MotionTuning{}) };
            entry.receipt =
              Receipt::from(m_services.saveMotionSettings(change.revision, tuning, m_session.source));
        }
        return entry.receipt;
    }
    Receipt Call::result(std::uint64_t operation)
    {
        if (!m_session.source) {
            throw StatusError{ UA_STATUSCODE_BADNODATA };
        }
        const auto result{ m_services.operation(operation, m_session.source) };
        if (!result) {
            throw StatusError{ UA_STATUSCODE_BADNODATA };
        }
        return Receipt::from(*result);
    }
    JobPage Call::jobs(std::uint32_t offset, bool previews)
    {
        if (offset > services::limits::JOB_HISTORY) {
            check(UA_STATUSCODE_BADOUTOFRANGE);
        }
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
                services::copy_text(out.detail, in.detail);
                out.relative = in.relative;
                using enum services::RequestSpace;
                const auto motor{ std::min<unsigned>(std::countr_zero(in.axes), 2) };
                const unsigned axis{ in.requested_axis };
                auto joints{ in.requested };
                switch (in.space) {
                    case Shaft:
                        out.requested.kind = CoordinateKind::Motor;
                        out.requested.motor[motor] = from_wire<Units::deg>(in.requested[0]);
                        break;
                    case Rotary:
                    case Linear:
                        if (axis >= 3) {
                            break;
                        }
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
                        if (axis >= 3) {
                            break;
                        }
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
            if (count < rows.size()) {
                break;
            }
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
        services::copy_text(out.error, source.error);
        if (!out.available) {
            return out;
        }
        const auto& h{ source.heap };
        out.allocator = unsigned(h.allocator);
        out.capacity = h.capacity;
        out.reserved = h.reserved;
        out.used = h.used;
        out.available_bytes = h.available;
        out.releasable = h.releasable;
        out.mapped_bytes = h.mapped_bytes;
        out.free_blocks = h.free_blocks;
        out.mapped_regions = h.mapped_regions;
        const auto denominator{ h.capacity ? h.capacity : h.reserved };
        out.usage = from_wire<Units::fraction>(
          denominator ? static_cast<double>(h.used) / static_cast<double>(denominator) : 0.);
        return out;
    }
    StackPage Call::stacks(std::uint32_t offset)
    {
        if (offset > MAX_STACK_OFFSET) {
            check(UA_STATUSCODE_BADOUTOFRANGE);
        }
        services::MemoryPage source{};
        m_services.memoryPage(offset, source);
        StackPage out{};
        out.available = source.available && source.stacks;
        out.busy = source.busy;
        out.io = source.io;
        out.shared = source.shared;
        out.age = source.age_ms;
        services::copy_text(out.error, source.error);
        out.offset = offset;
        out.total = source.total;
        out.omitted = source.omitted;
        if (!out.available) {
            return out;
        }
        out.records.count = source.count;
        for (unsigned i{}; i < source.count; ++i) {
            const auto& t{ source.threads[i] };
            out.records[i] = { .name = t.name,
                               .priority = t.prio,
                               .capacity = t.stack_size,
                               .current = t.current_stack_usage,
                               .peak = t.peak_stack_usage };
        }
        return out;
    }
    PreviewResult Call::preview(std::uint64_t job)
    {
        const auto value{ m_services.previewResult(job) };
        return { .available = value.available,
                 .state = value.state,
                 .error = value.error,
                 .segments = value.segments,
                 .id = value.id,
                 .source = value.source,
                 .duration = from_wire<Units::s>(value.duration),
                 .approximation_mm = from_wire<Units::mm>(value.approximation_mm),
                 .quantization_mm = from_wire<Units::mm>(value.quantization_mm),
                 .endpoint_joints = JointPosition::fromWire(value.endpoint_joints),
                 .endpoint_tcp = from_wire<Units::mm>(value.endpoint_tcp),
                 .peak_velocity = from_wire<Units::Hz>(value.peak_velocity),
                 .peak_acceleration = from_wire<Units::Hz_s>(value.peak_acceleration),
                 .peak_jerk = from_wire<Units::Hz_s2>(value.peak_jerk) };
    }
    bool Call::refreshDiagnostics(bool io, bool stacks) { return m_services.refreshDiagnostics(io, stacks); }
    MessagePage Call::messages(std::uint32_t offset)
    {
        if (offset > services::limits::MESSAGE_HISTORY) {
            check(UA_STATUSCODE_BADOUTOFRANGE);
        }
        MessagePage out{};
        std::array<services::Message, opcua::limits::PAGE_ROWS> rows{};
        out.records.count = m_services.messages(offset, rows, &out.revision);
        for (unsigned i{}; i < out.records.count; ++i) {
            const auto& row{ rows[i] };
            out.records[i] = { .sequence = row.sequence,
                               .time_ms = row.time_ms,
                               .operation = row.operation,
                               .severity = row.severity,
                               .acknowledged = row.acknowledged,
                               .text = row.text };
        }
        return out;
    }
    Graphics Call::graphics()
    {
        const auto value{ m_services.graphics() };
        return { .available = value.available,
                 .brightness = value.brightness,
                 .frames = value.frames,
                 .presented = value.presented,
                 .underruns = value.underruns,
                 .dma_errors = value.dma_errors,
                 .render_failures = value.render_failures,
                 .queue_overflow = value.queue_overflow,
                 .scene_presented = value.scene_presented,
                 .maximum_render_us = value.maximum_render_us,
                 .scene_latency_us = value.scene_latency_us };
    }
    ReportStatus Call::reports()
    {
        const auto status{ m_services.reportStatus() };
        if (!status) {
            return {};
        }
        return { .available = true,
                 .level = status->level,
                 .utc_valid = status->utc_valid,
                 .saving = status->saving,
                 .pending = status->pending,
                 .dropped = status->dropped,
                 .last_id = status->last_id,
                 .error = status->error,
                 .crash_io_unavailable = status->crash_io_unavailable,
                 .crash_ui_unavailable = status->crash_ui_unavailable };
    }
    FrontendQueues Call::queues()
    {
        const auto value{ m_services.queues() };
        return { .pending = value.pending,
                 .urgent = value.urgent,
                 .capacity = value.capacity,
                 .urgent_capacity = value.urgent_capacity,
                 .peak = value.peak,
                 .rejected = value.rejected };
    }
    MotionSettings Call::motionSettings()
    {
        MotionSettings result{};
        const auto active{ m_services.motionSettings() };
        if (!active) {
            return result;
        }
        result.revision = active->revision;
        result.hardware = active->hardware;
        services::format(result.status, "{}", active->status);
        if (!active->profile || !active->mechanics) {
            return result;
        }
        const auto& profile{ *active->profile };
        result.available = true;
        services::format(result.profile, "{}", profile.id);
        result.profile_revision = profile.revision;
        result.tuning = tuning_values(active->tuning);
        result.maximum_seek = profile.maximum_seek;
        result.maximum_return = { .axis1 = profile.maximum_return.shoulder,
                                  .axis2 = profile.maximum_return.elbow,
                                  .axis3 = profile.maximum_return.z };
        result.maximum_feed = profile.maximum_feed;
        result.maximum_rotary_step = profile.maximum_rotary_step;
        result.maximum_linear_step = profile.maximum_linear_step;
        return result;
    }
    Configuration Call::configuration() { return Configuration::from(m_services.configuration()); }
    Configuration Configuration::from(const services::Configuration& value)
    {
        Configuration out{};
        template for (constexpr auto field : fields<Configuration>())
        {
            constexpr auto source{ [] consteval {
                for (auto candidate : fields<services::Configuration>()) {
                    if (std::meta::identifier_of(candidate) == std::meta::identifier_of(field)) {
                        return candidate;
                    }
                }
                throw "Configuration presentation field missing";
            }() };
            using Target = typename[:std::meta::type_of(field):];
            if constexpr (requires { Target::fromWire(value.[:source:]); }) {
                out.[:field:] = Target::fromWire(value.[:source:]);
            }
            else if constexpr (std::meta::is_same_type(std::meta::type_of(field),
                                                       std::meta::type_of(source))) {
                out.[:field:] = value.[:source:];
            }
            else {
                out.[:field:] = from_wire<field_metadata<field>().unit>(value.[:source:]);
            }
        }
        return out;
    }
    MotorDefaults Call::motorDefaults(unsigned motor)
    {
        if (motor >= 3) {
            check(UA_STATUSCODE_BADOUTOFRANGE);
        }
        services::Snapshot value{};
        m_services.read(value);
        const auto& axis{ value.motor(motor) };
        return { .available = value.connected && value.fresh && !value.failed,
                 .acceleration = from_wire<Units::deg_s2>(axis.acceleration),
                 .deceleration = from_wire<Units::deg_s2>(axis.deceleration),
                 .jerk = from_wire<Units::deg_s3>(axis.jerk) };
    }
    NetworkDiagnostics Call::network()
    {
        const auto n{ m_services.network() };
        return { .wifi = n.wifi,
                 .connected = n.connected,
                 .busy = n.busy,
                 .saved = n.saved,
                 .state = n.state,
                 .address = n.address,
                 .error = n.error,
                 .capacity = n.capacity,
                 .used = n.used,
                 .peak = n.peak,
                 .failures = n.failures,
                 .packets = n.packets,
                 .available_packets = n.available_packets,
                 .empty_packet_requests = n.empty_packet_requests,
                 .packet_suspensions = n.packet_suspensions,
                 .invalid_packet_releases = n.invalid_packet_releases,
                 .receive_packets = n.receive_packets,
                 .receive_available = n.receive_available,
                 .receive_empty_requests = n.receive_empty_requests };
    }
}
