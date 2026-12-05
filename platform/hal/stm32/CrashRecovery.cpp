#include "CrashBank.hpp"

#include "boot/giga/format.h"

namespace hal::crash
{
    using namespace stm32;
    namespace
    {
        constexpr std::size_t TOTAL{ 2 * SLOTS };
        auto* const armed_at_boot{ reinterpret_cast<volatile std::uint32_t*>(GIGA_CRASH_ARMED_ADDRESS) };
#if defined(CORE_CM7)
        std::size_t cursor{};
#endif
        std::size_t prepare(unsigned core, bool allow_erase) noexcept
        {
            Bank media;
            std::size_t available{ UNARMED };
            bool ours{}, pending{};
            for (std::size_t i{}; i < SLOTS; ++i) {
                const auto at{ base(core) + i * slot::BYTES };
                slot::Word header{};
                if (!media.read(at, header)) {
                    // A claim/payload interrupted during programming has invalid ECC.
                    continue;
                }
                if (header[0] == slot::ERASED && slot::blank(media, at)) {
                    if (available == UNARMED) {
                        available = i;
                    }
                    continue;
                }
                if (header[0] != slot::MAGIC || header[1] != 1) {
                    // Reserved addresses can still contain unrelated old firmware.
                    // Never erase or adopt an unrecognized sector.
                    return UNARMED;
                }
                ours = true;
                Record record{};
                if (slot::recover(media, at, record) == slot::State::Pending) {
                    pending = true;
                }
            }
#if defined(CORE_CM7)
            if (available == UNARMED && ours && !pending && allow_erase && Bank::unlock()) {
                // The M4 is parked and application threads have not started.
                // Only boot maintenance erases; exceptions program blank words.
                const auto number{ core == 4 ? CRASH_M4_FIRST_SECTOR : CRASH_M7_FIRST_SECTOR };
                FLASH->CCR1 = Bank::errors | FLASH_CCR_CLR_EOP;
                const auto cr{ FLASH->CR1 & ~(FLASH_CR_SNB | FLASH_CR_PSIZE) };
                FLASH->CR1 = cr | FLASH_VOLTAGE_RANGE_3 | FLASH_CR_SER | (number << FLASH_CR_SNB_Pos);
                FLASH->CR1 = FLASH->CR1 | FLASH_CR_START;
                __DSB();
                const bool ok{ Bank::ready(200'000'000U) && (FLASH->SR1 & Bank::errors) == 0 };
                FLASH->CR1 = FLASH->CR1 & ~(FLASH_CR_SER | FLASH_CR_SNB);
                Bank::lock();
                if (ok && slot::blank(media, base(core))) {
                    available = 0;
                }
            }
#else
            static_cast<void>(allow_erase);
            static_cast<void>(ours);
            static_cast<void>(pending);
#endif
            return available;
        }

#if defined(CORE_CM7)
        std::uint64_t new_boot_id() noexcept
        {
            // Bootstrap has already selected a running HSI48 for the RNG.
            __HAL_RCC_RNG_CLK_ENABLE();
            RNG->CR = RNG->CR | RNG_CR_RNGEN;
            std::uint64_t id{};
            for (unsigned word{}; word < 2; ++word) {
                unsigned remaining{ 2'000'000 };
                while (remaining && (RNG->SR & RNG_SR_DRDY) == 0) {
                    --remaining;
                }
                if (!remaining || (RNG->SR & (RNG_SR_CECS | RNG_SR_SECS)) != 0) {
                    return 0;
                }
                id = (id << 32U) | RNG->DR;
            }
            return id;
        }
#endif
    }

    extern "C" void giga_crash_initialize() noexcept
    {
        static_assert(sizeof(GigaHandoff) == GIGA_CRASH_BOOT_ADDRESS - GIGA_HANDOFF_ADDRESS);
        auto* shared_boot{ reinterpret_cast<volatile std::uint64_t*>(GIGA_CRASH_BOOT_ADDRESS) };
#if defined(CORE_CM7)
        armed_at_boot[0] = 0;
        armed_at_boot[1] = 0;
        *shared_boot = new_boot_id();
        __DMB();
#endif
        snapshot.boot = *shared_boot;
        // The bootstrap validated this memory-mapped manifest before starting either core.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto* manifest{ reinterpret_cast<const GigaManifest*>(GIGA_MANIFEST_ADDRESS) };
        snapshot.pair_id = std::to_array(manifest->pair_id);
        __HAL_RCC_HSEM_CLK_ENABLE();
        const Guard guard{ 2'000'000U };
        if (guard) {
#if defined(CORE_CM7)
            // Disable reclamation if the fresh random generation was unavailable.
            static_cast<void>(prepare(4, snapshot.boot != 0));
#endif
            armed_slot = prepare(CORE, snapshot.boot != 0);
        }
        armed_at_boot[CORE == 4 ? 0 : 1] = armed_slot != UNARMED;
        __DMB();
    }

#if defined(CORE_CM7)
    Arming arming() noexcept { return { armed_at_boot[0] != 0, armed_at_boot[1] != 0 }; }

    bool next(Pending& pending) noexcept
    {
        const Guard guard{ 10'000U };
        if (!guard) {
            return false;
        }
        Bank media;
        for (; cursor < TOTAL; ++cursor) {
            const auto core{ cursor < SLOTS ? 4U : 7U };
            const auto index{ cursor % SLOTS };
            if (slot::recover(media, base(core) + index * slot::BYTES, pending.record) ==
                  slot::State::Pending &&
                pending.record.core == core) {
                pending.slot = index;
                return true;
            }
        }
        return false;
    }

    bool acknowledge(const Pending& pending) noexcept
    {
        const auto core{ pending.record.core };
        if ((core != 4 && core != 7) || pending.slot >= SLOTS ||
            cursor != (core == 4 ? 0U : SLOTS) + pending.slot) {
            return false;
        }
        const Guard guard{ 10'000U };
        if (!guard || !Bank::unlock()) {
            return false;
        }
        Bank media;
        const bool written{ slot::acknowledge(
          media, base(core) + pending.slot * slot::BYTES, pending.record) };
        Bank::lock();
        if (written) {
            ++cursor;
        }
        return written;
    }
#endif
}
