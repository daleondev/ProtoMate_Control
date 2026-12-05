#pragma once

#include "common/diagnostics/LogRecord.hpp"
#include "common/diagnostics/ReportWire.hpp"

#include <deque>
#include <mutex>
#include <pneumo/messaging.hpp>

namespace io::logging
{
    class ReportSender
    {
      public:
        explicit ReportSender(pnm::msg::Bus& bus);
        void observe(const pnm::log::RecordView& record) noexcept;
        void poll() noexcept;
        void drain(std::chrono::milliseconds timeout);

      private:
        struct Pending
        {
            reports::wire::Header header{};
            std::string text{};
        };
        void receive(const reports::wire::Receipt& receipt);
        reports::Producer m_producer{ reports::Core::IO };
        pnm::msg::Topic<reports::wire::Chunk> m_outgoing;
        pnm::msg::Subscription<reports::wire::Receipt> m_receipts;
        std::mutex m_pollMutex, m_mutex;
        std::deque<Pending> m_pending;
        // Hold startup events until M7 announces its persisted cutoff.
        pnm::log::Level m_level{ pnm::log::Level::Trace };
        bool m_configured{};
        std::chrono::steady_clock::time_point m_clockRefresh{};
        std::size_t m_offset{};
        std::uint64_t m_dropped{}, m_reportedDrops{};
    };
}
