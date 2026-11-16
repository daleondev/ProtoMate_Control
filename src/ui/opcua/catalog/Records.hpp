#pragma once
#include "Values.hpp"
#include "ui/app/services/Types.hpp"

namespace ui::opcua::catalog
{
    struct[[= Record{ "ResourceLimits" }]] ResourceLimits
    {
        [[= Field{ "Maximum nodes in one Read request",
                   Role::Count }]] std::uint32_t max_nodes_per_read{ 32 };
        [[= Field{ "TCP channels including discovery", Role::Count }]] std::uint32_t channels{ 4 };
        [[= Field{ "Subscriptions", Role::Count }]] std::uint32_t subscriptions{ 4 };
        [[= Field{ "Monitored items", Role::Count }]] std::uint32_t monitored_items{ 64 };
        [[= Field{ "Pending frontend commands", Role::Count }]] std::uint32_t pending_commands{ 16 };
        [[= Field{ "Retained execution jobs", Role::Count }]] std::uint32_t job_history{ 32 };
        [[= Field{ "Maximum history response rows", Role::Count }]] std::uint32_t page_rows{ 8 };
        [[= Field{ "TCP chunk capacity", Units::bytes }]] std::uint32_t chunk_bytes{ 8192 };
        [[= Field{ "UA message capacity", Units::bytes }]] std::uint32_t message_bytes{ 16384 };
        [[= Field{ "Client renewal interval", Units::ms }]] std::uint32_t heartbeat{ 100 };
        [[= Field{ "Application control lease", Units::ms }]] std::uint32_t expiry{ 500 };
    };
    struct[[= Record{ "PreviewResult" }]] PreviewResult
    {
        [[= Field{ "Available" }]] bool available{};
        [[= Field{ "Preview lifecycle state", Role::Index }]] std::uint32_t state{};
        [[= Field{ "Planning error code", Role::Index }]] std::uint32_t error{};
        [[= Field{ "Certified segment count", Role::Count }]] std::uint32_t segments{};
        [[= Field{ "Id", Role::Identifier }]] std::uint64_t id{};
        [[= Field{ "Source", Role::Identifier }]] std::uint64_t source{};
        [[= Field{ "Duration", Units::s }]] double duration{};
        [[= Field{ "Separate approximation and step-quantization bounds",
                   Units::mm }]] double approximation_mm{},
          quantization_mm{};
        [[= Field{ "Joint endpoint" }]] JointPosition endpoint_joints{};
        [[= Field{ "Work-frame TCP", Units::mm }]] std::array<double, 3> endpoint_tcp{};
        [[= Field{ "M1/M2/M3 STEP event frequency", Units::Hz }]] std::array<double, 3> peak_velocity{};
        [[= Field{ "Rate of change of STEP event frequency", Units::Hz_s }]] std::array<double, 3>
          peak_acceleration{};
        [[= Field{ "Second derivative of STEP event frequency", Units::Hz_s2 }]] std::array<double, 3>
          peak_jerk{};
    };
    struct[[= Record{ "FrontendQueues" }]] FrontendQueues
    {
        [[= Field{ "Pending", Role::Count }]] std::uint32_t pending{};
        [[= Field{ "Urgent", Role::Count }]] std::uint32_t urgent{};
        [[= Field{ "Capacity", Role::Count }]] std::uint32_t capacity{};
        [[= Field{ "Urgent capacity", Role::Count }]] std::uint32_t urgent_capacity{};
        [[= Field{ "Peak", Role::Count }]] std::uint32_t peak{};
        [[= Field{ "Rejected", Role::Count }]] std::uint64_t rejected{};
    };
    struct[[= Record{ "NetworkDiagnostics" }]] NetworkDiagnostics
    {
        [[= Field{ "Wifi" }]] bool wifi{};
        [[= Field{ "Connected" }]] bool connected{};
        [[= Field{ "Busy" }]] bool busy{};
        [[= Field{ "Saved" }]] bool saved{};
        [[= Field{ "Network manager state", Role::Index }]] std::uint32_t state{};
        [[= Field{ "IPv4, most significant octet first", Role::Identifier }]] std::uint32_t address{};
        [[= Field{ "Driver result code", Role::Index }]] std::int32_t error{};
        [[= Field{ "Dedicated network allocator bytes", Units::bytes }]] std::uint64_t capacity{}, used{},
          peak{};
        [[= Field{ "Failures", Role::Count }]] std::uint64_t failures{};
        [[= Field{ "Packets", Role::Count }]] std::uint64_t packets{};
        [[= Field{ "Available packets", Role::Count }]] std::uint64_t available_packets{};
        [[= Field{ "Empty packet requests", Role::Count }]] std::uint64_t empty_packet_requests{};
        [[= Field{ "Packet suspensions", Role::Count }]] std::uint64_t packet_suspensions{};
        [[= Field{ "Invalid packet releases", Role::Count }]] std::uint64_t invalid_packet_releases{};
        [[= Field{ "Receive packets", Role::Count }]] std::uint64_t receive_packets{};
        [[= Field{ "Receive available", Role::Count }]] std::uint64_t receive_available{};
        [[= Field{ "Receive empty requests", Role::Count }]] std::uint64_t receive_empty_requests{};
    };
    struct[[= Record{ "ApplicationMessage" }]] Message
    {
        [[= Field{ "Message sequence", Role::Identifier }]] std::uint64_t sequence{};
        [[= Field{ "Monotonic timestamp", Units::ms }]] std::uint64_t time_ms{};
        [[= Field{ "Related operation", Role::Identifier }]] std::uint64_t operation{};
        [[= Field{ "Severity" }]] services::Severity severity{};
        [[= Field{ "Acknowledged" }]] bool acknowledged{};
        [[= Field{ "Text" }]] std::array<char, 160> text{};
    };
    struct[[= Record{ "MessagePage" }]] MessagePage
    {
        [[= Field{ "Revision", Role::Identifier }]] std::uint64_t revision{};
        [[= Field{ "Records" }]] BoundedSequence<Message, 8> records{};
    };
    struct[[= Record{ "Graphics" }]] Graphics
    {
        [[= Field{ "Available" }]] bool available{};
        [[= Field{ "Applied brightness", Units::percent }]] std::uint32_t brightness{};
        [[= Field{ "Frames", Role::Count }]] std::uint64_t frames{};
        [[= Field{ "Presented", Role::Count }]] std::uint64_t presented{};
        [[= Field{ "Underruns", Role::Count }]] std::uint64_t underruns{};
        [[= Field{ "Dma errors", Role::Count }]] std::uint64_t dma_errors{};
        [[= Field{ "Render failures", Role::Count }]] std::uint64_t render_failures{};
        [[= Field{ "Queue overflow", Role::Count }]] std::uint64_t queue_overflow{};
        [[= Field{ "Scene presented", Role::Count }]] std::uint64_t scene_presented{};
        [[= Field{ "Maximum render duration", Units::us }]] std::uint64_t maximum_render_us{};
        [[= Field{ "Scene presentation latency", Units::us }]] std::uint64_t scene_latency_us{};
    };
    struct[[= Record{ "MechanicalConfiguration" }]] Configuration
    {
        [[= Field{ "Available" }]] bool available{};
        [[= Field{ "Calibrated" }]] bool calibrated{};
        [[= Field{ "Simulation" }]] bool simulation{};
        [[= Field{ "Kinematics" }]] bool kinematics{};
        [[= Field{ "Neutral available" }]] bool neutral_available{};
        [[= Field{ "Identity", Role::Identifier }]] std::uint64_t identity{};
        [[= Field{ "Hardware", Role::Identifier }]] std::uint64_t hardware{};
        [[= Field{ "One-based axis/motor indices", Role::Index }]] std::array<std::uint32_t, 3>
          motor_for_axis{}, home_order{};
        [[= Field{ "Axis polarity and homing configuration" }]] std::array<bool, 3> opposite{},
          home_configured{}, home_positive{};
        [[= Field{ "Motor revolutions per output revolution", Units::fraction }]] std::array<double, 3>
          reduction{};
        [[= Field{ "Joint coordinates" }]] JointPosition reference{}, minimum{}, maximum{}, neutral{};
        [[= Field{ "Joint velocity limits" }]] JointVelocity velocity{};
        [[= Field{ "Joint acceleration limits" }]] JointAcceleration acceleration{}, deceleration{};
        [[= Field{ "Joint jerk limits" }]] JointJerk jerk{};
        [[= Field{ "M1/M2/M3 electrical step angles", Units::deg }]] std::array<double, 3>
          motor_step_degrees{};
        [[= Field{ "Millimetres", Units::mm }]] std::array<double, 3> base_mm{}, tool_mm{}, work_mm{},
          workspace_min_mm{}, workspace_max_mm{};
        [[= Field{ "Shaft rpm", Units::rpm }]] std::array<double, 3> home_seek_rpm{}, home_latch_rpm{};
        [[= Field{ "Duration", Units::s }]] std::array<double, 3> home_timeout_s{};
        [[= Field{ "Arm lengths", Units::mm }]] std::array<double, 2> links_mm{};
        [[= Field{ "Linear travel per screw revolution", Units::mm_rev }]] double screw_lead_mm{};
        [[= Field{ "Degrees", Units::deg }]] double base_yaw_deg{}, tool_yaw_deg{}, work_yaw_deg{};
        [[= Field{ "Numerical approximation budget; excludes quantization and mechanics",
                   Units::mm }]] double approximation_mm{};
    };
    struct[[= Record{ "MotorDefaults" }]] MotorDefaults
    {
        [[= Field{ "Available" }]] bool available{};
        [[= Field{ "Shaft acceleration", Units::rpm_s }]] double acceleration{}, deceleration{};
        [[= Field{ "Shaft jerk", Units::rpm_s2 }]] double jerk{};
    };
    struct[[= Record{ "Receipt" }]] Receipt
    {
        [[= Field{ "Operation", Role::Identifier }]] std::uint64_t operation{};
        [[= Field{ "Job", Role::Identifier }]] std::uint64_t job{};
        [[= Field{ "Submitted" }]] bool submitted{};
        [[= Field{ "Phase" }]] services::Outcome::Phase phase{};
        [[= Field{ "Reason" }]] std::array<char, 160> reason{};
        static Receipt from(const services::Outcome& value)
        {
            return { value.operation, value.job, value.accepted, value.phase, value.message };
        }
    };
    enum class CoordinateKind : std::int32_t
    {
        None,
        Motor,
        Joints,
        Cartesian,
        Reference,
        JointJog,
        CartesianJog
    };
    struct[[= Record{ "JobTarget" }]] JobTarget
    {
        [[= Field{ "Only the selected coordinate payload is valid" }]] CoordinateKind kind{};
        [[= Field{ "Raw motor shaft target", Units::deg }]] std::array<double, 3> motor{};
        [[= Field{ "Joint target" }]] JointPosition joints{};
        [[= Field{ "Cartesian target" }]] CartesianPosition cartesian{};
        [[= Field{ "Joint jog speed" }]] JointVelocity velocity{};
        [[= Field{ "Cartesian jog direction", Units::fraction }]] std::array<double, 3> direction{};
        [[= Field{ "Jog duration before stopping is requested", Units::s }]] double duration{};
        [[= Field{ "Jog requires held-input supervision" }]] bool held{};
    };
    struct[[= Record{ "Job" }]] Job
    {
        [[= Field{ "Id", Role::Identifier }]] std::uint64_t id{};
        [[= Field{ "Source", Role::Identifier }]] std::uint64_t source{};
        [[= Field{ "State", Role::Index }]] std::uint32_t state{};
        [[= Field{ "Family", Role::Index }]] std::uint32_t family{};
        [[= Field{ "Axes", Role::Flags }]] std::uint32_t axes{};
        [[= Field{ "Terminal" }]] bool terminal{};
        [[= Field{ "Preview" }]] bool preview{};
        [[= Field{ "Busy owner", Role::Identifier }]] std::uint64_t busy_owner{};
        [[= Field{ "Execution duration", Units::s }]] double duration{};
        [[= Field{ "Quantized M1/M2/M3 pulse positions", Role::Count }]] std::array<double, 3>
          endpoint_steps{};
        [[= Field{ "Requested target with explicit coordinate space" }]] JobTarget requested{};
        [[= Field{ "Relative" }]] bool relative{};
        [[= Field{ "Detail" }]] std::array<char, 96> detail{};
    };
    struct[[= Record{ "JobPage" }]] JobPage
    {
        [[= Field{ "Offset", Role::Index }]] std::uint32_t offset{};
        [[= Field{ "Records" }]] BoundedSequence<Job, 8> records{};
    };
    struct[[= Record{ "HeapSnapshot" }]] HeapSnapshot
    {
        [[= Field{ "Snapshot available" }]] bool available{};
        [[= Field{ "Query pending" }]] bool busy{};
        [[= Field{ "IO controller when true" }]] bool io{};
        [[= Field{ "Linux shared runtime" }]] bool shared{};
        [[= Field{ "Allocator identity", Role::Index }]] std::uint32_t allocator{};
        [[= Field{ "Snapshot age", Units::ms }]] std::uint64_t age{};
        [[= Field{ "Allocator byte accounting", Units::bytes }]] std::uint64_t capacity{}, reserved{}, used{},
          available_bytes{}, releasable{}, mapped_bytes{};
        [[= Field{ "Free block count", Role::Count }]] std::uint64_t free_blocks{};
        [[= Field{ "Mapped region count", Role::Count }]] std::uint64_t mapped_regions{};
        [[= Field{ "Used capacity", Units::percent }]] double usage{};
        [[= Field{ "Query error" }]] std::array<char, 48> error{};
    };
    struct[[= Record{ "StackRow" }]] StackRow
    {
        [[= Field{ "Thread name" }]] std::array<char, 32> name{};
        [[= Field{ "Thread priority; lower number is higher priority",
                   Role::Index }]] std::uint32_t priority{};
        [[= Field{ "Stack byte accounting", Units::bytes }]] std::uint64_t capacity{}, current{}, peak{};
    };
    struct[[= Record{ "StackPage" }]] StackPage
    {
        [[= Field{ "Snapshot available" }]] bool available{};
        [[= Field{ "Query pending" }]] bool busy{};
        [[= Field{ "IO controller when true" }]] bool io{};
        [[= Field{ "Linux shared runtime" }]] bool shared{};
        [[= Field{ "Snapshot age", Units::ms }]] std::uint64_t age{};
        [[= Field{ "First thread index", Role::Index }]] std::uint32_t offset{};
        [[= Field{ "Available thread count", Role::Count }]] std::uint32_t total{};
        [[= Field{ "Rows omitted by the underlying snapshot", Role::Count }]] std::uint32_t omitted{};
        [[= Field{ "At most six thread records" }]] BoundedSequence<StackRow, 6> records{};
        [[= Field{ "Query error" }]] std::array<char, 48> error{};
    };
}
