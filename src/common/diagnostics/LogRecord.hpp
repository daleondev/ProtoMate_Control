#pragma once

#include "common/reports/Event.hpp"
#include <span>

namespace reports
{
    [[nodiscard]] std::string format_build_id(std::span<const std::byte> bytes);

    // Healthy workers maintain the clock anchor used in fault context, even when logging is off.
    bool refresh_clock(std::chrono::steady_clock::time_point& deadline) noexcept;

    // One instance per logical core, including when both run in the hosted process.
    class Producer
    {
      public:
        explicit Producer(Core core);
        [[nodiscard]] Event capture(const pnm::log::LogRecord& record);
        [[nodiscard]] std::uint64_t boot() const noexcept { return m_boot; }

      private:
        Core m_core;
        std::uint64_t m_boot;
        std::uint64_t m_next{}; // protected by the owning sink
        std::string m_build;
    };
}
