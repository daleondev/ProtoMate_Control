#include "ReportSender.hpp"

#include "common/icc/catalog/topics.hpp"

#include <algorithm>
#include <thread>

namespace io::logging
{
    ReportSender::ReportSender(pnm::msg::Bus& bus)
      : m_outgoing{ bus.topic<^^icc::Topics::io_report_chunk>() }
      , m_receipts{ bus.topic<^^icc::Topics::ui_report_receipt>().subscribe(
          [this](const reports::wire::Receipt& receipt) { receive(receipt); },
          pnm::msg::SubscriptionOptions::latestOnly()) }
    {
    }

    void ReportSender::observe(const pnm::log::LogRecord& record) noexcept
    {
        std::scoped_lock lock{ m_mutex };
        if (m_level == pnm::log::Level::Off || record.level < m_level) {
            return;
        }
        try {
            constexpr std::size_t capacity{ 16U };
            if (m_pending.size() == capacity) {
                ++m_dropped;
                return;
            }
            const auto event{ m_producer.capture(record) };
            Pending pending{};
            auto& header{ pending.header };
            header.boot = event.boot_id;
            header.id = event.event_id;
            header.uptime_ms = event.uptime_ms;
            header.utc_ms = event.utc_ms.value_or(0);
            header.has_utc = event.utc_ms.has_value();
            header.level = std::to_underlying(event.level);
            header.line = event.line;
            header.column = event.column;
            header.truncated = event.truncated;
            const std::array<std::string_view, reports::wire::FIELD_COUNT> fields{
                event.build_id, event.message, event.file, event.function, event.context
            };
            std::size_t bytes{};
            for (const auto field : fields) {
                bytes += field.size();
            }
            pending.text.reserve(bytes);
            for (std::size_t i{}; i < fields.size(); ++i) {
                header.lengths[i] = static_cast<std::uint16_t>(fields[i].size());
                pending.text += fields[i];
            }
            m_pending.push_back(std::move(pending));
        } catch (...) {
            ++m_dropped;
        }
    }

    void ReportSender::receive(const reports::wire::Receipt& receipt)
    {
        using Level = pnm::log::Level;
        if (receipt.level > std::to_underlying(Level::Critical)) {
            return;
        }
        std::scoped_lock lock{ m_mutex };
        m_configured = true;
        m_level = static_cast<Level>(receipt.level);
        if (receipt.boot == m_producer.boot()) {
            m_reportedDrops = std::min(receipt.dropped, m_dropped);
            if (!m_pending.empty() && receipt.id == m_pending.front().header.id) {
                if (receipt.finished) {
                    m_pending.pop_front();
                    m_offset = 0;
                }
                else if (receipt.next <= m_pending.front().text.size()) {
                    m_offset = receipt.next;
                }
            }
        }
        while (!m_pending.empty() &&
               (m_level == Level::Off || m_pending.front().header.level < std::to_underlying(m_level))) {
            m_pending.pop_front();
            m_offset = 0;
        }
    }

    void ReportSender::poll() noexcept
    try {
        std::scoped_lock polling{ m_pollMutex };
        static_cast<void>(reports::refresh_clock(m_clockRefresh));
        static_cast<void>(m_receipts.pollSome(1U));
        reports::wire::Chunk chunk{};
        {
            std::scoped_lock lock{ m_mutex };
            if (!m_configured || (m_pending.empty() && m_reportedDrops == m_dropped)) {
                return;
            }
            if (!m_pending.empty()) {
                const auto& item{ m_pending.front() };
                chunk.record = item.header;
                const auto part{ std::string_view{ item.text }.substr(m_offset, chunk.text.size()) };
                chunk.offset = static_cast<std::uint16_t>(m_offset);
                chunk.count = static_cast<std::uint16_t>(part.size());
                std::ranges::copy(part, chunk.text.begin());
            }
            chunk.record.boot = m_producer.boot();
            chunk.dropped = m_dropped;
        }
        m_outgoing.publish(chunk);
    } catch (...) {
        // Keep the head queued. A later housekeeping tick retries the same offset.
        return;
    }
    void ReportSender::drain(std::chrono::milliseconds timeout)
    {
        using Clock = std::chrono::steady_clock;
        constexpr auto poll_interval{ std::chrono::milliseconds{ 10 } };
        const auto deadline{ Clock::now() + timeout };
        for (;;) {
            poll();
            {
                std::scoped_lock lock{ m_mutex };
                if (m_pending.empty() && m_reportedDrops == m_dropped) {
                    return;
                }
            }
            const auto now{ Clock::now() };
            if (now >= deadline) {
                return;
            }
            std::this_thread::sleep_until(std::min(deadline, now + poll_interval));
        }
    }

}
