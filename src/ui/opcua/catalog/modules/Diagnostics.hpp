#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"

namespace ui::opcua::catalog
{
    struct Diagnostics
    {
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
                                                                         = Bounds{ 0, 64 }
                                                                     ]] std::uint32_t offset)
        {
            return call.stacks(offset);
        }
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
