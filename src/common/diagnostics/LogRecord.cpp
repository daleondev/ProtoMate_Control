#include "LogRecord.hpp"

#include "hal/drivers/factory/rtc.hpp"
#include "runtime/diagnostics.hpp"
#include <memory>
#include <random>

#if defined(GIGA_APPLICATION)
#include "hal/crash/Journal.hpp"
#endif

namespace reports
{
    namespace
    {
        constexpr std::size_t CONTEXT_BYTES{ 64 };
        std::uint64_t boot_id()
        {
#if defined(GIGA_APPLICATION)
            return hal::crash::boot_id();
#else
            try {
                // libstdc++ reserves its fallback PRNG inside random_device. Keep those
                // kilobytes off the boot thread's stack and release them after the two draws.
                const auto rng{ std::make_unique<std::random_device>() };
                return std::uniform_int_distribution<std::uint64_t>{}(*rng);
            } catch (const std::exception&) {
                // Reports still need a boot identifier when entropy is unavailable.
                return static_cast<std::uint64_t>(
                  std::chrono::system_clock::now().time_since_epoch().count());
            }
#endif
        }

        std::string build_id()
        {
#if defined(GIGA_APPLICATION)
            return format_build_id(std::as_bytes(hal::crash::firmware_pair_id()));
#else
            return PROTOMATE_LOG_BUILD_ID;
#endif
        }

    }

    std::string format_build_id(std::span<const std::byte> bytes)
    {
        constexpr std::string_view hex{ "0123456789abcdef" };
        std::string id{};
        id.reserve(2 * bytes.size());
        for (const auto part : bytes) {
            const auto byte{ std::to_integer<unsigned>(part) };
            id.push_back(hex[byte / hex.size()]);
            id.push_back(hex[byte % hex.size()]);
        }
        return id;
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

    Event Producer::capture(const pnm::log::LogRecord& record)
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
        event.message = bounded_text(record.message, MESSAGE_BYTES, event.truncated);
        event.file = bounded_text(record.source.file_name(), SOURCE_FILE_BYTES, event.truncated);
        event.function = bounded_text(record.source.function_name(), FUNCTION_BYTES, event.truncated);
        event.line = record.source.line();
        event.column = record.source.column();
        event.context =
          bounded_text(runtime::diagnostics::current_thread_name(), CONTEXT_BYTES, event.truncated);
        return event;
    }
}
