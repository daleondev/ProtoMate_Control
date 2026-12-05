#pragma once

#include "boot/giga/InternalFlashLayout.h"
#include "hal/crash/Slot.hpp"
#include "stm32h7xx_hal.h"

namespace hal::crash::stm32
{
    constexpr std::uint32_t FIRST{ CRASH_M4_ORIGIN }, LAST{ CRASH_M7_ORIGIN + CRASH_INTERNAL_ERASE_BYTES };
    constexpr std::size_t SLOTS{ CRASH_INTERNAL_ERASE_BYTES / slot::BYTES };
    constexpr std::uint32_t BANK_SEMAPHORE{ 6 };
    static_assert(CRASH_M7_ORIGIN == CRASH_M4_ORIGIN + CRASH_INTERNAL_ERASE_BYTES);
    static_assert(LAST == 0x08100000U && LAST <= STORAGE_INTERNAL_ORIGIN);
    static_assert(CRASH_INTERNAL_ERASE_BYTES % slot::BYTES == 0);

    // Per-core guard: an exception can interrupt an owner on this same core.
    extern volatile bool bank_owned;
    class Guard
    {
      public:
        explicit Guard(unsigned attempts, bool terminal = false) noexcept
        {
            const auto prior{ __get_PRIMASK() };
            __disable_irq();
            if (!bank_owned || terminal) {
                bank_owned = true;
                mine = true;
            }
            __set_PRIMASK(prior);
            if (mine) {
                while (attempts-- != 0U) {
                    if (HSEM->RLR[BANK_SEMAPHORE] == (HSEM_CR_COREID_CURRENT | HSEM_RLR_LOCK)) {
                        __DMB();
                        held = true;
                        break;
                    }
                }
            }
        }
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;
        ~Guard()
        {
            if (held) {
                __DMB();
                HSEM->R[BANK_SEMAPHORE] = HSEM_CR_COREID_CURRENT;
            }
            if (mine) {
                bank_owned = false;
            }
        }
        explicit operator bool() const noexcept { return held; }

      private:
        bool mine{}, held{};
    };

    // Register operations intentionally avoid HAL's global flash lock and tick-based waits.
    // The caller holds HSEM 6 for the entire transaction. Bank 2 is FileX-owned.
    class Bank
    {
      public:
        static constexpr auto errors{ FLASH_FLAG_ALL_ERRORS_BANK1 };
        static bool ready(unsigned budget) noexcept
        {
            while (budget-- != 0U) {
                if ((FLASH->SR1 & (FLASH_SR_QW | FLASH_SR_BSY | FLASH_SR_WBNE)) == 0U) {
                    return true;
                }
            }
            return false;
        }
        static bool unlock() noexcept
        {
            if (!ready(1'000'000U)) {
                return false;
            }
            if ((FLASH->CR1 & FLASH_CR_LOCK) != 0U) {
                FLASH->KEYR1 = FLASH_KEY1;
                FLASH->KEYR1 = FLASH_KEY2;
            }
            return (FLASH->CR1 & FLASH_CR_LOCK) == 0U;
        }
        static void lock() noexcept { FLASH->CR1 = FLASH->CR1 | FLASH_CR_LOCK; }

        static bool read(std::size_t address, slot::Word& word) noexcept
        {
            if (address < FIRST || address > LAST - sizeof(word) || (address % sizeof(word)) != 0) {
                return false;
            }
            // Torn flashwords can fault on read. Scope BFHFNMIGN to just the
            // eight aligned loads, at FAULTMASK priority, as the FileX driver does.
            const auto mask{ __get_FAULTMASK() };
            __disable_fault_irq();
            const auto ccr{ SCB->CCR };
            SCB->CCR = ccr | SCB_CCR_BFHFNMIGN_Msk;
            FLASH->CCR1 = FLASH_CCR_CLR_DBECCERR | FLASH_CCR_CLR_SNECCERR;
            __DSB();
            __ISB();
            const auto* source{ reinterpret_cast<volatile const std::uint32_t*>(address) };
            for (std::size_t i{}; i < word.size(); ++i) {
                word[i] = source[i];
            }
            __DSB();
            const auto bad{ FLASH->SR1 & FLASH_SR_DBECCERR };
            FLASH->CCR1 = FLASH_CCR_CLR_DBECCERR | FLASH_CCR_CLR_SNECCERR;
            SCB->CCR = ccr;
            __DSB();
            __ISB();
            __set_FAULTMASK(mask);
            return bad == 0;
        }
        static bool program(std::size_t address, const slot::Word& word) noexcept
        {
            if (address < FIRST || address > LAST - sizeof(word) || address % sizeof(word) != 0 ||
                !ready(1'000'000U)) {
                return false;
            }
            FLASH->CCR1 = errors | FLASH_CCR_CLR_EOP;
            FLASH->CR1 = FLASH->CR1 | FLASH_CR_PG;
            __ISB();
            __DSB();
            auto* target{ reinterpret_cast<volatile std::uint32_t*>(address) };
            for (auto part : word) {
                *target++ = part;
            }
            __ISB();
            __DSB();
            const bool ok{ ready(1'000'000U) && (FLASH->SR1 & errors) == 0 };
            FLASH->CR1 = FLASH->CR1 & ~FLASH_CR_PG;
            return ok;
        }
    };
    inline constexpr auto CORE =
#if defined(CORE_CM4)
      4U;
#else
      7U;
#endif
    inline constexpr std::uint32_t base(unsigned core) noexcept
    {
        return core == 4 ? FIRST : CRASH_M7_ORIGIN;
    }
    inline constexpr std::size_t UNARMED{ SLOTS };
    extern std::size_t armed_slot;
    extern Record snapshot;
    void store_fault() noexcept;
}
