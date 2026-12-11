#include "Notification.hpp"
#include "runtime/threadx/Support.hpp"

#if defined(HAL_PLATFORM_STM32)
#include "hal/hal.hpp"
#include <tx_thread.h>
#endif

#include <array>
#include <stdexcept>

namespace runtime
{
    Notification::Notification()
    {
        static auto name{ std::to_array("notification") };
        if (!threadx::in_thread_context() || tx_semaphore_create(&m_event, name.data(), 0) != TX_SUCCESS) {
            throw std::runtime_error("notification creation failed");
        }
    }
    Notification::~Notification()
    {
        const auto status{ tx_semaphore_delete(&m_event) };
        if (status != TX_SUCCESS) {
            threadx::fatal_error("notification delete", status);
        }
    }
    void Notification::signal() noexcept
    {
#if defined(HAL_PLATFORM_STM32)
        // ThreadX's normal thread-context preemption path temporarily enables
        // interrupts. Never enter it inside the STEP generator's PRIMASK lock.
        const auto posture{ tx_interrupt_control(TX_INT_DISABLE) };
        _tx_thread_preempt_disable = _tx_thread_preempt_disable + 1U;
#endif
        const auto status{ tx_semaphore_ceiling_put(&m_event, 1U) };
#if defined(HAL_PLATFORM_STM32)
        _tx_thread_preempt_disable = _tx_thread_preempt_disable - 1U;
        if (_tx_thread_preempt_disable == 0U && _tx_thread_current_ptr != TX_NULL &&
            _tx_thread_current_ptr != _tx_thread_execute_ptr) {
            // CMSIS register access requests deferred PendSV scheduling.
            // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
            SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
            __DSB();
        }
        static_cast<void>(tx_interrupt_control(posture));
#endif
        if (status != TX_SUCCESS && status != TX_CEILING_EXCEEDED) {
            threadx::fatal_error("notification signal", status);
        }
    }
    void Notification::clear()
    {
        const auto status{ tx_semaphore_get(&m_event, TX_NO_WAIT) };
        if (status != TX_SUCCESS && status != TX_NO_INSTANCE) {
            threadx::fatal_error("notification clear", status);
        }
    }
    bool Notification::waitUntil(std::chrono::steady_clock::time_point deadline)
    {
        while (true) {
            ULONG ticks{ TX_WAIT_FOREVER };
            if (deadline != std::chrono::steady_clock::time_point::max()) {
                const auto now{ std::chrono::steady_clock::now() };
                ticks = deadline <= now
                          ? TX_NO_WAIT
                          : threadx::duration_to_ticks(static_cast<std::uint64_t>(
                              std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now).count()));
            }
            const auto status{ tx_semaphore_get(&m_event, ticks) };
            if (status == TX_SUCCESS) {
                return true;
            }
            if (status != TX_NO_INSTANCE) {
                threadx::fatal_error("notification wait", status);
            }
            if (ticks == TX_NO_WAIT || std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            // A tick-based timeout may return just before a steady-clock deadline.
        }
    }
}
