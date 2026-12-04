#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"

namespace ui::opcua::catalog
{
    struct Messages
    {
        [[= Method{
          "Latest eight shared application messages, newest first; times are monotonic",
          Access::ReadOnly }]] static MessagePage readPage(Call& call,
                                                           [[
                                                               = Field{ "Zero-based page offset",
                                                                        Role::Index },
                                                               = Bounds{ .minimum = 0,
                                                                         .maximum =
                                                                           services::limits::MESSAGE_HISTORY }
                                                           ]] std::uint32_t offset)
        {
            return call.messages(offset);
        }
        [[= Method{
          "Acknowledge history through sequence; never clears underlying hardware faults" }]] static Receipt
          acknowledge(CommandCall& call,
                      [[= Field{ "Message sequence to acknowledge through",
                                 Role::Identifier }]] std::uint64_t through_sequence)
        {
            return call.submit({ .kind = services::Kind::AcknowledgeMessages, .job = through_sequence });
        }
        [[= Variable{ "Shared message history revision",
                      Role::Identifier,
                      Quality::Local }]] std::uint64_t revision{};
    };
}
