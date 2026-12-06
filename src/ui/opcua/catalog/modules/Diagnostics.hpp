#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"

namespace ui::opcua::catalog
{
    struct Diagnostics
    {
        static constexpr Bounds STACK_OFFSET{ .minimum = 0, .maximum = MAX_STACK_OFFSET };
        [[= Method{ "Read report archive and crash recorder status",
                    Access::ReadOnly }]] static ReportStatus readReportStatus(Call& call)
        {
            return call.reports();
        }
        [[= Method{
          "Persist the ordinary report cutoff; follow GetOperation for the storage result" }]] static Receipt
          setReportLevel(CommandCall& call,
                         [[= Field{ "Minimum ordinary report severity" }]] pnm::log::Level level)
        {
            return call.submit({ .kind = services::Kind::SetReportLevel, .report_level = level });
        }
        [[= Method{ "Bounded ordinary/urgent application admission; full queues return explicit rejection",
                    Access::ReadOnly }]] static FrontendQueues readQueues(Call& call)
        {
            return call.queues();
        }
        [[= Method{
          "Cached network state and bounded allocator/packet-pool diagnostics; excludes credentials",
          Access::ReadOnly }]] static NetworkDiagnostics readNetwork(Call& call)
        {
            return call.network();
        }
        [[= Method{
          "Queue an asynchronous UI/IO heap or stack snapshot; false means another query is pending",
          Access::ReadOnly }]] static bool
          refreshMemory(Call& call,
                        [[= Field{ "IO controller when true; UI otherwise" }]] bool io,
                        [[= Field{ "Stack diagnostics when true; heap otherwise" }]] bool stacks)
        {
            return call.refreshDiagnostics(io, stacks);
        }
        [[= Method{ "Read cached GUI and renderer counters; no rendering work",
                    Access::ReadOnly }]] static Graphics readGraphics(Call& call)
        {
            return call.graphics();
        }
        [[= Method{ "Cached typed heap snapshot; no implicit IO query",
                    Access::ReadOnly }]] static HeapSnapshot readHeap(Call& call)
        {
            return call.heap();
        }
        [[= Method{ "Cached typed stack records; at most six per page",
                    Access::ReadOnly }]] static StackPage readStacks(Call& call,
                                                                     [[
                                                                         = Field{ "Zero-based page offset",
                                                                                  Role::Index },
                                                                         = STACK_OFFSET
                                                                     ]] std::uint32_t offset)
        {
            return call.stacks(offset);
        }
        [[= Variable{ "OpcUaClients",
                      "Active application OPC UA sessions",
                      Role::Count,
                      Quality::Local }]] std::uint32_t clients{};
        [[= Variable{ "Duration of the last rendered 3D scene",
                      Units::us,
                      Quality::Local }]] std::uint64_t scene_last_render{};
        [[= Variable{ "Peak duration of one 3D scene render",
                      Units::us,
                      Quality::Local }]] std::uint64_t scene_maximum_render{};
        [[= Variable{ "3D render requests superseded before completion",
                      Role::Count,
                      Quality::Local }]] std::uint64_t scene_replaced{};
        [[= Variable{ "OpcUaCapacity",
                      "Reserved OPC UA arena capacity",
                      Units::bytes,
                      Quality::Local }]] std::uint64_t capacity{};
        [[= Variable{ "OpcUaUsed",
                      "Current arena allocation including allocator overhead",
                      Units::bytes,
                      Quality::Local }]] std::uint64_t used{};
        [[= Variable{ "OpcUaPeak", "Peak arena allocation", Units::bytes, Quality::Local }]] std::uint64_t
          peak{};
        [[= Variable{ "OpcUaAllocationFailures",
                      "Failed arena allocation requests",
                      Role::Count,
                      Quality::Local }]] std::uint64_t failures{};
    };
}
