#include "ReportReceiver.hpp"
#include "common/diagnostics/LogRecord.hpp"

#include "common/icc/catalog/topics.hpp"

#include <numeric>

namespace ui::logging
{
    ReportReceiver::ReportReceiver(pnm::msg::Bus& bus, reports::Archive& archive)
      : m_archive{ archive }
      , m_outgoing{ bus.topic<^^icc::Topics::ui_report_receipt>() }
      , m_chunks{ bus.topic<^^icc::Topics::io_report_chunk>().subscribe(
          [this](const ::reports::wire::Chunk& chunk) { receive(chunk); },
          pnm::msg::SubscriptionOptions::latestOnly()) }
    {
    }

    void ReportReceiver::receive(const ::reports::wire::Chunk& chunk)
    {
        if (m_ack.boot != chunk.record.boot) {
            m_ack = {};
            m_ack.boot = chunk.record.boot;
        }
        if (chunk.dropped > m_ack.dropped) {
            m_archive.transportLoss(chunk.dropped - m_ack.dropped);
            m_ack.dropped = chunk.dropped;
        }
        if (!chunk.record.id) {
            return;
        }
        if (m_ack.id != chunk.record.id) {
            m_text.clear();
            m_ack.id = chunk.record.id;
            m_ack.next = 0;
            m_ack.finished = 0;
        }
        const auto size{ std::accumulate(
          chunk.record.lengths.begin(), chunk.record.lengths.end(), std::size_t{}) };
        if (m_ack.finished || chunk.offset != m_ack.next || chunk.count > chunk.text.size() ||
            size > ::reports::wire::MAX_TEXT || static_cast<std::size_t>(chunk.offset) + chunk.count > size ||
            chunk.record.level < std::to_underlying(pnm::log::Level::Trace) ||
            chunk.record.level > std::to_underlying(pnm::log::Level::Critical)) {
            return;
        }
        m_text.resize(m_ack.next);
        m_text.append(chunk.text.data(), chunk.count);
        if (m_text.size() != size) {
            m_ack.next = static_cast<std::uint16_t>(m_text.size());
            return;
        }
        ::reports::Event event{};
        event.core = ::reports::Core::IO;
        event.level = static_cast<pnm::log::Level>(chunk.record.level);
        event.boot_id = chunk.record.boot;
        event.event_id = chunk.record.id;
        event.uptime_ms = chunk.record.uptime_ms;
        if (chunk.record.has_utc) {
            event.utc_ms = chunk.record.utc_ms;
        }
        event.line = chunk.record.line;
        event.column = chunk.record.column;
        event.truncated = chunk.record.truncated != 0;
        const std::array fields{
            &event.build_id, &event.message, &event.file, &event.function, &event.context
        };
        std::size_t offset{};
        for (std::size_t i{}; i < fields.size(); ++i) {
            *fields[i] = m_text.substr(offset, chunk.record.lengths[i]);
            offset += chunk.record.lengths[i];
        }
        // The archive counts a full queue once. The receiver acknowledges that
        // disposition too, so retransmission cannot repeatedly charge one event.
        static_cast<void>(m_archive.submit(std::move(event)));
        m_ack.next = static_cast<std::uint16_t>(size);
        m_ack.finished = 1U;
        m_text.clear();
    }

    void ReportReceiver::poll()
    try {
        const auto level{ std::to_underlying(m_archive.level()) };
        const auto received{ m_chunks.pollSome(1U) };
        const bool refresh{ ::reports::refresh_clock(m_refresh) };
        if (received || level != m_ack.level || refresh) {
            m_ack.level = level;
            m_outgoing.publish(m_ack);
        }
    } catch (const std::bad_alloc&) {
        // Leave the acknowledgement at the current offset so the sender retries this chunk.
        return;
    }
}
