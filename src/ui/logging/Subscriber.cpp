#include "Subscriber.hpp"
#include "common/diagnostics/Profiling.hpp"
#include "common/icc/catalog/topics.hpp"
#include "runtime/synchronization/ThreadNotification.hpp"

namespace ui::logging
{
    namespace
    {
        constexpr auto IDLE_POLL_INTERVAL{ std::chrono::milliseconds{ 100 } };
    }
    Subscriber::Subscriber(pnm::msg::Bus& bus, Output output)
      : m_subscription{ bus.topic<^^icc::Topics::io_logs>().subscribe(
          [output = std::move(output)](const std::string& record) {
              // This is already formatted by IO. Do not re-log through global
              // Pneumo routing or replace its timestamp with UI's receive time.
              auto line{ std::string{ "[IO] " } + record.substr(0, icc::MAX_LOG_BYTES) };
              if (line.back() != '\n') {
                  line += '\n';
              }
              output(line);
          },
          icc::LOG_SUBSCRIPTION) }
    {
    }

    void Subscriber::run(const std::stop_token& stop, const std::function<void()>& poll_reports)
    {
        // A readiness callback already in flight may finish after unregistering.
        // Its shared notification remains alive until that callback returns.
        auto notification{ std::make_shared<runtime::ThreadNotification>() };
        const auto ready{ pnm::msg::watch(m_subscription, [notification] { notification->signal(); }) };
        const std::stop_callback cancellation{ stop, [notification] { notification->signal(); } };
        while (!stop.stop_requested()) {
            if (poll_reports) {
                poll_reports();
            }
            diagnostics::poll_profiling();
#if defined(PROTOMATE_PROFILING)
            const auto stats{ m_subscription.statistics() };
            profile_subscription(
              6,
              unsigned(stats.queued),
              unsigned(icc::LOG_SUBSCRIPTION.capacity),
              static_cast<std::uint32_t>(std::min<std::uint64_t>(stats.dropped, UINT32_MAX)));
#endif
            if (m_subscription.pollSome(1) == 0) {
                notification->waitUntil(std::chrono::steady_clock::now() + IDLE_POLL_INTERVAL);
            }
        }
    }

    pnm::msg::SubscriptionStatistics Subscriber::statistics() const { return m_subscription.statistics(); }
}
