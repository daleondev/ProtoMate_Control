// CMSIS/HAL register macros use fixed MMIO addresses and C pointer casts.
// NOLINTBEGIN(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
#include "profiling/Trace.hpp"
// CMSIS/HAL macros intentionally use C casts, fixed MMIO addresses and do-while wrappers.
// The line-specific exceptions below preserve the vendor register interface.
#include "Gpio.hpp"

#include "hal/stm32/HardwareSemaphore.hpp"
#include "hal/stm32/InterruptGuard.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <utility>

namespace hal
{
    namespace
    {
        constexpr std::uint32_t GPIO_INTERRUPT_PRIORITY{ 5U };

        void clear_pending(std::uint32_t mask) noexcept
        {
#if defined(CORE_CM4)
            __HAL_GPIO_EXTID2_CLEAR_IT(
              mask); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
#else
            __HAL_GPIO_EXTI_CLEAR_IT(
              mask); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
#endif
        }

        [[nodiscard]] auto gpio_port(gpio::Port port) noexcept -> GPIO_TypeDef*
        {
            switch (port) {
                using enum gpio::Port;
                case A:
                    return GPIOA; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case B:
                    return GPIOB; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case C:
                    return GPIOC; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case D:
                    return GPIOD; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case E:
                    return GPIOE; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case F:
                    return GPIOF; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case G:
                    return GPIOG; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case H:
                    return GPIOH; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case I:
                    return GPIOI; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case J:
                    return GPIOJ; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                case K:
                    return GPIOK; // NOLINT(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
            }
            return nullptr;
        }

        auto enable_port_clock(gpio::Port port) noexcept -> void
        {
            switch (port) {
                using enum gpio::Port;
                case A:
                    __HAL_RCC_GPIOA_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case B:
                    __HAL_RCC_GPIOB_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case C:
                    __HAL_RCC_GPIOC_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case D:
                    __HAL_RCC_GPIOD_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case E:
                    __HAL_RCC_GPIOE_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case F:
                    __HAL_RCC_GPIOF_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case G:
                    __HAL_RCC_GPIOG_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case H:
                    __HAL_RCC_GPIOH_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case I:
                    __HAL_RCC_GPIOI_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case J:
                    __HAL_RCC_GPIOJ_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
                case K:
                    __HAL_RCC_GPIOK_CLK_ENABLE(); // NOLINT(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-avoid-do-while,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
                    break;
            }
        }

        [[nodiscard]] constexpr auto pin_mask(std::uint8_t number) noexcept -> std::uint16_t
        {
            return static_cast<std::uint16_t>(1U << number);
        }

        [[nodiscard]] auto interrupt_for(std::uint8_t number) noexcept -> IRQn_Type
        {
            switch (number) {
                case 0U:
                    return EXTI0_IRQn;
                case 1U:
                    return EXTI1_IRQn;
                case 2U:
                    return EXTI2_IRQn;
                case 3U:
                    return EXTI3_IRQn;
                case 4U:
                    return EXTI4_IRQn;
                default:
                    constexpr auto last_grouped_line{ 9U };
                    if (number <= last_grouped_line) {
                        return EXTI9_5_IRQn;
                    }
                    return EXTI15_10_IRQn;
            }
        }

        [[nodiscard]] auto hal_pull(gpio::Pull pull) noexcept -> std::uint32_t
        {
            switch (pull) {
                using enum gpio::Pull;
                case Up:
                    return GPIO_PULLUP;
                case Down:
                    return GPIO_PULLDOWN;
                case None:
                    return GPIO_NOPULL;
            }
            return GPIO_NOPULL;
        }

        [[nodiscard]] auto input_mode(gpio::Edge edge) noexcept -> std::uint32_t
        {
            switch (edge) {
                using enum gpio::Edge;
                case Rising:
                    return GPIO_MODE_IT_RISING;
                case Falling:
                    return GPIO_MODE_IT_FALLING;
                case Both:
                    return GPIO_MODE_IT_RISING_FALLING;
                case None:
                    return GPIO_MODE_INPUT;
            }
            return GPIO_MODE_INPUT;
        }

        [[nodiscard]] auto output_mode(gpio::OutputType type, bool alternate) noexcept -> std::uint32_t
        {
            if (alternate) {
                return type == gpio::OutputType::OpenDrain ? GPIO_MODE_AF_OD : GPIO_MODE_AF_PP;
            }
            return type == gpio::OutputType::OpenDrain ? GPIO_MODE_OUTPUT_OD : GPIO_MODE_OUTPUT_PP;
        }

        [[nodiscard]] auto output_speed(gpio::Speed speed) noexcept -> std::uint32_t
        {
            switch (speed) {
                using enum gpio::Speed;
                case Low:
                    return GPIO_SPEED_FREQ_LOW;
                case Medium:
                    return GPIO_SPEED_FREQ_MEDIUM;
                case High:
                    return GPIO_SPEED_FREQ_HIGH;
                case VeryHigh:
                    return GPIO_SPEED_FREQ_VERY_HIGH;
            }
            return GPIO_SPEED_FREQ_LOW;
        }

        [[nodiscard]] auto hal_level(gpio::Level level) noexcept -> GPIO_PinState
        {
            return level == gpio::Level::High ? GPIO_PIN_SET : GPIO_PIN_RESET;
        }

        [[nodiscard]] auto gpio_level(GPIO_PinState state) noexcept -> gpio::Level
        {
            return state == GPIO_PIN_SET ? gpio::Level::High : gpio::Level::Low;
        }
    }

    auto GpioInput::initializeInterrupts() noexcept -> void
    {
        // Mask individual lines as well as their shared NVIC vectors: claiming
        // one line must not expose pending edges on other, unowned inputs.
        // CMSIS uses fixed MMIO addresses for the EXTI mask and pending registers.
        // NOLINTBEGIN(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
#if defined(CORE_CM4)
        EXTI_D2->IMR1 = EXTI_D2->IMR1 & ~static_cast<std::uint32_t>(GPIO_PIN_All);
        EXTI_D2->PR1 = GPIO_PIN_All;
#else
        EXTI_D1->IMR1 = EXTI_D1->IMR1 & ~static_cast<std::uint32_t>(GPIO_PIN_All);
        EXTI_D1->PR1 = GPIO_PIN_All;
#endif
        // Pending flags are core-local. Discard edges left by MX_GPIO_Init
        // before enabling any grouped NVIC interrupt; preserve the peer's flags.
        // NOLINTEND(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
        for (const auto irq :
             { EXTI0_IRQn, EXTI1_IRQn, EXTI2_IRQn, EXTI3_IRQn, EXTI4_IRQn, EXTI9_5_IRQn, EXTI15_10_IRQn }) {
            HAL_NVIC_DisableIRQ(irq);
            HAL_NVIC_ClearPendingIRQ(irq);
        }
    }

    GpioInput::GpioInput(gpio::InputConfiguration configuration)
      : m_configuration{ configuration }
      , m_port{ gpio_port(configuration.pin.port) }
      , m_pinMask{ pin_mask(configuration.pin.number) }
      , m_interrupt{ interrupt_for(configuration.pin.number) }
    {
        const stm32::InterruptGuard local_guard{};
        const stm32::HardwareSemaphore register_guard{ stm32::SemaphoreId::Gpio };
        if (!register_guard) {
            hal::panic("GPIO configuration lock timeout");
        }
        enable_port_clock(configuration.pin.port);

        if (configuration.edge != gpio::Edge::None) {
            HAL_NVIC_DisableIRQ(m_interrupt);
            if (!interruptLineAvailable(configuration.pin)) {
                std::terminate();
            }
            s_interruptRegistry[configuration.pin.number] = this;
        }

        GPIO_InitTypeDef gpio_configuration{};
        gpio_configuration.Pin = m_pinMask;
        gpio_configuration.Mode =
          configuration.alternate_function ? GPIO_MODE_AF_PP : input_mode(configuration.edge);
        gpio_configuration.Pull = hal_pull(configuration.pull);
        gpio_configuration.Speed = GPIO_SPEED_FREQ_LOW;
        gpio_configuration.Alternate = configuration.alternate_function.value_or(0U);
        HAL_GPIO_Init(m_port, &gpio_configuration);

        if (configuration.edge != gpio::Edge::None) {
            // NVIC pending state is shared by grouped EXTI lines. Clear only
            // this pin's peripheral flag so a previous owner cannot trigger
            // the new callback, while preserving other pins' pending edges.
            clear_pending(m_pinMask);
            HAL_NVIC_SetPriority(m_interrupt, GPIO_INTERRUPT_PRIORITY, 0U);
            HAL_NVIC_EnableIRQ(m_interrupt);
        }
    }

    GpioInput::~GpioInput()
    {
        const stm32::InterruptGuard local_guard{};
        const stm32::HardwareSemaphore register_guard{ stm32::SemaphoreId::Gpio };
        if (!register_guard) {
            hal::panic("GPIO configuration lock timeout");
        }
        if (m_configuration.edge != gpio::Edge::None) {
            HAL_NVIC_DisableIRQ(m_interrupt);
            HAL_GPIO_DeInit(m_port, m_pinMask);
            clear_pending(m_pinMask);
            s_interruptRegistry[m_configuration.pin.number] = nullptr;

            const bool group_still_used{ std::ranges::any_of(s_interruptRegistry, [&](const auto* input) {
                return input != nullptr && input->m_interrupt == m_interrupt;
            }) };
            if (group_still_used) {
                HAL_NVIC_EnableIRQ(m_interrupt);
            }
            else {
                HAL_NVIC_ClearPendingIRQ(m_interrupt);
            }
        }
        else {
            HAL_GPIO_DeInit(m_port, m_pinMask);
        }
    }

    auto GpioInput::read() const noexcept -> gpio::Level
    {
        return gpio_level(HAL_GPIO_ReadPin(m_port, m_pinMask));
    }

    auto GpioInput::setEdgeCallback(EdgeCallback callback) noexcept -> void
    {
        {
            // Exclude both EXTI and a task switch between concurrent setters.
            // Destroy the previous callback after leaving the critical section.
            const stm32::InterruptGuard interrupt_guard{};
            m_edgeCallback.swap(callback);
        }
    }

    auto GpioInput::interruptLineAvailable(gpio::Pin pin) noexcept -> bool
    {
        return pin.number < s_interruptRegistry.size() && s_interruptRegistry[pin.number] == nullptr;
    }

    auto GpioInput::dispatchEdge(std::uint16_t pin_mask_value) noexcept -> void
    {
        for (std::size_t number{}; number < s_interruptRegistry.size(); ++number) {
            auto* const input{ s_interruptRegistry[number] };
            if (input != nullptr && (pin_mask_value & pin_mask(static_cast<std::uint8_t>(number))) != 0U &&
                input->m_edgeCallback) {
                input->m_edgeCallback(input->read());
            }
        }
    }

    GpioOutput::GpioOutput(gpio::OutputConfiguration configuration)
      : m_port{ gpio_port(configuration.pin.port) }
      , m_pinMask{ pin_mask(configuration.pin.number) }
    {
        const stm32::InterruptGuard local_guard{};
        const stm32::HardwareSemaphore register_guard{ stm32::SemaphoreId::Gpio };
        if (!register_guard) {
            hal::panic("GPIO configuration lock timeout");
        }
        enable_port_clock(configuration.pin.port);
        HAL_GPIO_WritePin(m_port, m_pinMask, hal_level(configuration.initial_level));

        GPIO_InitTypeDef gpio_configuration{};
        gpio_configuration.Pin = m_pinMask;
        gpio_configuration.Mode =
          output_mode(configuration.type, configuration.alternate_function.has_value());
        gpio_configuration.Pull = hal_pull(configuration.pull);
        gpio_configuration.Speed = output_speed(configuration.speed);
        gpio_configuration.Alternate = configuration.alternate_function.value_or(0U);
        HAL_GPIO_Init(m_port, &gpio_configuration);
    }

    GpioOutput::~GpioOutput()
    {
        const stm32::InterruptGuard local_guard{};
        const stm32::HardwareSemaphore register_guard{ stm32::SemaphoreId::Gpio };
        if (!register_guard) {
            hal::panic("GPIO configuration lock timeout");
        }
        HAL_GPIO_DeInit(m_port, m_pinMask);
    }

    auto GpioOutput::read() const noexcept -> gpio::Level
    {
        return gpio_level(HAL_GPIO_ReadPin(m_port, m_pinMask));
    }

    auto GpioOutput::write(gpio::Level level) noexcept -> void
    {
        HAL_GPIO_WritePin(m_port, m_pinMask, hal_level(level));
    }

    auto GpioOutput::toggle() noexcept -> void
    {
        const stm32::InterruptGuard interrupt_guard{};
        // Toggle the output latch, not IDR: an open-drain output can be held
        // low externally even when its latch is high (released).
        HAL_GPIO_TogglePin(m_port, m_pinMask);
    }
}

// Match the vendor callback declaration, including its parameter spelling.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" void HAL_GPIO_EXTI_Callback(std::uint16_t GPIO_Pin) { hal::GpioInput::dispatchEdge(GPIO_Pin); }

namespace
{
    void core_exti(std::uint16_t pin)
    {
#if defined(CORE_CM4)
        // CMSIS peripheral access uses the MCU fixed-address register map.
        // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
        const auto mask{ EXTI_D2->IMR1 };
#else
        // CMSIS peripheral access uses the MCU fixed-address register map.
        // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
        const auto mask{ EXTI_D1->IMR1 };
#endif
        if ((mask & pin) != 0U) {
            HAL_GPIO_EXTI_IRQHandler(pin);
        }
    }
}
extern "C" void EXTI0_IRQHandler()
{
    profiling::interruptEnter();
    core_exti(GPIO_PIN_0);
    profiling::interruptExit();
}
extern "C" void EXTI1_IRQHandler()
{
    profiling::interruptEnter();
    core_exti(GPIO_PIN_1);
    profiling::interruptExit();
}
extern "C" void EXTI2_IRQHandler()
{
    profiling::interruptEnter();
    core_exti(GPIO_PIN_2);
    profiling::interruptExit();
}
extern "C" void EXTI3_IRQHandler()
{
    profiling::interruptEnter();
    core_exti(GPIO_PIN_3);
    profiling::interruptExit();
}
extern "C" void EXTI4_IRQHandler()
{
    profiling::interruptEnter();
    core_exti(GPIO_PIN_4);
    profiling::interruptExit();
}

extern "C" void EXTI9_5_IRQHandler()
{
    profiling::interruptEnter();
    core_exti(GPIO_PIN_5);
    core_exti(GPIO_PIN_6);
    core_exti(GPIO_PIN_7);
    core_exti(GPIO_PIN_8);
    core_exti(GPIO_PIN_9);
    profiling::interruptExit();
}

extern "C" void EXTI15_10_IRQHandler()
{
    profiling::interruptEnter();
    core_exti(GPIO_PIN_10);
    core_exti(GPIO_PIN_11);
    core_exti(GPIO_PIN_12);
    core_exti(GPIO_PIN_13);
    core_exti(GPIO_PIN_14);
    core_exti(GPIO_PIN_15);
    profiling::interruptExit();
}

// NOLINTEND(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
