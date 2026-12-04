#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"
#include "common/app/State.hpp"

namespace ui::opcua::catalog
{
    struct System
    {
        [[
            = Method{ "Explicitly begin a new supervised control generation; local permission must be ON" },
            = Result{ Field{ "Control generation identity", Role::Identifier } }
        ]] static std::uint64_t beginControl(Call& call)
        {
            return call.begin();
        }
        [[= Method{
          "Renew control every 100 ms; list held jobs, pad unused entries with zero",
          Access::Cleanup }]] static bool heartbeat(Call& call,
                                                    [[= Field{ "Supervised control generation",
                                                               Role::Identifier }]] std::uint64_t generation,
                                                    [[= Field{ "Held job identities; zero entries are unused",
                                                               Role::Identifier }]] std::array<std::uint64_t,
                                                                                               8> held_jobs)
        {
            return call.heartbeat(generation, held_jobs);
        }
        [[= Method{
          "Read the correlated outcome for this session",
          Access::ReadOnly }]] static Receipt getOperation(Call& call,
                                                           [[= Field{
                                                             "Correlated operation identity",
                                                             Role::Identifier }]] std::uint64_t operation)
        {
            return call.result(operation);
        }
        [[= Method{ "Initialize disabled drivers; never enables automatically" }]] static Receipt initialize(
          CommandCall& call)
        {
            return call.submit({ .kind = services::Kind::Initialize });
        }
        [[= Method{ "Explicitly enable initialized drivers" }]] static Receipt enable(CommandCall& call)
        {
            return call.submit({ .kind = services::Kind::Enable });
        }
        [[= Method{
          "Abort and disable through the reserved urgent path" }]] static Receipt disable(CommandCall& call)
        {
            return call.submit({ .kind = services::Kind::Disable });
        }
        [[= Method{ "Controlled axis/robot stop; raw motor stop keeps its existing abort "
                    "semantics" }]] static Receipt stop(CommandCall& call)
        {
            return call.submit({ .kind = services::Kind::Stop });
        }
        [[= Method{ "Immediate cessation; invalidate references as defined by the existing "
                    "API" }]] static Receipt abort(CommandCall& call)
        {
            return call.submit({ .kind = services::Kind::Abort });
        }
        [[= Variable{ "True for the native simulated plant",
                      Units::unitless,
                      Quality::Local }]] bool simulation{};
        [[= Variable{ "UIState", "UI controller state", Units::unitless, Quality::Local }]] app::State
          ui_state{};
        [[= Variable{ "IOState", "Last reported IO controller state" }]] app::State io_state{};
        [[= Variable{ "Combined application state" }]] app::State combined_state{};
        [[= Variable{ "ICC connection available", Units::unitless, Quality::Local }]] bool connected{};
        [[= Variable{ "Initialization never enables motors" }]] bool initialized{};
        [[= Variable{ "Commanded shared motor enable, not proof of energization" }]] bool enabled{};
        [[= Variable{ "Actionable application readiness condition",
                      Units::unitless,
                      Quality::Local }]] services::Text<160>
          readiness{};
        [[= Variable{ "IO boot identity", Role::Identifier }]] std::uint64_t boot{};
        [[= Variable{ "Mechanical configuration identity", Role::Identifier }]] std::uint64_t configuration{};
        [[= Variable{ "SnapshotRevision",
                      "Coherent telemetry revision",
                      Role::Identifier }]] std::uint64_t revision{};
        [[= Variable{ "Age of last telemetry receipt", Units::ms, Quality::Local }]] std::uint64_t age{};
        [[= Variable{ "Local GUI/CLI permission; OFF after boot",
                      Units::unitless,
                      Quality::Local }]] bool remote_permission{};
        [[= Variable{ "UTCValid",
                      "Whether source timestamps have trustworthy UTC",
                      Units::unitless,
                      Quality::Local }]] bool utc_valid{};
    };
}
