#include "Text.hpp"
#include "View.hpp"
#include "common/diagnostics/Memory.hpp"
#include "common/reports/Event.hpp"
#include "ui/gui/frontend/Theme.hpp"
#include <algorithm>
#include <array>
#include <utility>
namespace ui::gui::hmi
{
    namespace
    {
        constexpr unsigned CONDITION_SUMMARY_BYTES{ 52 }, MESSAGE_SUMMARY_BYTES{ 68 };
        constexpr unsigned INPUT_LABEL_BYTES{ 80 }, DRIVER_BUTTON_BYTES{ 12 };
        constexpr unsigned AXIS_COUNT{ 3 }, NOTE_CAPACITY{ 96 };
        constexpr unsigned DRIVER_COLUMNS{ 4 };
        constexpr unsigned STACK_COLUMNS{ 6 };
        constexpr unsigned PERCENT{ 100 };
        constexpr double MILLIS_PER_SECOND{ 1000. };
        constexpr std::uint32_t INACTIVE_LAMP{ 0x405565 };
        constexpr unsigned HEAP_USED_ROW{ 2 };
        constexpr unsigned HEAP_USAGE_ROW{ 8 };
        constexpr unsigned STACK_SIZE_COLUMN{ 1 };
        constexpr unsigned STACK_PEAK_COLUMN{ 3 };
        constexpr unsigned STACK_PERCENT_COLUMN{ 4 };
        const char* reported(bool available, const char* known, const char* unknown = "Unknown")
        {
            return available ? known : unknown;
        }
        std::uint32_t lamp_color(bool available, bool active)
        {
            if (!available) {
                return theme::MUTED;
            }
            return active ? theme::GREEN : INACTIVE_LAMP;
        }
        Severity system_severity(const Snapshot& state)
        {
            if (state.failed || (state.connected && state.fresh &&
                                 std::ranges::any_of(state.axes, [](const Axis& a) { return a.fault; }))) {
                return Severity::Error;
            }
            if (!state.connected || !state.fresh || !state.configured || !state.initialized ||
                !state.enabled ||
                std::ranges::any_of(state.axes, [](const Axis& a) { return a.warning || !a.referenced; })) {
                return Severity::Warning;
            }
            return Severity::Info;
        }
        const char* severity_name(Severity value)
        {
            switch (value) {
                case Severity::Error:
                    return "ERROR";
                case Severity::Warning:
                    return "WARN";
                default:
                    return "INFO";
            }
        }
        const char* allocator_name(unsigned allocator)
        {
            switch (allocator) {
                case std::to_underlying(diagnostics::Allocator::Newlib):
                    return "newlib";
                case std::to_underlying(diagnostics::Allocator::Glibc):
                    return "glibc";
                case std::to_underlying(diagnostics::Allocator::Sanitizer):
                    return "Sanitizer";
                default:
                    return "Unknown allocator";
            }
        }
        template<std::size_t N>
        void text(std::array<char, N>& dst, const char* src)
        {
            format(dst, "{}", src);
        }
        void number(std::array<char, text_capacity::NUMBER>& dst, std::uint64_t value)
        {
            format(dst, "{}", value);
        }
        void populate_memory_rows(Table::Data& d, const DiagnosticPage& page, unsigned offset)
        {
            for (unsigned i{ 0 }; i < d.count; ++i) {
                auto& row{ d.rows[i] };
                const auto& in{ page.rows[i] };
                text(row.name, in.name.data());
                for (unsigned j{ 0 }; j < (page.stacks ? STACK_PERCENT_COLUMN : 1U); ++j) {
                    number(row.values[j], in.values[j]);
                }
                if (page.stacks) {
                    if (in.values[STACK_SIZE_COLUMN]) {
                        row.percent = int(std::min<std::uint64_t>(
                          PERCENT, in.values[STACK_PEAK_COLUMN] * PERCENT / in.values[STACK_SIZE_COLUMN]));
                        format(row.values[STACK_PERCENT_COLUMN], "{} %", row.percent);
                    }
                    else {
                        text(row.values[STACK_PERCENT_COLUMN], "--");
                    }
                }
                else if ((offset + i == HEAP_USED_ROW || offset + i == HEAP_USAGE_ROW) && page.capacity) {
                    row.percent = int(std::min<std::uint64_t>(PERCENT, page.used * PERCENT / page.capacity));
                }
                else if (offset + i == 0 && page.shared) {
                    text(row.values[0], "Dynamic");
                }
            }
        }
    }
    void View::maintenancePage()
    {
        if (m_model.page == Page::MotionConfiguration) {
            motionConfigurationPage();
            return;
        }
        if (m_model.page == Page::Settings) {
            settingsPage();
            return;
        }
        if (m_model.page == Page::IO) {
            ioPage();
            return;
        }
        card(0, layout::maintenance::DETAILS_CARD);
        if (m_model.page == Page::Jobs) {
            jobsPage();
            return;
        }
        if (m_model.page == Page::Alarms) {
            alarmsPage();
            return;
        }
        label(m_model.page == Page::Programs ? "No programs available" : "No position presets available",
              layout::maintenance::EMPTY_PAGE_TITLE,
              true,
              touchgfx::CENTER);
        label(m_model.page == Page::Programs ? "Program execution is unavailable in this firmware."
                                             : "Preset storage is unavailable in this firmware.",
              layout::maintenance::EMPTY_PAGE_HELP,
              false,
              touchgfx::CENTER,
              Typography::Caption,
              theme::MUTED);
    }
    void View::settingsPage()
    {
        control(SettingsGeneral, "General", layout::settings::TABS[0], true, m_model.settings_tab == 0);
        control(SettingsRobot, "Robot", layout::settings::TABS[1], true, m_model.settings_tab == 1);
        control(
          SettingsDiagnostics, "Diagnostics", layout::settings::TABS[2], true, m_model.settings_tab == 2);
        control(SettingsNetwork, "Network", layout::settings::TABS[3], true, m_model.settings_tab == 3);
        if (m_model.settings_tab == 3) {
            networkPage();
            return;
        }
        card(0, layout::settings::CONTENTS_CARD);
        if (m_model.settings_tab == 0) {
            generalSettingsPage();
            return;
        }
        if (m_model.settings_tab == 1) {
            robotSettingsPage();
            return;
        }
        diagnosticsPage();
    }

    void View::ioPage()
    {
        control(IODigital, "Digital I/O", layout::maintenance::CONTROL_IODIGITAL, true, m_model.io_tab == 0);
        control(
          IODrivers, "Drivers & feedback", layout::maintenance::CONTROL_IODRIVERS, true, m_model.io_tab == 1);
        if (m_model.io_tab == 0) {
            ioDigitalPage();
        }
        else if (m_model.io_tab == 1) {
            ioDriversPage();
        }
    }

    void View::jobsPage()
    {
        label(m_model.previews ? "Planning previews" : "Execution history",
              layout::maintenance::HISTORY_TITLE,
              true);
        if (m_model.job_count) {
            Text<text_capacity::LABEL> range{};
            format(range,
                   "Entries {} to {}{}",
                   m_model.job_offset + 1,
                   m_model.job_offset + m_model.job_count,
                   m_model.liveTelemetry() ? "" : " · Telemetry unavailable");
            label(range.data(),
                  layout::maintenance::HISTORY_RANGE,
                  false,
                  touchgfx::LEFT,
                  Typography::Small,
                  theme::MUTED);
        }
        control(TogglePreviews,
                m_model.previews ? "Show executions" : "Show previews",
                layout::maintenance::CONTROL_TOGGLE_PREVIEWS);
        control(PrevJobs, "Previous", layout::maintenance::CONTROL_PREV_JOBS, m_model.job_offset > 0);
        control(NextJobs, "Next", layout::maintenance::CONTROL_NEXT_JOBS, m_model.job_has_next);
        for (unsigned i{ 0 }; i < m_model.job_count; ++i) {
            card(1 + i, layout::maintenance::JOB_CARDS[i]);
            const auto& j{ m_model.jobs[i] };
            std::array<char, text_capacity::LABEL> t{};
            format(t, "#{}  {}  ·  {:.2f} s planned", j.id, j.status.data(), j.seconds);
            label(t.data(),
                  layout::maintenance::JOB_HEADINGS[i],
                  false,
                  touchgfx::LEFT,
                  Typography::Caption,
                  j.severity == Severity::Info ? theme::TEXT : severity_color(j.severity));
            format(t,
                   "{:.0f} / {:.0f} / {:.0f} pulses · {:.48}",
                   j.endpoint[0],
                   j.endpoint[1],
                   j.endpoint[2],
                   j.detail.data());
            centeredLabel(t.data(), layout::maintenance::JOB_DETAILS[i]);
            if (!j.terminal) {
                control(Cancel0 + i, "Cancel", layout::maintenance::JOB_CANCELS[i], m_model.liveTelemetry());
            }
        }
        if (!m_model.job_count) {
            centeredLabel(m_model.previews ? "No previews recorded" : "No jobs recorded",
                          layout::maintenance::LABEL_NO_JOBS_YET,
                          true,
                          touchgfx::CENTER);
        }
    }

    void View::alarmDetails(Severity severity)
    {
        const auto& s{ m_model.state };
        const bool condition{ m_model.message_detail == CURRENT_CONDITION };
        const auto* message{ condition ? nullptr : &m_model.messages[m_model.message_detail] };
        const auto level{ condition ? severity : message->severity };
        label(condition ? "Current condition" : "Unacknowledged message",
              layout::maintenance::HISTORY_TITLE,
              true);
        label(severity_name(level),
              layout::maintenance::HISTORY_RANGE,
              false,
              touchgfx::LEFT,
              Typography::Small,
              severity_color(level));
        std::string_view remaining{ condition ? s.condition.data() : message->text.data() };
        if (remaining.empty()) {
            remaining = "Awaiting controller status";
        }
        // The service retains 159 UTF-8 bytes. Reuse pooled labels and place each
        // piece directly beneath the previous measured lines; preserve the full text.
        auto bounds{ layout::maintenance::MESSAGE_DETAIL_TEXT };
        while (!remaining.empty()) {
            constexpr unsigned segment_bytes{ 72 };
            auto length{ std::min<std::size_t>(segment_bytes, remaining.size()) };
            if (length < remaining.size()) {
                if (const auto space{ remaining.substr(0, length).rfind(' ') };
                    space != std::string_view::npos && space > length / 2) {
                    length = space + 1;
                }
                // Malformed input can begin with a run of continuation bytes. Always consume a byte.
                length = std::max<std::size_t>(1, utf8_boundary(remaining, length));
            }
            Text<segment_bytes + 1> segment{};
            remaining.copy(segment.data(), length);
            label(segment.data(), bounds, true);
            bounds.y += m_labels[m_labelCount - 1].getTextHeight();
            remaining.remove_prefix(length);
        }
        control(CloseMessage, "Back to alarms", layout::maintenance::MESSAGE_BACK);
    }

    void View::alarmsPage()
    {
        const auto& s{ m_model.state };
        const auto severity{ system_severity(s) };
        if (m_model.message_detail != NO_MESSAGE) {
            alarmDetails(severity);
            return;
        }
        label("Current condition",
              layout::maintenance::CONDITION_CAPTION,
              false,
              touchgfx::LEFT,
              Typography::Small,
              theme::MUTED);
        Text<text_capacity::LABEL> summary{};
        message_summary(summary,
                        s.condition[0] ? s.condition.data() : "Awaiting controller status",
                        CONDITION_SUMMARY_BYTES);
        label(summary.data(),
              layout::maintenance::LABEL_S_CONDITION_DATA,
              true,
              touchgfx::LEFT,
              Typography::Body,
              severity == Severity::Info ? theme::TEXT : severity_color(severity));
        control(ConditionDetail, "Details", layout::maintenance::CONDITION_OPEN);
        unsigned total{};
        while (m_model.visibleMessage(total)) {
            ++total;
        }
        Text<text_capacity::LABEL> heading{};
        if (total) {
            format(heading,
                   "Unacknowledged messages  ·  {} to {} of {}",
                   m_model.message_offset + 1,
                   std::min(total, m_model.message_offset + MESSAGES_PER_PAGE),
                   total);
        }
        else {
            format(heading, "Unacknowledged messages");
        }
        label(heading.data(),
              layout::maintenance::LABEL_RECENT_MESSAGES,
              false,
              touchgfx::LEFT,
              Typography::Caption,
              theme::MUTED);
        for (unsigned i{ 0 }; i < MESSAGES_PER_PAGE; ++i) {
            const auto* message{ m_model.visibleMessage(m_model.message_offset + i) };
            if (!message) {
                break;
            }
            card(1 + i, layout::maintenance::MESSAGE_CARDS[i]);
            const auto color{ severity_color(message->severity) };
            const auto* name{ severity_name(message->severity) };
            centeredLabel(
              name, layout::maintenance::MESSAGE_LEVELS[i], false, touchgfx::LEFT, Typography::Small, color);
            message_summary(summary, message->text.data(), MESSAGE_SUMMARY_BYTES);
            centeredLabel(summary.data(), layout::maintenance::MESSAGE_TEXTS[i]);
            control(Message0 + i, "Read", layout::maintenance::MESSAGE_OPEN[i]);
        }
        if (!m_model.visibleMessage(0)) {
            centeredLabel(m_model.show_info ? "No messages" : "No warnings or errors",
                          layout::maintenance::EMPTY_MESSAGES,
                          false,
                          touchgfx::CENTER);
        }
        control(Acknowledge,
                "Acknowledge all",
                layout::maintenance::CONTROL_ACKNOWLEDGE,
                m_model.message_count != 0);
        control(ToggleInfo,
                m_model.show_info ? "Hide info" : "Show info",
                layout::maintenance::CONTROL_TOGGLE_INFO,
                true,
                m_model.show_info);
        control(
          MessagesPrevious, "Previous", layout::maintenance::MESSAGES_PREVIOUS, m_model.message_offset > 0);
        control(MessagesNext,
                "Next",
                layout::maintenance::MESSAGES_NEXT,
                m_model.message_offset + MESSAGES_PER_PAGE < total);
    }

    void View::ioDigitalPage()
    {
        const auto& s{ m_model.state };
        const bool usable{ m_model.liveTelemetry() };
        card(0, layout::maintenance::INPUTS_CARD);
        card(1, layout::maintenance::OUTPUTS_CARD);
        label("Inputs", layout::maintenance::LABEL_INPUTS, true);
        label("Outputs", layout::maintenance::LABEL_OUTPUTS, true);
        for (unsigned i{ 0 }; i < AXIS_COUNT; ++i) {
            std::array<char, INPUT_LABEL_BYTES> t{};
            const auto& a{ s.motor(i) };
            format(t, "M{} reference", i + 1);
            lamp(layout::maintenance::REFERENCE_LAMPS[i], lamp_color(usable, a.reference));
            label(t.data(), layout::maintenance::REFERENCE_LABELS[i]);
            value(reported(usable, a.reference ? "Active" : "Released"),
                  layout::maintenance::REFERENCE_VALUES[i]);
            format(t, "Driver alarm: {}", reported(usable, a.fault ? "ACTIVE" : "clear", "unknown"));
            label(t.data(),
                  layout::maintenance::ALARM_LABELS[i],
                  false,
                  touchgfx::LEFT,
                  Typography::Small,
                  usable && a.fault ? theme::RED : theme::MUTED);
        }
        lamp(layout::maintenance::ENABLE_LAMP, lamp_color(usable, s.enabled));
        label("Enable command", layout::maintenance::LABEL_ENABLE_COMMAND);
        value(reported(usable, s.enabled ? "ON" : "OFF"),
              layout::maintenance::VALUE_USABLE_UNKNOWN_S_ENABLED_ON_OFF);
    }

    void View::ioDriversPage()
    {
        const auto& s{ m_model.state };
        const bool usable{ m_model.liveTelemetry() };
        card(0, layout::shell::TABBED_BODY);
        Table::Data d{};
        d.columns = DRIVER_COLUMNS;
        d.count = AXIS_COUNT;
        text(d.heading.name, "Motor / driver");
        text(d.heading.values[0], "Ready");
        text(d.heading.values[1], "Fault");
        text(d.heading.values[2], "Feedback");
        for (unsigned i{ 0 }; i < AXIS_COUNT; ++i) {
            auto& r{ d.rows[i] };
            const auto& a{ s.motor(i) };
            format(r.name, "M{} {}", i + 1, a.driver.data());
            text(r.values[0], reported(usable, a.ready ? "Yes" : "No"));
            text(r.values[1], reported(usable, a.fault ? "ACTIVE" : "Clear"));
            const auto* feedback{ a.encoder ? "Encoder" : "INDEX" };
            text(r.values[2], reported(usable, a.valid ? feedback : "Invalid"));
            r.color = usable ? theme::TEXT : theme::MUTED;
            if (usable && a.fault) {
                r.color = theme::RED;
            }
        }
        layout::position(m_table, layout::maintenance::DRIVER_TABLE);
        m_table.data(d);
        m_table.setVisible(true);
        for (unsigned i{ 0 }; i < AXIS_COUNT; ++i) {
            std::array<char, DRIVER_BUTTON_BYTES> t{};
            format(t, "M{} details", i + 1);
            control(Driver0 + i,
                    t.data(),
                    layout::maintenance::DRIVER_BUTTONS[i],
                    true,
                    m_model.driver_detail == i);
        }
        const auto& a{ s.motor(m_model.driver_detail) };
        std::array<char, text_capacity::LABEL> t{};
        if (usable) {
            const auto* feedback{ a.encoder ? "Encoder feedback" : "Driver-phase estimate" };
            format(t,
                   "M{}  ·  Fault code {}  ·  Warning {}  ·  {}",
                   m_model.driver_detail + 1,
                   a.fault_code,
                   a.warning ? "active" : "clear",
                   a.valid ? feedback : "Feedback invalid");
        }
        else {
            format(t, "M{}  ·  Awaiting live driver telemetry", m_model.driver_detail + 1);
        }
        label(t.data(), layout::maintenance::DRIVER_DETAIL);
    }

    void View::generalSettingsPage()
    {
        label("Screen brightness", layout::settings::LABEL_SCREEN_BRIGHTNESS, true);
        std::array<char, text_capacity::SHORT> t{};
        format(t, "{:.0f} %", m_model.values[fields::BRIGHTNESS]);
        value(t.data(), layout::settings::BRIGHTNESS_VALUE, true);
        layout::position(m_brightness, layout::settings::BRIGHTNESS_TRACK);
        m_brightness.value(unsigned(m_model.values[fields::BRIGHTNESS]));
        m_brightness.setVisible(true);
        control(Presets, "Position presets", layout::settings::CONTROL_PRESETS);
    }

    void View::robotSettingsPage()
    {
        const bool live{ m_model.liveTelemetry() };
        const bool configured{ live && m_model.state.configured };
        const auto& settings{ m_model.motion->active };
        label(settings.profile[0] ? settings.profile.data() : "Robot profile unavailable",
              layout::settings::CONFIGURATION_STATE,
              true);
        Text<text_capacity::LABEL> identity{};
        if (settings.hardware) {
            format(identity, "Motion hardware   {:016x}", settings.hardware);
        }
        else {
            format(identity, "Waiting for motion hardware identification");
        }
        label(identity.data(),
              layout::settings::CONFIGURATION_ID,
              false,
              touchgfx::LEFT,
              Typography::Caption,
              theme::MUTED);
        Table::Data d{};
        d.count = AXIS_COUNT;
        d.columns = DRIVER_COLUMNS;
        text(d.heading.name, "Axis / units");
        text(d.heading.values[0], "Minimum");
        text(d.heading.values[1], "Maximum");
        text(d.heading.values[2], "Speed /s");
        for (unsigned i{ 0 }; i < AXIS_COUNT; ++i) {
            auto& r{ d.rows[i] };
            const auto& a{ m_model.state.axes[i] };
            format(r.name, "Axis {} [{}]", i + 1, i == 2 ? "mm" : "°");
            const std::array values{ a.minimum, a.maximum, a.max_speed };
            for (unsigned j{ 0 }; j < values.size(); ++j) {
                if (configured) {
                    format(r.values[j], "{:.2f}", values[j]);
                }
                else {
                    text(r.values[j], "--");
                }
            }
        }
        layout::position(m_table, layout::settings::CONFIGURATION_TABLE);
        m_table.data(d);
        m_table.setVisible(true);
        control(OpenMotorDefaults, "Motor defaults", layout::settings::CONTROL_MOTORS);
        control(OpenMotionConfiguration, "Motion configuration", layout::settings::OPEN_MOTION_SETTINGS);
        label(settings.status.data(),
              layout::settings::PROFILE_STATUS,
              false,
              touchgfx::LEFT,
              Typography::Small,
              settings.available ? theme::MUTED : theme::AMBER);
    }

    void View::diagnosticsPage()
    {
        control(DiagnosticUI,
                "UI",
                layout::settings::CONTROL_DIAGNOSTIC_UI,
                m_model.diagnostic_tab < 2,
                m_model.diagnostic_tab < 2 && !m_model.diagnostic_io);
        control(DiagnosticIO,
                "IO",
                layout::settings::CONTROL_DIAGNOSTIC_IO,
                m_model.diagnostic_tab < 2,
                m_model.diagnostic_io);
        control(DiagnosticHeap,
                "Heap",
                layout::settings::CONTROL_DIAGNOSTIC_HEAP,
                true,
                m_model.diagnostic_tab == 0);
        control(DiagnosticStacks,
                "Stacks",
                layout::settings::CONTROL_DIAGNOSTIC_STACKS,
                true,
                m_model.diagnostic_tab == 1);
        control(DiagnosticGraphics,
                "Graphics",
                layout::settings::CONTROL_DIAGNOSTIC_GRAPHICS,
                true,
                m_model.diagnostic_tab == 2);
        control(DiagnosticReports,
                "Reports",
                layout::settings::CONTROL_DIAGNOSTIC_REPORTS,
                true,
                m_model.diagnostic_tab == 3);
        if (m_model.diagnostic_tab == 3) {
            if (!m_model.reports) {
                label("Report archive unavailable", layout::settings::SNAPSHOT_ERROR);
                return;
            }
            const auto& status{ *m_model.reports };
            label("Minimum severity to save", 136, 226, 816, 44, true);
            constexpr std::array names{ "Off", "Trace", "Debug", "Info", "Warn", "Error", "Critical" };
            static_assert(names.size() == ::reports::LEVEL_NAMES.size());
            const auto selected{ m_model.report_level_draft.value_or(status.level) };
            for (unsigned i{}; i < names.size(); ++i) {
                control(ReportLevelOff + i,
                        names[i],
                        120 + static_cast<int>(i) * 126,
                        276,
                        118,
                        !status.saving,
                        static_cast<unsigned>(selected) == i);
            }
            std::array<char, 128> line{};
            format(line,
                   "Clock: {}    Pending: {}    Dropped: {}",
                   status.utc_valid ? "UTC" : "uptime only",
                   status.pending,
                   status.dropped);
            label(line.data(), 136, 343, 840, 44);
            if (status.error) {
                format(line,
                       "Storage error {}: {}",
                       status.error,
                       std::error_code{ status.error, std::generic_category() }.message());
            }
            else if (status.last_id) {
                format(line, "Last saved report: #{}", status.last_id);
            }
            else {
                text(line, "No saved report");
            }
            label(line.data(),
                  136,
                  390,
                  840,
                  44,
                  false,
                  touchgfx::LEFT,
                  Typography::Caption,
                  status.error ? theme::AMBER : theme::TEXT);
            if (status.crash_io_unavailable || status.crash_ui_unavailable) {
                const auto* cores{ status.crash_io_unavailable && status.crash_ui_unavailable ? "M4 and M7"
                                   : status.crash_io_unavailable                              ? "M4"
                                                                                              : "M7" };
                format(line, "{} crash journal unavailable", cores);
                label(
                  line.data(), 136, 452, 695, 56, false, touchgfx::LEFT, Typography::Caption, theme::AMBER);
            }
            control(ReportLevelSave,
                    status.saving ? "Saving…" : "Save",
                    layout::settings::CONTROL_DIAGNOSTIC_NEXT,
                    !status.saving && selected != status.level);
            return;
        }
        if (m_model.diagnostic_tab == 2) {
            graphicsDiagnosticsPage();
            return;
        }
        DiagnosticPage page{};
        if (m_model.backend) {
            m_model.backend->diagnostics(m_model.diagnostic_offset, page);
        }
        const bool matching{ page.io == m_model.diagnostic_io &&
                             page.stacks == (m_model.diagnostic_tab == 1) };
        control(DiagnosticRefresh, "Refresh", layout::settings::CONTROL_DIAGNOSTIC_REFRESH, !page.busy);
        if (page.busy) {
            label("Retrieving diagnostic snapshot…",
                  layout::settings::LABEL_RETRIEVING_DIAGNOSTIC_SNAPSHOT,
                  true);
            return;
        }
        if (!page.available || !matching || page.error[0]) {
            label(page.error[0] ? page.error.data() : "Snapshot unavailable. Tap Refresh.",
                  layout::settings::SNAPSHOT_ERROR);
            return;
        }
        if (!page.total) {
            label("No diagnostic rows in this snapshot.", layout::settings::SNAPSHOT_ERROR);
            return;
        }
        if (m_model.diagnostic_offset >= page.total && m_model.backend) {
            m_model.diagnostic_offset = 0;
            m_model.backend->diagnostics(0, page);
            if (!page.available || page.busy || page.error[0] || page.io != m_model.diagnostic_io ||
                page.stacks != (m_model.diagnostic_tab == 1)) {
                return;
            }
        }
        memoryDiagnosticTable(page);
    }

    void View::graphicsDiagnosticsPage()
    {
        Table::Data d{};
        d.columns = 2;
        text(d.heading.name, "Graphics");
        text(d.heading.values[0], "Value");
        constexpr std::array names{ "Presented frames", "LTDC underruns",     "DMA errors",
                                    "3D images",        "Render [us]",        "Replaced requests",
                                    "Frame age [us]",   "Maximum render [us]" };
        for (unsigned i{ m_model.diagnostic_offset }; i < names.size() && d.count < d.rows.size(); ++i) {
            auto& row{ d.rows[d.count++] };
            text(row.name, names[i]);
            number(row.values[0], m_model.graphics[i]);
        }
        layout::position(m_table, layout::settings::DIAGNOSTIC_TABLE);
        m_table.data(d);
        m_table.setVisible(true);
        Text<text_capacity::LABEL> note{};
        format(note,
               "Live UI counters  ·  {} to {} of {}",
               m_model.diagnostic_offset + 1,
               m_model.diagnostic_offset + d.count,
               names.size());
        label(note.data(),
              layout::settings::LABEL_UI_GRAPHICS_LIVE_COUNTERS,
              false,
              touchgfx::LEFT,
              Typography::Small,
              theme::MUTED);
        control(DiagnosticPrevious,
                "Previous",
                layout::settings::CONTROL_DIAGNOSTIC_PREVIOUS,
                m_model.diagnostic_offset > 0);
        control(DiagnosticNext,
                "Next",
                layout::settings::CONTROL_DIAGNOSTIC_NEXT,
                m_model.diagnostic_offset + d.count < names.size());
    }

    void View::memoryDiagnosticTable(const DiagnosticPage& page)
    {
        Table::Data d{};
        d.columns = 2;
        std::array<char, NOTE_CAPACITY> note{};
        const auto* snapshot_name{ m_model.diagnostic_io ? "IO snapshot" : "UI snapshot" };
        d.count = std::min<unsigned>(page.count, d.rows.size());
        if (page.stacks) {
            d.columns = m_model.thread_names ? 1 : STACK_COLUMNS;
            text(d.heading.name, m_model.thread_names ? "Thread name" : "Thread");
            constexpr std::array heads{ "Prio", "Size [B]", "Now [B]", "Peak [B]", "Peak %" };
            for (unsigned i{ 0 }; i < heads.size(); ++i) {
                text(d.heading.values[i], heads[i]);
            }
        }
        else {
            text(d.heading.name, "Metric");
            text(d.heading.values[0], "Value");
        }
        populate_memory_rows(d, page, m_model.diagnostic_offset);
        layout::position(m_table, layout::settings::DIAGNOSTIC_TABLE);
        m_table.data(d);
        m_table.setVisible(true);
        const auto* source{ page.shared ? "Shared Linux runtime" : snapshot_name };
        const auto age{ static_cast<double>(page.age_ms) / MILLIS_PER_SECOND };
        const auto first{ m_model.diagnostic_offset + 1 };
        const auto last{ m_model.diagnostic_offset + d.count };
        if (page.stacks) {
            if (page.omitted) {
                format(note,
                       "{} · {:.1f} s old\n{} to {} of {} · {} omitted",
                       source,
                       age,
                       first,
                       last,
                       page.total,
                       page.omitted);
            }
            else {
                format(note, "{} · {:.1f} s old\n{} to {} of {}", source, age, first, last, page.total);
            }
            label(note.data(),
                  layout::settings::STACK_NOTE,
                  false,
                  touchgfx::LEFT,
                  Typography::Small,
                  theme::MUTED);
            control(ThreadNames,
                    m_model.thread_names ? "Stack metrics" : "Full names",
                    layout::settings::THREAD_NAMES);
        }
        else {
            format(note,
                   "{} · {} · {:.1f} s old\n{} to {} of {}",
                   source,
                   allocator_name(page.allocator),
                   age,
                   first,
                   last,
                   page.total);
            label(note.data(),
                  layout::settings::LABEL_NOTE,
                  false,
                  touchgfx::LEFT,
                  Typography::Small,
                  theme::MUTED);
        }
        control(DiagnosticPrevious,
                "Previous",
                layout::settings::CONTROL_DIAGNOSTIC_PREVIOUS,
                m_model.diagnostic_offset > 0);
        control(DiagnosticNext,
                "Next",
                layout::settings::CONTROL_DIAGNOSTIC_NEXT,
                m_model.diagnostic_offset + page.count < page.total);
    }
}
