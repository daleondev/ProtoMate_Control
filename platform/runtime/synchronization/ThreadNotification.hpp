#pragma once

#include <atomic>
#include <chrono>
#include <semaphore>

namespace runtime
{
    // One consumer, any number of thread-context producers. The binary permit
    // remains available for an early signal and repeated signals coalesce.
    class ThreadNotification final
    {
      public:
        void signal() noexcept
        {
            if (!m_pending.exchange(true, std::memory_order_release)) {
                m_ready.release();
            }
        }

        bool waitUntil(std::chrono::steady_clock::time_point deadline)
        {
            using Clock = std::chrono::steady_clock;
            if (deadline == Clock::time_point::max()) {
                m_ready.acquire();
            }
            else {
                while (!m_ready.try_acquire_until(deadline)) {
                    if (Clock::now() >= deadline) {
                        // A producer can be preempted immediately before
                        // release. Its permit remains available to the next wait.
                        return false;
                    }
                }
            }
            // Also acquire the writes of producers whose signals coalesced.
            static_cast<void>(m_pending.exchange(false, std::memory_order_acquire));
            return true;
        }

      private:
        std::binary_semaphore m_ready{ 0 };
        std::atomic_bool m_pending{};
    };
}
