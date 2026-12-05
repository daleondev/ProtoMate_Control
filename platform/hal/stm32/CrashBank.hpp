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
    static_assert(LAST == FLASH_BANK2_BASE && LAST <= STORAGE_INTERNAL_ORIGIN);
    static_assert(CRASH_INTERNAL_ERASE_BYTES % slot::BYTES == 0);

    constexpr unsigned M4{ 4 }, M7{ 7 };
    constexpr unsigned BANK_ACQUIRE_LIMIT{ 2'000'000U };

    // CMSIS maps these registers at fixed addresses on both cores.
    inline auto& flash_registers() noexcept
    {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
        return *FLASH;
    }

    // Per-core guard: an exception can interrupt an owner on this same core.
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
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
                m_mine = true;
            }
            __set_PRIMASK(prior);
            if (m_mine) {
                while (attempts-- != 0U) {
                    // Atomic read/lock on the hardware semaphore register.
                    // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference)
                    if (semaphoreRegisters().RLR[BANK_SEMAPHORE] ==
                        (HSEM_CR_COREID_CURRENT | HSEM_RLR_LOCK)) {
                        __DMB();
                        m_held = true;
                        break;
                    }
                }
            }
        }
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;
        Guard(Guard&&) = delete;
        Guard& operator=(Guard&&) = delete;
        ~Guard()
        {
            if (m_held) {
                __DMB();
                semaphoreRegisters().R[BANK_SEMAPHORE] = HSEM_CR_COREID_CURRENT;
            }
            if (m_mine) {
                bank_owned = false;
            }
        }
        explicit operator bool() const noexcept { return m_held; }

      private:
        static auto semaphoreRegisters() noexcept -> HSEM_TypeDef&
        {
            // CMSIS exposes the hardware semaphore as a fixed register block.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
            return *HSEM;
        }
        bool m_mine{};
        bool m_held{};
    };

    // Register operations intentionally avoid HAL's global flash lock and tick-based waits.
    // The caller holds HSEM 6 for the entire transaction. Bank 2 is FileX-owned.
    class Bank
    {
      public:
        static constexpr unsigned PROGRAM_POLL_LIMIT{ 1'000'000U };
        static constexpr auto ERRORS{ FLASH_FLAG_ALL_ERRORS_BANK1 };
        static bool ready(unsigned budget) noexcept
        {
            while (budget-- != 0U) {
                if ((flash_registers().SR1 & (FLASH_SR_QW | FLASH_SR_BSY | FLASH_SR_WBNE)) == 0U) {
                    return true;
                }
            }
            return false;
        }
        static bool unlock() noexcept
        {
            if (!ready(PROGRAM_POLL_LIMIT)) {
                return false;
            }
            if ((flash_registers().CR1 & FLASH_CR_LOCK) != 0U) {
                flash_registers().KEYR1 = FLASH_KEY1;
                flash_registers().KEYR1 = FLASH_KEY2;
            }
            return (flash_registers().CR1 & FLASH_CR_LOCK) == 0U;
        }
        static void lock() noexcept { flash_registers().CR1 = flash_registers().CR1 | FLASH_CR_LOCK; }

        static bool read(std::size_t address, slot::Word& word) noexcept
        {
            if (address < FIRST || address > LAST - sizeof(word) || (address % sizeof(word)) != 0) {
                return false;
            }
            // Torn flashwords can fault on read. Scope BFHFNMIGN to just the
            // eight aligned loads, at FAULTMASK priority, as the FileX driver does.
            const auto mask{ __get_FAULTMASK() };
            __disable_fault_irq();
            // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference) -- CMSIS SCB register.
            const auto ccr{ SCB->CCR };
            SCB->CCR = ccr | SCB_CCR_BFHFNMIGN_Msk;
            flash_registers().CCR1 = FLASH_CCR_CLR_DBECCERR | FLASH_CCR_CLR_SNECCERR;
            __DSB();
            __ISB();
            // The guarded address is an aligned memory-mapped crash flashword.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
            const auto* source{ reinterpret_cast<volatile const std::uint32_t*>(address) };
            for (std::size_t i{}; i < word.size(); ++i) {
                word[i] = source[i];
            }
            __DSB();
            const auto bad{ flash_registers().SR1 & FLASH_SR_DBECCERR };
            flash_registers().CCR1 = FLASH_CCR_CLR_DBECCERR | FLASH_CCR_CLR_SNECCERR;
            SCB->CCR = ccr;
            __DSB();
            __ISB();
            __set_FAULTMASK(mask);
            return bad == 0;
        }
        static bool program(std::size_t address, const slot::Word& word) noexcept
        {
            if (address < FIRST || address > LAST - sizeof(word) || address % sizeof(word) != 0 ||
                !ready(PROGRAM_POLL_LIMIT)) {
                return false;
            }
            flash_registers().CCR1 = ERRORS | FLASH_CCR_CLR_EOP;
            flash_registers().CR1 = flash_registers().CR1 | FLASH_CR_PG;
            __ISB();
            __DSB();
            // Program the screened flashword through eight ordered volatile writes.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
            auto* target{ reinterpret_cast<volatile std::uint32_t*>(address) };
            for (auto part : word) {
                *target++ = part;
            }
            __ISB();
            __DSB();
            const bool ok{ ready(PROGRAM_POLL_LIMIT) && (flash_registers().SR1 & ERRORS) == 0 };
            flash_registers().CR1 = flash_registers().CR1 & ~FLASH_CR_PG;
            return ok;
        }
    };
#if defined(CORE_CM4)
    inline constexpr unsigned CORE{ M4 };
#else
    inline constexpr unsigned CORE{ M7 };
#endif
    constexpr std::uint32_t base(unsigned core) noexcept { return core == M4 ? FIRST : CRASH_M7_ORIGIN; }
    inline constexpr std::size_t UNARMED{ SLOTS };
    // Per-core, fixed storage available even when a fault has interrupted the allocator or scheduler.
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
    extern std::size_t armed_slot;
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
    extern Record snapshot;
    void store_fault() noexcept;
}
