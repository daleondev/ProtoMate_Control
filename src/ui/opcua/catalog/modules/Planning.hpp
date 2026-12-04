#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"
#include "../Requests.hpp"

namespace ui::opcua::catalog
{
    struct Planning
    {
        [[= Method{ "Existing application PreviewJoint operation; no automatic preemption" }]] static Receipt
          previewJoints(CommandCall& c, [[= Field{ "Validated command parameters" }]] RobotMove<false> motion)
        {
            return c.submit(motion.command(services::Kind::PreviewJoint));
        }
        [[= Method{ "Existing application PreviewPoint operation; no automatic preemption" }]] static Receipt
          previewPoint(CommandCall& c, [[= Field{ "Validated command parameters" }]] RobotMove<true> motion)
        {
            return c.submit(motion.command(services::Kind::PreviewPoint));
        }
        [[= Method{ "Existing application PreviewLine operation; no automatic preemption" }]] static Receipt
          previewLine(CommandCall& c, [[= Field{ "Validated command parameters" }]] RobotMove<true> motion)
        {
            return c.submit(motion.command(services::Kind::PreviewLine));
        }

        [[= Method{
          "At most eight preview records; previews are not execution jobs",
          Access::ReadOnly }]] static JobPage readPage(Call& call,
                                                       [[
                                                           = Field{ "Zero-based page offset", Role::Index },
                                                           = Bounds{ .minimum = 0,
                                                                     .maximum =
                                                                       services::limits::JOB_HISTORY }
                                                       ]] std::uint32_t offset)
        {
            return call.jobs(offset, true);
        }
        [[= Method{
          "Preview endpoints and certified bounds; never executable, motor peaks in pulse units",
          Access::ReadOnly }]] static PreviewResult readResult(Call& call,
                                                               [[= Field{
                                                                 "Existing job identity",
                                                                 Role::Identifier }]] std::uint64_t job)
        {
            return call.preview(job);
        }
        [[= Method{ "Cancel an existing preview" }]] static Receipt cancel(
          CommandCall& call,
          [[= Field{ "Existing job identity", Role::Identifier }]] std::uint64_t job)
        {
            return call.submit({ .kind = services::Kind::CancelPreview, .job = job });
        }
    };
}
