#pragma once
#include "Layout.hpp"
#include "MotionForm.hpp"
#include "Network.hpp"
#include "Text.hpp"
#include "ui/app/services/Types.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>

namespace pnm::log
{
    enum class Level : std::uint8_t;
}

namespace ui::gui::hmi
{
    using services::Axis;
    using services::Command;
    using services::DEFAULT_LATCH_SPEED;
    using services::DIAGNOSTIC_ROWS;
    using services::DiagnosticPage;
    using services::DiagnosticRow;
    using services::GRAPHICS_METRICS;
    using services::INITIAL_GRAPHICS_VALUE;
    using services::Job;
    using services::Kind;
    using services::Outcome;
    using services::Severity;
    using services::Snapshot;
    struct Input
    {
        bool down{}, valid{};
        int x{}, y{};
        std::chrono::steady_clock::time_point sampled{};
    };
    struct ReportStatus
    {
        pnm::log::Level level{};
        bool utc_valid{}, saving{};
        std::size_t pending{};
        std::uint64_t dropped{}, last_id{};
        int error{};
        bool crash_io_unavailable{}, crash_ui_unavailable{};
        bool operator==(const ReportStatus&) const = default;
    };
    class Backend
    {
      public:
        Backend() = default;
        Backend(const Backend&) = delete;
        auto operator=(const Backend&) -> Backend& = delete;
        Backend(Backend&&) = delete;
        auto operator=(Backend&&) -> Backend& = delete;

        virtual ~Backend() = default;
        virtual void read(Snapshot& result) = 0;
        virtual Outcome submit(const Command& command) = 0;
        virtual unsigned jobs(unsigned offset,
                              std::span<Job> output,
                              bool previews,
                              unsigned* total = nullptr) = 0;
        // Begin from the GUI, supervise from the acquisition/client workers.
        virtual Outcome hold(const Command& command, layout::Bounds bounds) = 0;
        virtual void input(const Input& input) = 0;
        virtual void release() = 0;
        virtual void diagnostics(unsigned /*unused*/, DiagnosticPage& result) { result = {}; }
        virtual std::optional<ReportStatus> reportStatus() const { return {}; }
        virtual bool saveReportLevel(pnm::log::Level /*level*/) { return false; }
        virtual void recordMessage(const char* /*text*/, Severity /*severity*/) {}
        virtual std::uint64_t messageRevision() const { return 0; }
        virtual bool message(unsigned /*offset*/, services::Message& /*result*/) { return false; }
        virtual void acknowledgeMessages() {}
        virtual void readMotionSettings(MotionSettings& /*settings*/) const {}
        virtual Outcome saveMotionSettings(std::uint64_t /*revision*/, const MotionValues& /*values*/)
        {
            return {};
        }
        virtual std::optional<Outcome> motionSaveOutcome(std::uint64_t /*operation*/) const { return {}; }
        virtual NetworkStatus networkStatus() const { return {}; }
        virtual bool networkEntry(unsigned /*offset*/, NetworkEntry& /*entry*/) const { return false; }
        virtual bool networkAction(NetworkAction /*action*/) { return false; }
        virtual bool configureNetwork(std::string_view /*ssid*/, std::string_view /*password*/)
        {
            return false;
        }
    };
}
