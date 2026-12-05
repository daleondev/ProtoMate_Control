#include "reports.hpp"
#include "Parser.hpp"
#include "hal/drivers/factory/rtc.hpp"
#include "ui/reports/Archive.hpp"

#include <charconv>
#include <chrono>
#include <format>
#include <limits>
#include <ostream>

namespace ui::cli::reporting
{
    namespace
    {
        auto parse_utc(std::string_view input) -> std::optional<std::int64_t>
        {
            using namespace std::chrono;
            constexpr auto invalid{ std::numeric_limits<unsigned>::max() };
            const auto digits{ [&input](std::size_t length, char separator) -> unsigned {
                if (input.size() <= length || input[length] != separator) {
                    return invalid;
                }
                const auto token{ input.substr(0, length) };
                unsigned value{};
                const auto [end, error]{ std::from_chars(token.data(), token.data() + token.size(), value) };
                input.remove_prefix(length + 1);
                return error == std::errc{} && end == token.data() + token.size() ? value : invalid;
            } };
            const auto y{ digits(4, '-') };
            const auto m{ digits(2, '-') };
            const auto d{ digits(2, 'T') };
            const auto h{ digits(2, ':') };
            const auto min{ digits(2, ':') };
            const auto sec{ digits(2, 'Z') };
            // Check before constructing the narrow chrono calendar fields.
            if (!input.empty() || y == invalid || m == invalid || d == invalid ||
                h >= duration_cast<hours>(days{ 1 }).count() ||
                min >= duration_cast<minutes>(hours{ 1 }).count() ||
                sec >= duration_cast<seconds>(minutes{ 1 }).count()) {
                return {};
            }
            const year_month_day calendar{ year{ static_cast<int>(y) }, month{ m }, day{ d } };
            if (!calendar.ok()) {
                return {};
            }
            const auto when{ sys_days{ calendar } + hours{ h } + minutes{ min } + seconds{ sec } };
            if (!hal::IRtc::supportsTime(when)) {
                return {};
            }
            return when.time_since_epoch().count();
        }
        auto storage_error(int code) -> CallbackResult
        {
            return callback_failure(std::error_code{ code, std::generic_category() }.message());
        }
        auto write_result(std::ostream& out) -> CallbackResult
        {
            return out ? CallbackResult{ 0 } : callback_failure("cannot write command output");
        }

        auto report_level(ui::reports::Archive& archive, const Arguments& args, std::ostream& out)
          -> CallbackResult
        {
            if (args.size() == 2) {
                const auto level{ ::reports::parse_level(args.at(1)) };
                if (!level) {
                    return callback_failure("levels: off, trace, debug, info, warn, error, critical");
                }
                if (const auto result{ archive.setLevel(*level) }; !result) {
                    return storage_error(result.error());
                }
            }
            out << ::reports::level_name(archive.level()) << '\n';
            return write_result(out);
        }

        auto show_report(ui::reports::Archive& archive, std::string_view token, std::ostream& out)
          -> CallbackResult
        {
            std::uint64_t id{};
            const auto [end, err]{ std::from_chars(token.data(), token.data() + token.size(), id) };
            if (err != std::errc{} || end != token.data() + token.size() || !id) {
                return callback_failure("expected a positive numeric report ID");
            }
            const auto report{ archive.show(id) };
            if (!report) {
                return storage_error(report.error());
            }
            out << *report;
            if (!report->ends_with('\n')) {
                out << '\n';
            }
            return write_result(out);
        }
    }

    namespace commands
    {
        using namespace pnm::meta::string::literals;
        [[
            = "Show or set the controller RTC in UTC"_fs,
            = Arg{ .name = "operation"_fs, .description = "status or set"_fs },
            = Arg{ .name = "utc"_fs, .description = "YYYY-MM-DDTHH:MM:SSZ"_fs, .optional = true }
        ]] auto clock(ui::reports::Archive& /*archive*/, const Arguments& args, std::ostream& out)
          -> CallbackResult
        {
            if (args.at(0) == "set" && args.size() == 2) {
                const auto utc{ parse_utc(args.at(1)) };
                if (!utc) {
                    return callback_failure("expected a UTC date in 2000–2099, YYYY-MM-DDTHH:MM:SSZ");
                }
                const auto result{ hal::rtc::create()->setTime(*utc) };
                if (!result) {
                    return callback_failure(result.error().message());
                }
            }
            else if (args.at(0) != "status" || args.size() != 1) {
                return callback_failure("use clock status or clock set YYYY-MM-DDTHH:MM:SSZ");
            }
            const auto reading{ hal::rtc::snapshot() };
            if (reading.utc_ms) {
                using namespace std::chrono;
                const sys_time<milliseconds> utc{ milliseconds{ *reading.utc_ms } };
                const auto date_point{ floor<days>(utc) };
                const year_month_day date{ date_point };
                const hh_mm_ss time{ utc - date_point };
                out << std::format("UTC {:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}Z",
                                   static_cast<int>(date.year()),
                                   static_cast<unsigned>(date.month()),
                                   static_cast<unsigned>(date.day()),
                                   time.hours().count(),
                                   time.minutes().count(),
                                   time.seconds().count(),
                                   time.subseconds().count());
            }
            else {
                out << "UTC unsynchronized";
            }
            out << " | uptime " << reading.uptime_ms << " ms\n";
            return write_result(out);
        }

        [[
            = "Manage persistent diagnostic reports on controller flash"_fs,
            = Arg{ .name = "operation"_fs, .description = "status, list, show, or level"_fs },
            = Arg{ .name = "value"_fs, .description = "report ID or minimum severity"_fs, .optional = true }
        ]] auto reports(ui::reports::Archive& archive, const Arguments& args, std::ostream& out)
          -> CallbackResult
        {
            const auto op{ args.at(0) };
            if (op == "level") {
                return report_level(archive, args, out);
            }
            if (op == "status" && args.size() == 1) {
                const auto s{ archive.status() };
                out << "level=" << ::reports::level_name(s.level) << " pending=" << s.pending
                    << " dropped=" << s.dropped << " truncated=" << s.truncated << " written=" << s.written
                    << " failures=" << s.failures << " last_id=" << s.last_id
                    << " last_error=" << s.last_error;
                if (s.m4_crash_armed && s.m7_crash_armed) {
                    out << " crash_m4=" << (*s.m4_crash_armed ? "armed" : "unavailable")
                        << " crash_m7=" << (*s.m7_crash_armed ? "armed" : "unavailable");
                }
                out << '\n';
            }
            else if (op == "list" && args.size() == 1) {
                const auto entries{ archive.list() };
                if (!entries) {
                    return storage_error(entries.error());
                }
                for (const auto& entry : *entries) {
                    out << entry.id << ' ' << entry.name << ' ' << entry.bytes << " bytes\n";
                }
            }
            else if (op == "show" && args.size() == 2) {
                return show_report(archive, args.at(1), out);
            }
            else {
                return callback_failure("use reports status, list, show <id>, or level [severity]");
            }
            return write_result(out);
        }
    }
    void setup(Parser& parser, ui::reports::Archive& archive)
    {
        parser.registerModule(Parser::Module::Reporting, [&] {
            register_commands<^^commands>(parser, [&archive](auto command) {
                return [&archive, command](const Arguments& args, std::ostream& out) {
                    return command(archive, args, out);
                };
            });
        });
    }
}
