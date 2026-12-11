// CMSIS/HAL register macros use fixed MMIO addresses and C pointer casts.
// NOLINTBEGIN(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
#include "hal/hal.hpp"
#include "libc/cpu_clock.h"
#include <tx_api.h>

#include <cstdint>

extern "C" {
extern void* _tx_thread_system_stack_ptr;
// CMSIS startup assembly exports this exact linker symbol.
// NOLINTNEXTLINE(readability-identifier-naming)
extern std::uint32_t g_pfnVectors[];
void _tx_timer_interrupt();
void _tx_execution_isr_enter();
void _tx_execution_isr_exit();
}

namespace
{
    constexpr unsigned KERNEL_SERVICE_PRIORITY{ 15 };
    // Each image has its own state and core-local SysTick/NVIC registers.
    // Startup/SysTick handoff, accessed only while interrupts are disabled or in SysTick.
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
    volatile bool kernel_tick_ready{};
}

extern "C" void _tx_initialize_low_level()
{
    __disable_irq();
    _tx_thread_system_stack_ptr = reinterpret_cast<void*>(g_pfnVectors[0]);
    SCB->VTOR = reinterpret_cast<std::uintptr_t>(g_pfnVectors);
    __DSB();
    __ISB();
    NVIC_SetPriority(SVCall_IRQn, KERNEL_SERVICE_PRIORITY);
    NVIC_SetPriority(PendSV_IRQn, KERNEL_SERVICE_PRIORITY);
    SysTick->CTRL = 0;
    SysTick->LOAD = (SystemCoreClock / TX_TIMER_TICKS_PER_SECOND) - 1;
    SysTick->VAL = 0;
    NVIC_SetPriority(SysTick_IRQn, 4);
    kernel_tick_ready = true;
    __DSB();
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
}

extern "C" void SysTick_Handler()
{
    // Before the scheduler starts, HAL initialization still needs its tick.
    if (!kernel_tick_ready) {
        HAL_IncTick();
        return;
    }
    _tx_execution_isr_enter();
    // Sample even if one thread runs continuously or the scheduler stays idle.
    runtime_cpu_clock_sample();
    HAL_IncTick();
    _tx_timer_interrupt();
    _tx_execution_isr_exit();
}

// NOLINTEND(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
