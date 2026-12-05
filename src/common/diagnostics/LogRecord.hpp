#pragma once

#include "common/reports/Event.hpp"

namespace reports
{
    // Healthy workers maintain the clock anchor used in fault context, even when logging is off.
    bool refresh_clock(std::chrono::steady_clock::time_point& deadline) noexcept;

    // One instance per logical core, including when both run in the hosted process.
    class Producer
    {
      public:
        explicit Producer(Core core);
        [[nodiscard]] Event capture(const pnm::log::RecordView& record);
        [[nodiscard]] std::uint64_t boot() const noexcept { return m_boot; }

      private:
        Core m_core;
        std::uint64_t m_boot;
        std::uint64_t m_next{}; // protected by the owning sink
        std::string m_build;
    };
}
