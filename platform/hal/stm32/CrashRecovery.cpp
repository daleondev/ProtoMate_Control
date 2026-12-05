#include "CrashBank.hpp"

#include "boot/giga/format.h"

#include <limits>

namespace hal::crash
{
    using namespace stm32;
    namespace
    {
        struct CrashHandoff
        {
            volatile std::uint64_t boot{};
            std::array<volatile std::uint32_t, 2> armed{};
        };
        static_assert(offsetof(CrashHandoff, armed) == GIGA_CRASH_ARMED_ADDRESS - GIGA_CRASH_BOOT_ADDRESS);
        auto handoff() noexcept -> CrashHandoff&
        {
            // Fixed shared SRAM immediately following the bootstrap's GigaHandoff.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
            return *reinterpret_cast<CrashHandoff*>(GIGA_CRASH_BOOT_ADDRESS);
        }
#if defined(CORE_CM7)
        constexpr std::size_t TOTAL{ 2 * SLOTS };
        constexpr unsigned ARCHIVE_POLL_LIMIT{ 10'000U };
        // Only the archive worker advances the per-boot cursor, after durable publication.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
        constinit std::size_t cursor{};
#endif
        std::size_t prepare(unsigned core, bool allow_erase) noexcept
        {
            Bank media{};
            std::size_t available{ UNARMED };
            bool ours{};
            bool pending{};
            for (std::size_t i{}; i < SLOTS; ++i) {
                const auto at{ base(core) + (i * slot::BYTES) };
                slot::Word header{};
                if (!Bank::read(at, header)) {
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
                const auto number{ core == M4 ? CRASH_M4_FIRST_SECTOR : CRASH_M7_FIRST_SECTOR };
                flash_registers().CCR1 = Bank::ERRORS | FLASH_CCR_CLR_EOP;
                const auto cr{ flash_registers().CR1 & ~(FLASH_CR_SNB | FLASH_CR_PSIZE) };
                flash_registers().CR1 =
                  cr | FLASH_VOLTAGE_RANGE_3 | FLASH_CR_SER | (number << FLASH_CR_SNB_Pos);
                flash_registers().CR1 = flash_registers().CR1 | FLASH_CR_START;
                __DSB();
                constexpr unsigned erase_poll_limit{ 200'000'000U };
                const bool ok{ Bank::ready(erase_poll_limit) && (flash_registers().SR1 & Bank::ERRORS) == 0 };
                flash_registers().CR1 = flash_registers().CR1 & ~(FLASH_CR_SER | FLASH_CR_SNB);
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
            // HAL performs a required read-back after enabling the peripheral clock.
            // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr,cppcoreguidelines-avoid-do-while)
            __HAL_RCC_RNG_CLK_ENABLE();
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr)
            auto& rng{ *RNG };
            rng.CR = rng.CR | RNG_CR_RNGEN;
            std::uint64_t id{};
            for (unsigned word{}; word < 2; ++word) {
                constexpr unsigned rng_poll_limit{ 2'000'000 };
                unsigned remaining{ rng_poll_limit };
                while (remaining && (rng.SR & RNG_SR_DRDY) == 0) {
                    --remaining;
                }
                if (!remaining || (rng.SR & (RNG_SR_CECS | RNG_SR_SECS)) != 0) {
                    return 0;
                }
                id = (id << std::numeric_limits<std::uint32_t>::digits) | rng.DR;
            }
            return id;
        }
#endif
    }

    extern "C" void giga_crash_initialize() noexcept
    {
        static_assert(sizeof(GigaHandoff) == GIGA_CRASH_BOOT_ADDRESS - GIGA_HANDOFF_ADDRESS);
        // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference) -- bootstrap handoff SRAM.
        auto& shared{ handoff() };
#if defined(CORE_CM7)
        shared.armed[0] = 0;
        shared.armed[1] = 0;
        shared.boot = new_boot_id();
        __DMB();
#endif
        snapshot.boot = shared.boot;
        // The bootstrap validated this memory-mapped manifest before starting either core.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto* manifest{ reinterpret_cast<const GigaManifest*>(GIGA_MANIFEST_ADDRESS) };
        snapshot.pair_id = std::to_array(manifest->pair_id);
        // HAL accesses the fixed RCC register and reads back the new clock setting.
        // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference,cppcoreguidelines-pro-type-cstyle-cast,performance-no-int-to-ptr,cppcoreguidelines-avoid-do-while)
        __HAL_RCC_HSEM_CLK_ENABLE();
        const Guard guard{ BANK_ACQUIRE_LIMIT };
        if (guard) {
#if defined(CORE_CM7)
            // Disable reclamation if the fresh random generation was unavailable.
            static_cast<void>(prepare(M4, snapshot.boot != 0));
#endif
            armed_slot = prepare(CORE, snapshot.boot != 0);
        }
        shared.armed[CORE == M4 ? 0 : 1] = armed_slot != UNARMED;
        __DMB();
    }

#if defined(CORE_CM7)
    Arming arming() noexcept
    {
        // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference) -- bootstrap handoff SRAM.
        const auto& shared{ handoff() };
        return { .m4 = shared.armed[0] != 0, .m7 = shared.armed[1] != 0 };
    }

    bool next(Pending& pending) noexcept
    {
        const Guard guard{ ARCHIVE_POLL_LIMIT };
        if (!guard) {
            return false;
        }
        Bank media{};
        for (; cursor < TOTAL; ++cursor) {
            const auto core{ cursor < SLOTS ? M4 : M7 };
            const auto index{ cursor % SLOTS };
            if (slot::recover(media, base(core) + (index * slot::BYTES), pending.record) ==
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
        if ((core != M4 && core != M7) || pending.slot >= SLOTS ||
            cursor != (core == M4 ? 0U : SLOTS) + pending.slot) {
            return false;
        }
        const Guard guard{ ARCHIVE_POLL_LIMIT };
        if (!guard || !Bank::unlock()) {
            return false;
        }
        Bank media{};
        const bool written{ slot::acknowledge(
          media, base(core) + (pending.slot * slot::BYTES), pending.record) };
        Bank::lock();
        if (written) {
            ++cursor;
        }
        return written;
    }
#endif
}
