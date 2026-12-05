#include "LogRecord.hpp"

#include "hal/drivers/factory/rng.hpp"
#include "hal/drivers/factory/rtc.hpp"
#include <tx_api.h>

#if defined(GIGA_APPLICATION)
#include "boot/giga/format.h"
#include "hal/crash/Journal.hpp"
#endif

namespace reports
{
    namespace
    {
        std::uint64_t boot_id()
        {
#if defined(GIGA_APPLICATION)
            return hal::crash::boot_id();
#else
            const auto rng{ hal::rng::create() };
            if (rng) {
                const auto high{ rng->generate() }, low{ rng->generate() };
                if (high && low) {
                    return (static_cast<std::uint64_t>(*high) << 32U) | *low;
                }
            }
            return static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch().count());
#endif
        }

        std::string build_id()
        {
#if defined(GIGA_APPLICATION)
            const auto* manifest{ reinterpret_cast<const GigaManifest*>(GIGA_MANIFEST_ADDRESS) };
            std::string id{};
            constexpr std::string_view hex{ "0123456789abcdef" };
            for (const auto part : std::as_bytes(std::span{ manifest->pair_id })) {
                const auto byte{ std::to_integer<unsigned>(part) };
                id += hex[byte >> 4U];
                id += hex[byte & 15U];
            }
            return id;
#else
            return PROTOMATE_LOG_BUILD_ID;
#endif
        }

        std::string bounded(std::string_view text, std::size_t limit, bool& truncated)
        {
            if (text.size() > limit) {
                truncated = true;
                // Keep UTF-8 code points intact when the budget cuts a field.
                while (limit && (static_cast<unsigned char>(text[limit]) & 0xC0U) == 0x80U) {
                    --limit;
                }
            }
            return std::string{ text.substr(0, limit) };
        }
    }

    Producer::Producer(Core core)
      : m_core{ core }
      , m_boot{ boot_id() }
      , m_build{ build_id() }
    {
        static_cast<void>(hal::rtc::snapshot());
    }

    bool refresh_clock(std::chrono::steady_clock::time_point& deadline) noexcept
    {
        const auto now{ std::chrono::steady_clock::now() };
        if (now < deadline) {
            return false;
        }
        static_cast<void>(hal::rtc::snapshot());
        deadline = now + std::chrono::seconds{ 1 };
        return true;
    }

    Event Producer::capture(const pnm::log::RecordView& record)
    {
        const auto when{ hal::rtc::snapshot() };
        Event event{};
        event.core = m_core;
        event.level = record.level;
        event.boot_id = m_boot;
        event.event_id = ++m_next;
        event.uptime_ms = static_cast<std::uint64_t>(std::max<std::int64_t>(when.uptime_ms, 0));
        event.utc_ms = when.utc_ms;
        event.build_id = m_build;
        event.message = bounded(record.message, 768U, event.truncated);
        event.file = bounded(record.source.file_name(), 256U, event.truncated);
        event.function = bounded(record.source.function_name(), 384U, event.truncated);
        event.line = record.source.line();
        event.column = record.source.column();
        if (const auto* thread{ tx_thread_identify() }; thread && thread->tx_thread_name) {
            event.context = bounded(thread->tx_thread_name, 64U, event.truncated);
        }
        return event;
    }
}
