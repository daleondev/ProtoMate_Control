#pragma once

#include "common/diagnostics/ReportWire.hpp"
#include "ui/reports/Archive.hpp"

#include <pneumo/messaging.hpp>

namespace ui::logging
{
    class ReportReceiver
    {
      public:
        ReportReceiver(pnm::msg::Bus& bus, reports::Archive& archive);
        ~ReportReceiver() = default;
        // The bus subscription calls back into this instance.
        ReportReceiver(const ReportReceiver&) = delete;
        ReportReceiver& operator=(const ReportReceiver&) = delete;
        ReportReceiver(ReportReceiver&&) = delete;
        ReportReceiver& operator=(ReportReceiver&&) = delete;
        void poll();

      private:
        void receive(const ::reports::wire::Chunk& chunk);
        reports::Archive& m_archive;
        pnm::msg::Topic<::reports::wire::Receipt> m_outgoing;
        pnm::msg::Subscription<::reports::wire::Chunk> m_chunks;
        ::reports::wire::Receipt m_ack{};
        std::string m_text{};
        std::chrono::steady_clock::time_point m_refresh{};
    };
}
