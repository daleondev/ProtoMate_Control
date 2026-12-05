#include "CrashBank.hpp"

#include "boot/giga/format.h"
#include "hal/panic.h"
#include "hal/stm32/FaultShutdown.hpp"

#include <tx_api.h>

namespace hal::crash::stm32
{
    volatile bool bank_owned{};
    std::size_t armed_slot{ UNARMED };
    Record snapshot{};
    namespace
    {
        struct ClockAnchor
        {
            std::uint64_t uptime_ms{};
            std::int64_t utc_ms{};
            std::uint32_t tick{};
        };
        ClockAnchor anchors[2]{};
        volatile unsigned current{};
        extern "C" volatile ULONG _tx_timer_system_clock;
        static_assert(TX_TIMER_TICKS_PER_SECOND == 1000);

        constexpr bool inside(std::uintptr_t p, std::size_t n, std::uintptr_t lo, std::uintptr_t hi) noexcept
        {
            return p >= lo && p < hi && n <= hi - p;
        }

        bool ram(std::uintptr_t p, std::size_t n) noexcept
        {
            // Validate internal RAM only. External bus failure may itself be
            // the reason for this exception.
            return inside(p, n, 0x24000000U, 0x24080000U) || inside(p, n, 0x30000000U, 0x30048000U) ||
#if defined(CORE_CM7)
                   inside(p, n, 0x20000000U, 0x20020000U) || inside(p, n, 0x8000U, 0x10000U) ||
#endif
                   inside(p, n, 0x38000000U, 0x38010000U);
        }

        template<std::size_t N>
        void copy(std::array<char, N>& target, const char* text) noexcept
        {
            if (text == nullptr) {
                return;
            }
            auto p{ reinterpret_cast<std::uintptr_t>(text) };
            for (std::size_t i{}; i < N - 1; ++i, ++p) {
                constexpr std::uintptr_t instructions{ CORE == 4 ? 0x10000000U : 0U };
                constexpr std::uintptr_t instruction_end{ CORE == 4 ? 0x10030800U : 0x8000U };
                if (!ram(p, 1) && !inside(p, 1, instructions, instruction_end) &&
                    !inside(p, 1, GIGA_M4_IMAGE_ADDRESS, GIGA_MANIFEST_ADDRESS) &&
                    !inside(p, 1, 0xC0400000U, 0xC0800000U)) {
                    break;
                }
                target[i] = *reinterpret_cast<const volatile char*>(p);
                if (target[i] == 0) {
                    return;
                }
            }
            snapshot.flags |= TRUNCATED;
        }
    }

    void clock_anchor(std::uint64_t uptime_ms, std::int64_t utc_ms) noexcept
    {
        const auto mask{ __get_PRIMASK() };
        __disable_irq();
        const auto next{ 1U - current };
        anchors[next] = { uptime_ms, utc_ms, static_cast<std::uint32_t>(_tx_timer_system_clock) };
        __DMB();
        current = next;
        __set_PRIMASK(mask);
    }

    void store_fault() noexcept
    {
        if (armed_slot == UNARMED) {
            return;
        }
        const auto anchor{ anchors[current] };
        const auto elapsed{ static_cast<std::uint32_t>(_tx_timer_system_clock - anchor.tick) };
        snapshot.uptime_ms = anchor.uptime_ms + elapsed;
        if (anchor.utc_ms > 0) {
            snapshot.utc_ms = anchor.utc_ms + elapsed;
            snapshot.flags |= VALID_UTC;
        }
        snapshot.core = CORE;
        snapshot.ipsr = __get_IPSR();
        snapshot.cfsr = SCB->CFSR;
        snapshot.hfsr = SCB->HFSR;
        if ((snapshot.cfsr & SCB_CFSR_BFARVALID_Msk) != 0) {
            snapshot.bfar = SCB->BFAR;
            snapshot.flags |= VALID_BFAR;
        }
        if ((snapshot.cfsr & SCB_CFSR_MMARVALID_Msk) != 0) {
            snapshot.mmfar = SCB->MMFAR;
            snapshot.flags |= VALID_MMFAR;
        }
        const auto offset{ base(CORE) + armed_slot * slot::BYTES };
        armed_slot = UNARMED;
        // A terminal exception can interrupt its own archive read/receipt.
        // The interrupted owner never resumes. An unfinished write still has
        // to pass the hardware-ready check before any new flashword is started.
        const Guard guard{ 2'000'000U, true };
        if (guard && Bank::unlock()) {
            Bank bank;
            static_cast<void>(slot::capture(bank, offset, snapshot));
            Bank::lock();
        }
    }

    extern "C" [[noreturn]] void giga_software_capture(const HalPanicInfo* info,
                                                       std::uint32_t column) noexcept
    {
        snapshot.line = info->line;
        snapshot.column = column;
        copy(snapshot.message, info->message);
        copy(snapshot.detail, info->detail);
        copy(snapshot.file, info->file);
        copy(snapshot.function, info->function);
        store_fault();
        hal_panic_handler(info);
    }

    extern "C" [[noreturn]] void giga_exception_capture(const std::uint32_t* frame,
                                                        std::uint32_t exc_return) noexcept
    {
        hal::stm32::shutdown_motion_on_fault();
        const auto address{ reinterpret_cast<std::uintptr_t>(frame) };
        const bool valid_return{ exc_return == 0xFFFFFFF1U || exc_return == 0xFFFFFFF9U ||
                                 exc_return == 0xFFFFFFFDU || exc_return == 0xFFFFFFE1U ||
                                 exc_return == 0xFFFFFFE9U || exc_return == 0xFFFFFFEDU };
        constexpr std::uint32_t stacking_error{ SCB_CFSR_MSTKERR_Msk | SCB_CFSR_MUNSTKERR_Msk |
                                                SCB_CFSR_MLSPERR_Msk | SCB_CFSR_STKERR_Msk |
                                                SCB_CFSR_UNSTKERR_Msk | SCB_CFSR_LSPERR_Msk };
        snapshot.sp = address;
        if (valid_return && (address & 3U) == 0 && (SCB->CFSR & stacking_error) == 0 &&
            ram(address, 8U * sizeof(*frame))) {
            // Both the basic and extended FP frame start with the eight core registers.
            snapshot.lr = frame[5];
            snapshot.pc = frame[6];
            snapshot.flags |= VALID_FRAME;
        }
        // This object's constants and code both reside in internal instruction RAM.
        const char* reason{};
        switch (__get_IPSR()) {
            case 3:
                reason = "HardFault";
                break;
            case 4:
                reason = "MemManage";
                break;
            case 5:
                reason = "BusFault";
                break;
            case 6:
                reason = "UsageFault";
                break;
            default:
                reason = "Cortex exception";
                break;
        }
        std::size_t length{};
        while (reason[length] != 0) {
            snapshot.message[length] = reason[length];
            ++length;
        }
        snapshot.message[length] = 0;
        store_fault();
        const HalPanicInfo info{ reason, nullptr, nullptr, nullptr, 0 };
        hal_panic_handler(&info);
    }
}

namespace hal::crash
{
    std::uint64_t boot_id() noexcept { return stm32::snapshot.boot; }
    std::span<const std::uint32_t, Record::PAIR_ID_WORDS> firmware_pair_id() noexcept
    {
        return stm32::snapshot.pair_id;
    }
    void set_clock(std::uint64_t uptime_ms, std::int64_t utc_ms) noexcept
    {
        stm32::clock_anchor(uptime_ms, utc_ms);
    }
}
