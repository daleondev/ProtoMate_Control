#include "runtime/synchronization/Notification.hpp"
#include "runtime/synchronization/ThreadNotification.hpp"
#include "runtime/threadx/Support.hpp"
#include <barrier>
#include <future>
#include <gtest/gtest.h>
#include <limits>
#include <thread>

using namespace std::chrono_literals;

TEST(RuntimeNotification, FiniteWaitsRoundUpAndNeverUseTheWaitForeverSentinel)
{
    using runtime::threadx::duration_to_ticks;
    constexpr std::uint64_t nanoseconds_per_tick{ 1'000'000'000ULL / TX_TIMER_TICKS_PER_SECOND };
    EXPECT_EQ(duration_to_ticks(0), TX_NO_WAIT);
    EXPECT_EQ(duration_to_ticks(1), 1U);
    EXPECT_EQ(duration_to_ticks(nanoseconds_per_tick), 1U);
    EXPECT_EQ(duration_to_ticks(nanoseconds_per_tick + 1U), 2U);
    EXPECT_EQ(duration_to_ticks(std::numeric_limits<std::uint64_t>::max()), TX_WAIT_FOREVER - 1U);
}

TEST(RuntimeNotification, RetainsEarlySignalsCoalescesAndDoesNotReturnEarlyOnTimeout)
{
    runtime::Notification event;
    event.signal();
    event.signal();
    EXPECT_TRUE(event.waitUntil(std::chrono::steady_clock::now()));
    EXPECT_FALSE(event.waitUntil(std::chrono::steady_clock::now()));
    event.signal();
    event.clear();
    const auto deadline{ std::chrono::steady_clock::now() + 5ms };
    EXPECT_FALSE(event.waitUntil(deadline));
    EXPECT_GE(std::chrono::steady_clock::now(), deadline);
}

TEST(RuntimeThreadNotification, ConcurrentSignalsLeaveExactlyOnePermitAcrossWaits)
{
    runtime::ThreadNotification event;
    std::barrier cycle{ 3 };
    constexpr auto rounds{ 16 };
    const auto producer{ [&] {
        for (int i{}; i < rounds; ++i) {
            cycle.arrive_and_wait();
            event.signal();
            cycle.arrive_and_wait();
        }
    } };
    std::jthread first{ producer };
    std::jthread second{ producer };
    for (int i{}; i < rounds; ++i) {
        cycle.arrive_and_wait();
        cycle.arrive_and_wait();
        EXPECT_TRUE(event.waitUntil(std::chrono::steady_clock::now()));
        EXPECT_FALSE(event.waitUntil(std::chrono::steady_clock::now()));
    }
    const auto deadline{ std::chrono::steady_clock::now() + 5ms };
    EXPECT_FALSE(event.waitUntil(deadline));
    EXPECT_GE(std::chrono::steady_clock::now(), deadline);
}

template<class Event>
class NotificationCancellation : public ::testing::Test
{
};
using Notifications = ::testing::Types<runtime::Notification, runtime::ThreadNotification>;
TYPED_TEST_SUITE(NotificationCancellation, Notifications);

TYPED_TEST(NotificationCancellation, WakesAnIndefinitelyBlockedConsumerAndSupportsCancellation)
{
    TypeParam event;
    std::promise<bool> finished;
    auto future{ finished.get_future() };
    std::jthread worker{ [&](std::stop_token stop) {
        const std::stop_callback cancellation{ stop, [&] { event.signal(); } };
        finished.set_value(event.waitUntil(std::chrono::steady_clock::time_point::max()));
    } };
    EXPECT_EQ(future.wait_for(5ms), std::future_status::timeout);
    worker.request_stop();
    ASSERT_EQ(future.wait_for(100ms), std::future_status::ready);
    EXPECT_TRUE(future.get());
}
