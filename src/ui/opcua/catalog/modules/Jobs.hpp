#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"

namespace ui::opcua::catalog
{
    struct Jobs
    {
        [[= Method{
          "At most eight existing execution jobs per page",
          Access::ReadOnly }]] static JobPage readPage(Call& call,
                                                       [[
                                                           = Field{ "Zero-based page offset", Role::Index },
                                                           = Bounds{ .minimum = 0,
                                                                     .maximum =
                                                                       services::limits::JOB_HISTORY }
                                                       ]] std::uint32_t offset)
        {
            return call.jobs(offset, false);
        }
        [[= Method{ "Cancel preparation or request the owning job's existing stop behavior" }]] static Receipt
          cancel(CommandCall& call,
                 [[= Field{ "Existing job identity", Role::Identifier }]] std::uint64_t job)
        {
            return call.submit({ .kind = services::Kind::Cancel, .job = job });
        }
    };
}
