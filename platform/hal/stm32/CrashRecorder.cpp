#include "CrashBank.hpp"

#include "boot/giga/format.h"
#include "hal/panic.h"
#include "hal/stm32/FaultShutdown.hpp"

#include <ratio>

#include <tx_api.h>

namespace hal::crash::stm32
{
    // The early exception path owns fixed, per-core storage and can interrupt archive maintenance.
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
    constinit volatile bool bank_owned{};
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
    constinit std::size_t armed_slot{ UNARMED };
    // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
    constinit Record snapshot{};
    namespace
    {
        struct ClockAnchor
        {
            std::uint64_t uptime_ms{};
            std::int64_t utc_ms{};
            std::uint32_t tick{};
        };
        // A fault can interrupt a clock update; publish the completed buffer with a single word write.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
        constinit std::array<ClockAnchor, 2> anchors{};
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
        constinit volatile unsigned current{};
        extern "C" volatile ULONG _tx_timer_system_clock;
        static_assert(TX_TIMER_TICKS_PER_SECOND == std::milli::den);

        struct Region
        {
            std::uintptr_t begin{}, end{};
            [[nodiscard]] constexpr bool contains(std::uintptr_t address, std::size_t size) const noexcept
            {
                return address >= begin && address < end && size <= end - address;
            }
        };
        constexpr Region AXI_RAM{ .begin = D1_AXISRAM_BASE, .end = 0x24080000U };
        constexpr Region AHB_RAM{ .begin = D2_AHBSRAM_BASE, .end = 0x30048000U };
        constexpr Region SRAM4{ .begin = D3_SRAM_BASE, .end = 0x38010000U };
#if defined(CORE_CM7)
        constexpr Region DTCM{ .begin = D1_DTCMRAM_BASE, .end = 0x20020000U };
        constexpr Region INSTRUCTIONS{ .begin = D1_ITCMRAM_BASE, .end = 0x8000U };
        constexpr Region ITCM_DATA{ .begin = INSTRUCTIONS.end, .end = 0x10000U };
#else
        constexpr Region INSTRUCTIONS{ .begin = D2_AXISRAM_BASE, .end = 0x10030800U };
#endif
        constexpr Region XIP_IMAGES{ .begin = GIGA_M4_IMAGE_ADDRESS, .end = GIGA_MANIFEST_ADDRESS };
        constexpr Region APP_SDRAM{ .begin = GIGA_PROFILE_BASE, .end = 0xC0800000U };

        bool ram(std::uintptr_t p, std::size_t n) noexcept
        {
            // Validate internal RAM only. External bus failure may itself be
            // the reason for this exception.
            return AXI_RAM.contains(p, n) || AHB_RAM.contains(p, n) ||
#if defined(CORE_CM7)
                   DTCM.contains(p, n) || ITCM_DATA.contains(p, n) ||
#endif
                   SRAM4.contains(p, n);
        }

        template<std::size_t N>
        void copy(std::array<char, N>& target, const char* text) noexcept
        {
            if (text == nullptr) {
                return;
            }
            // Validate each address before reading a possibly corrupt exception string.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            auto p{ reinterpret_cast<std::uintptr_t>(text) };
            for (std::size_t i{}; i < N - 1; ++i, ++p) {
                if (!ram(p, 1) && !INSTRUCTIONS.contains(p, 1) && !XIP_IMAGES.contains(p, 1) &&
                    !APP_SDRAM.contains(p, 1)) {
                    break;
                }
                target[i] = static_cast<const volatile char*>(text)[i];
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
        anchors[next] = { .uptime_ms = uptime_ms,
                          .utc_ms = utc_ms,
                          .tick = static_cast<std::uint32_t>(_tx_timer_system_clock) };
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
        // Cortex-M exposes fault status through the fixed SCB register block.
        // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference)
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
        const auto offset{ base(CORE) + (armed_slot * slot::BYTES) };
        armed_slot = UNARMED;
        // A terminal exception can interrupt its own archive read/receipt.
        // The interrupted owner never resumes. An unfinished write still has
        // to pass the hardware-ready check before any new flashword is started.
        const Guard guard{ BANK_ACQUIRE_LIMIT, true };
        if (guard && Bank::unlock()) {
            Bank bank{};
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
        // The CPU supplied this frame pointer. Screen its alignment and extent before use.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        const auto address{ reinterpret_cast<std::uintptr_t>(frame) };
        const bool valid_return{ exc_return == EXC_RETURN_HANDLER || exc_return == EXC_RETURN_THREAD_MSP ||
                                 exc_return == EXC_RETURN_THREAD_PSP ||
                                 exc_return == EXC_RETURN_HANDLER_FPU ||
                                 exc_return == EXC_RETURN_THREAD_MSP_FPU ||
                                 exc_return == EXC_RETURN_THREAD_PSP_FPU };
        constexpr std::uint32_t stacking_error{ SCB_CFSR_MSTKERR_Msk | SCB_CFSR_MUNSTKERR_Msk |
                                                SCB_CFSR_MLSPERR_Msk | SCB_CFSR_STKERR_Msk |
                                                SCB_CFSR_UNSTKERR_Msk | SCB_CFSR_LSPERR_Msk };
        constexpr std::size_t frame_words{ 8 };
        constexpr std::size_t stacked_lr{ 5 };
        constexpr std::size_t stacked_pc{ 6 };
        snapshot.sp = address;
        if (valid_return && address % alignof(std::uint32_t) == 0 &&
            // NOLINTNEXTLINE(clang-analyzer-core.FixedAddressDereference)
            (SCB->CFSR & stacking_error) == 0 && ram(address, frame_words * sizeof(*frame))) {
            // Both the basic and extended FP frame start with the eight core registers.
            snapshot.lr = frame[stacked_lr];
            snapshot.pc = frame[stacked_pc];
            snapshot.flags |= VALID_FRAME;
        }
        // This object's constants and code both reside in internal instruction RAM.
        const char* reason{};
        switch (__get_IPSR()) {
            case NVIC_USER_IRQ_OFFSET + HardFault_IRQn:
                reason = "HardFault";
                break;
            case NVIC_USER_IRQ_OFFSET + MemoryManagement_IRQn:
                reason = "MemManage";
                break;
            case NVIC_USER_IRQ_OFFSET + BusFault_IRQn:
                reason = "BusFault";
                break;
            case NVIC_USER_IRQ_OFFSET + UsageFault_IRQn:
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
        const HalPanicInfo info{
            .message = reason, .detail = nullptr, .file = nullptr, .function = nullptr, .line = 0
        };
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
