#pragma once
#include "Backend.hpp"
#include "Text.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
namespace ui::gui::hmi
{
    enum class Page : std::uint8_t
    {
        Home,
        Axes,
        Robot,
        Cartesian,
        Preview,
        Motors,
        Programs,
        Presets,
        IO,
        Settings,
        Jobs,
        Alarms,
        MotionConfiguration
    };
    namespace fields
    {
        inline constexpr unsigned POSITION_1{ 0 };
        inline constexpr unsigned POSITION_2{ 1 };
        inline constexpr unsigned POSITION_3{ 2 };
        inline constexpr unsigned SPEED{ 3 };
        inline constexpr unsigned ACCELERATION{ 4 };
        inline constexpr unsigned DECELERATION{ 5 };
        inline constexpr unsigned JERK{ 6 };
        inline constexpr unsigned TIMEOUT{ 7 };
        inline constexpr unsigned DURATION{ 8 };
        inline constexpr unsigned LATCH_SPEED{ 9 };
        inline constexpr unsigned SPEED_FACTOR{ 10 };
        inline constexpr unsigned BRIGHTNESS{ 11 };
        inline constexpr std::array<double, 12> DEFAULTS{ 0, 0, 0, 0, 0, 0, 0, 0, 1, .5, .25, 10 };
    }
    inline constexpr unsigned MESSAGE_HISTORY_CAPACITY{ 8 };
    inline constexpr unsigned MESSAGES_PER_PAGE{ 4 }, JOBS_PER_PAGE{ 4 };
    inline constexpr std::uint8_t NO_MESSAGE{ MESSAGE_HISTORY_CAPACITY }, CURRENT_CONDITION{ NO_MESSAGE + 1 };
    struct Model
    {
        struct Message
        {
            Text<text_capacity::MESSAGE> text{};
            Severity severity{ Severity::Info };
        };

        Snapshot state{};
        std::array<Job, JOBS_PER_PAGE> jobs{};
        std::optional<ReportStatus> reports{};
        std::uint64_t watched_job{}, last_operation{}, message_revision{};
        // Position x/y/z, speed, acceleration, deceleration, jerk, timeout, duration, latch, factor,
        // brightness.
        std::array<double, fields::DEFAULTS.size()> values{ fields::DEFAULTS };
        double raw_move_speed{}, raw_move_timeout{};
        std::array<double, 3> raw_defaults_seen{};
        Backend* backend{};
        // The large, infrequently edited form lives outside the fixed DTCM display arena.
        std::unique_ptr<MotionForm> motion{ std::make_unique<MotionForm>() };

        NetworkForm network;
        std::array<std::uint32_t, GRAPHICS_METRICS> graphics{};
        unsigned axis{}, coordinates{}, job_offset{}, buffer{};
        unsigned axis_tab{}, motor_tab{}, settings_tab{}, io_tab{}, diagnostic_tab{}, diagnostic_offset{},
          driver_detail{};
        unsigned jog_mode{ 2 }, cartesian_jog_mode{ 2 }, cartesian_tab{};
        unsigned axis_step_index{ 1 }, cartesian_step_index{ 1 };
        unsigned watched_state{ ~0U }, job_count{}, message_count{}, field{};
        std::uint32_t editor_revision{}, ticks{}, interactions{};
        // Kept for CLI graphics diagnostic compatibility.
        unsigned value{ INITIAL_GRAPHICS_VALUE };

        Page page{ Page::Home };
        Severity notice_severity{ Severity::Info };
        std::optional<pnm::log::Level> report_level_draft{};
        std::optional<Page> discard_destination;
        bool more{}, advanced{}, diagnostic_io{}, thread_names{}, job_has_next{};
        bool absolute{}, previews{}, keypad{}, confirmation{}, show_info{ true };
        bool raw_home_edited{}, raw_defaults_synced{}, raw_defaults_edited{}, animating{};
        std::uint8_t message_offset{}, message_detail{ NO_MESSAGE };
        Text<text_capacity::SHORT> number{};
        Text<text_capacity::DETAIL> notice{};
        std::array<Message, MESSAGE_HISTORY_CAPACITY> messages{};

        const std::array<double, 3>& jogSteps(bool linear) const
        {
            return linear ? motion->active.values.linear_steps_mm : motion->active.values.rotary_steps_deg;
        }
        double axisStep() const { return jogSteps(axis == 2).at(axis_step_index); }
        double cartesianStep() const { return jogSteps(true).at(cartesian_step_index); }
        bool liveTelemetry() const { return state.connected && state.fresh && !state.failed; }
        void report(const char* text, Severity severity = Severity::Info)
        {
            if (!*text ||
                (notice_severity == severity && std::strncmp(notice.data(), text, notice.size()) == 0)) {
                return;
            }
            format(notice, "{}", text);
            notice_severity = severity;
            if (backend) {
                backend->recordMessage(text, severity);
            }
            const auto index{ message_count++ % messages.size() };
            if (message_detail == index) {
                message_detail = NO_MESSAGE;
            }
            auto& slot{ messages[index] };
            format(slot.text, "{}", text);
            slot.severity = severity;
        }
        const Message* visibleMessage(unsigned index) const
        {
            for (unsigned i{ 0 }; i < std::min(message_count, unsigned(messages.size())); ++i) {
                const auto& message{ messages[(message_count - 1 - i) % messages.size()] };
                if (!show_info && message.severity == Severity::Info) {
                    continue;
                }
                if (index-- == 0) {
                    return &message;
                }
            }
            return nullptr;
        }
    };
}
