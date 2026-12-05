#pragma once

#include "hal/hal.hpp"
#include <cstdint>
#include <utility>

namespace hal::stm32
{
    enum class SemaphoreId : std::uint8_t
    {
        Rtc = 3,
        Rng = 4,
        Gpio = 5
    };

    // HSEM allocation: 0 boot; 1/2 core doorbells; 3 RTC; 4 RNG; 5 GPIO configuration; 6 crash flash.
    // The caller must also prevent reentry on its own core (interrupt guard or
    // local mutex). Bounded acquisition fails if a stopped peer owns the lock.
    class HardwareSemaphore final
    {
      public:
        HardwareSemaphore(HardwareSemaphore&&) = delete;
        auto operator=(HardwareSemaphore&&) -> HardwareSemaphore& = delete;

        explicit HardwareSemaphore(SemaphoreId id, std::uint32_t attempts = ACQUISITION_ATTEMPTS) noexcept
          : m_id{ id }
        {
            for (std::uint32_t attempt{}; attempt < attempts; ++attempt) {
                if (HAL_HSEM_FastTake(std::to_underlying(m_id)) == HAL_OK) {
                    __DMB();
                    m_owned = true;
                    break;
                }
            }
        }
        ~HardwareSemaphore()
        {
            if (m_owned) {
                __DMB();
                HAL_HSEM_Release(std::to_underlying(m_id), 0);
            }
        }
        HardwareSemaphore(const HardwareSemaphore&) = delete;
        HardwareSemaphore& operator=(const HardwareSemaphore&) = delete;
        explicit operator bool() const noexcept { return m_owned; }

      private:
        static constexpr std::uint32_t ACQUISITION_ATTEMPTS{ 100'000 };
        SemaphoreId m_id;
        bool m_owned{};
    };
}
