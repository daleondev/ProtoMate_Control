#pragma once
#include "MotionTuning.hpp"
#include "Records.hpp"
#include <open62541/types.h>
#include <variant>
namespace ui
{
    class Services;
}
namespace ui::opcua::catalog
{
    inline constexpr std::size_t HELD_JOB_CAPACITY{ 8 }, REQUEST_HISTORY{ 8 };
    using HeldJobs = std::array<std::uint64_t, HELD_JOB_CAPACITY>;
    struct TuningChange
    {
        std::uint64_t revision{};
        MotionTuning tuning{};
        bool operator==(const TuningChange&) const = default;
    };
    using RequestPayload = std::variant<services::Command, TuningChange>;

    struct Session
    {
        struct Previous
        {
            std::uint64_t request{};
            RequestPayload payload{};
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
        Receipt submit(RequestIdentity ids, const RequestPayload& payload);
        Receipt result(std::uint64_t operation);
        JobPage jobs(std::uint32_t offset, bool previews);
        PreviewResult preview(std::uint64_t job);
        HeapSnapshot heap();
        StackPage stacks(std::uint32_t offset);
        bool refreshDiagnostics(bool io, bool stacks);
        MessagePage messages(std::uint32_t offset);
        Graphics graphics();
        Configuration configuration();
        MotionSettings motionSettings();
        MotorDefaults motorDefaults(unsigned motor);
        NetworkDiagnostics network();
        FrontendQueues queues();
        ReportStatus reports();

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
        Receipt saveMotionSettings(std::uint64_t revision, const MotionTuning& tuning)
        {
            return m_call.submit(m_ids, TuningChange{ .revision = revision, .tuning = tuning });
        }

      private:
        // The authorized view borrows the active binding for this invocation.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-const-or-ref-data-members)
        Call& m_call;
        RequestIdentity m_ids;
    };

}
