#include "Storage.hpp"
#include "boot/giga/SdramLayout.h"
#include <array>
#include <cstdint>
#if defined(CORE_CM7)
#include "network/ByteAccess.h"
#include "stm32h7xx_hal.h"
#endif

namespace ui::opcua
{
    namespace
    {
        constexpr std::size_t CACHE_LINE_BYTES{ 32 };
#if defined(PROTOMATE_OPCUA_HOST_MEASURE_BYTES)
        constexpr std::size_t ARENA_BYTES{ PROTOMATE_OPCUA_HOST_MEASURE_BYTES };
#else
        // Host allocator metadata scales with pointer width; both targets keep
        // the same bounded number of nodes, sessions and subscriptions.
        constexpr std::size_t ARENA_BYTES{ GIGA_OPCUA_BYTES * (sizeof(void*) / sizeof(std::uint32_t)) };
#endif
        alignas(CACHE_LINE_BYTES)
#if defined(CORE_CM7)
          __attribute__((section(".opcua_sdram")))
#endif
          // The server owns this backing storage for the lifetime of the process.
          // NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
          std::array<std::byte, ARENA_BYTES> arena{};

#if defined(CORE_CM7)
        static_assert(ARENA_BYTES == GIGA_OPCUA_BYTES);
        constexpr std::size_t COPY_BYTES{ 257 }, DESTINATION{ 512 };
        constexpr std::int32_t TEST_WINDOW_BYTES{ 1024 };
        constexpr std::byte test_byte(unsigned index)
        {
            constexpr unsigned stride{ 37 };
            constexpr unsigned seed{ 11 };
            return static_cast<std::byte>((index * stride) + seed);
        }

        struct CopyOffsets
        {
            unsigned source, destination;
        };

        bool verify_copy(CopyOffsets offsets)
        {
            auto* source{ arena.data() + offsets.source };
            auto* destination{ arena.data() + DESTINATION + offsets.destination };
            for (unsigned i{}; i < COPY_BYTES; ++i) {
                source[i] = test_byte(i);
            }
            SCB_CleanInvalidateDCache_by_Addr(arena.data(), TEST_WINDOW_BYTES);
            network_memcpy(destination, source, COPY_BYTES);
            SCB_CleanInvalidateDCache_by_Addr(arena.data(), TEST_WINDOW_BYTES);
            for (unsigned i{}; i < COPY_BYTES; ++i) {
                if (destination[i] != test_byte(i)) {
                    return false;
                }
            }
            if (network_memcmp(source, destination, COPY_BYTES)) {
                return false;
            }
            network_memmove(destination + 1, destination, COPY_BYTES);
            return network_memcmp(source, destination + 1, COPY_BYTES) == 0;
        }
#endif
    }

    std::span<std::byte> server_storage() noexcept { return arena; }

    bool initialize_storage() noexcept
    {
#if defined(CORE_CM7)
        // The aligned reservation is probed with actual volatile 32-bit bus accesses.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        auto* words{ reinterpret_cast<volatile std::uint32_t*>(arena.data()) };
        constexpr auto count{ ARENA_BYTES / sizeof(std::uint32_t) };
        constexpr std::uint32_t pattern{ 0xA55A37C9U };
        for (std::size_t i{}; i < count; ++i) {
            words[i] = pattern ^ static_cast<std::uint32_t>(i);
        }
        SCB_CleanInvalidateDCache_by_Addr(arena.data(), static_cast<std::int32_t>(ARENA_BYTES));
        for (std::size_t i{}; i < count; ++i) {
            if (words[i] != (pattern ^ static_cast<std::uint32_t>(i))) {
                return false;
            }
        }

        for (unsigned source{}; source < CACHE_LINE_BYTES; ++source) {
            for (unsigned destination{}; destination < CACHE_LINE_BYTES; ++destination) {
                if (!verify_copy({ .source = source, .destination = destination })) {
                    return false;
                }
            }
        }
        constexpr auto test_string{ std::to_array("ProtoMate SDRAM access check") };
        for (unsigned offset{}; offset < CACHE_LINE_BYTES; ++offset) {
            // The byte-oriented C routine writes a C string at each alignment.
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            auto* text{ reinterpret_cast<char*>(arena.data() + offset) };
            network_strcpy(text, test_string.data());
            SCB_CleanInvalidateDCache_by_Addr(arena.data(), 2 * CACHE_LINE_BYTES);
            if (network_strlen(text) != test_string.size() - 1 || network_strcmp(text, test_string.data())) {
                return false;
            }
        }
#endif
        return true;
    }
}
