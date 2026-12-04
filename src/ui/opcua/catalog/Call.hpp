#pragma once
#include "Records.hpp"
#include <open62541/types.h>
namespace ui
{
    class Services;
}
namespace ui::opcua::catalog
{
    inline constexpr std::size_t HELD_JOB_CAPACITY{ 8 }, REQUEST_HISTORY{ 8 };
    using HeldJobs = std::array<std::uint64_t, HELD_JOB_CAPACITY>;
    struct Session
    {
        struct Previous
        {
            std::uint64_t request{};
            services::Command command{};
            Receipt receipt{};
        };
        bool occupied{};
        std::uint64_t source{}, last_request{};
        unsigned next{};
        std::array<Previous, REQUEST_HISTORY> previous{};
    };
    struct RequestIdentity
    {
        std::uint64_t generation{}, request{};
    };
    class Call
    {
      public:
        Call(Services& services, Session& session)
          : m_services{ services }
          , m_session{ session }
        {
        }
        std::uint64_t begin();
        bool heartbeat(std::uint64_t generation, const HeldJobs& held);
        Receipt submit(RequestIdentity ids, const services::Command& command);
        Receipt result(std::uint64_t operation);
        JobPage jobs(std::uint32_t offset, bool previews);
        PreviewResult preview(std::uint64_t job);
        HeapSnapshot heap();
        StackPage stacks(std::uint32_t offset);
        bool refreshDiagnostics(bool io, bool stacks);
        MessagePage messages(std::uint32_t offset);
        Graphics graphics();
        Configuration configuration();
        MotorDefaults motorDefaults(unsigned motor);
        NetworkDiagnostics network();
        FrontendQueues queues();

      private:
        // Each UA binding borrows its session and services for one synchronous invocation.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-const-or-ref-data-members)
        Services& m_services;
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-const-or-ref-data-members)
        Session& m_session;
    };
    // A controlled handler can submit only for the generation and request decoded
    // by its binding. Call::submit enforces authorization and session-local deduplication.
    class CommandCall
    {
      public:
        CommandCall(Call& call, RequestIdentity ids)
          : m_call{ call }
          , m_ids{ ids }
        {
        }
        Receipt submit(const services::Command& command) { return m_call.submit(m_ids, command); }

      private:
        // The authorized view borrows the active binding for this invocation.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-const-or-ref-data-members)
        Call& m_call;
        RequestIdentity m_ids;
    };

}
