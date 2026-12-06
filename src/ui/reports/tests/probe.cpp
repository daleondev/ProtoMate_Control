#include "runtime/libc/storage_media.hpp"
#include "runtime/thread.hpp"
#include "ui/reports/Archive.hpp"
#include "ui/reports/storage.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <thread>

namespace
{
    using pnm::log::Level;
    using ui::reports::Admission;
    using ui::reports::Archive;
    namespace store = ui::reports::storage;

    bool check(bool result, const char* reason)
    {
        if (!result) {
            std::fprintf(stderr, "Report probe: %s\n", reason);
        }
        return result;
    }

    auto event(std::uint64_t id) -> reports::Event
    {
        return { .core = reports::Core::IO,
                 .level = Level::Error,
                 .boot_id = 0xade,
                 .event_id = id,
                 .uptime_ms = 1200,
                 .utc_ms = 1735689600123LL,
                 .build_id = "build-probe",
                 .message = "quoted: \"failure\"\nsecond",
                 .file = "src/test.cpp",
                 .function = "test(int)",
                 .context = "test-thread",
                 .line = 75,
                 .column = 7 };
    }

    auto fault(std::uint64_t id) -> reports::Event
    {
        auto record{ event(id) };
        record.kind = reports::Kind::Crash;
        record.level = Level::Critical;
        record.utc_ms.reset();
        record.fault = reports::Fault{ .pc = 0x1234, .flags = 1 };
        return record;
    }

    bool write_reports(Archive& archive)
    {
        if (!check(archive.level() == Level::Error, "default level")) {
            return false;
        }
        constexpr const char* directory{ "/flash/reports/operator-dir" };
        if (!check(std::filesystem::create_directory(directory) && store::remove(directory) == EISDIR &&
                     std::filesystem::remove(directory),
                   "report cleanup preserves directories")) {
            return false;
        }
        auto warn{ event(1) };
        warn.level = Level::Warn;
        warn.message.push_back('\0');
        warn.context = std::string(1, static_cast<char>(0xff));
        if (!check(archive.submit(warn) == Admission::Filtered, "warning excluded by error cutoff")) {
            return false;
        }
        if (!check(archive.setLevel(Level::Warn).has_value(), "persist warning cutoff")) {
            return false;
        }
        if (!check(archive.submit(warn) == Admission::Accepted &&
                     archive.submit(warn) == Admission::Duplicate,
                   "deduplicate pending")) {
            return false;
        }
        for (std::uint64_t i{ 2 }; i <= 16; ++i) {
            auto record{ event(i) };
            if (i == 3) {
                record.boot_id = 0;
            }
            if (i == 2) {
                record.utc_ms.reset();
                record.message.assign(2048, 'x');
                record.function.assign(384, '\x01');
                record.file.assign(256, 'f');
                record.context.assign(96, '"');
                record.line = std::numeric_limits<std::uint32_t>::max();
                record.column = record.line;
            }
            if (!check(archive.submit(std::move(record)) == Admission::Accepted, "enqueue burst")) {
                return false;
            }
        }
        if (!check(archive.submit(event(17)) == Admission::Full && archive.status().dropped == 1 &&
                     archive.status().truncated == 1,
                   "bounded queue and truncation")) {
            return false;
        }
        std::atomic_int denied{};
        auto worker{ runtime::thread::create_jthread(
          { .name = "reportProbe", .priority = 20, .stack_size = 65536 },
          [&archive](std::stop_token stop) { archive.run(stop); }) };
        using namespace std::chrono_literals;
        const auto deadline{ std::chrono::steady_clock::now() + 20s };
        while (archive.status().written < 4 && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(10ms);
        }
        auto stats{ archive.status() };
        if (!check(stats.written == 4 && stats.pending == 12 && stats.last_error == 0,
                   "four immediate burst slots")) {
            std::fprintf(stderr,
                         "written=%lu pending=%lu error=%d\n",
                         static_cast<unsigned long>(stats.written),
                         static_cast<unsigned long>(stats.pending),
                         stats.last_error);
            return false;
        }
        if (!check(archive.requestLevel(
                     Level::Off, [&denied](int error) { denied.store(error); }, [] { return false; }),
                   "queue cutoff with expired authorization")) {
            return false;
        }
        while (!denied.load() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(10ms);
        }
        if (!check(denied.load() == EACCES && archive.level() == Level::Warn, "revoked cutoff left intact")) {
            return false;
        }
        if (!check(archive.requestLevel(Level::Critical), "queue GUI level save")) {
            return false;
        }
        while (archive.status().saving_level && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(10ms);
        }
        return check(archive.level() == Level::Critical, "GUI level saved by worker");
    }

    bool stage_reports(Archive& archive)
    {
        const auto list{ archive.list() };
        if (!check(archive.level() == Level::Critical && list && list->size() == 4, "archive restart")) {
            return false;
        }
        const auto doc{ archive.show(list->front().id) };
        if (!check(doc && doc->contains("src/test.cpp") && doc->contains("test(int)") &&
                     doc->contains("\\nsecond") && doc->contains("\"line\":75") && doc->contains("\\u0000") &&
                     doc->contains("[bytes hex] ff") && list->front().name.contains("20250101T000000123Z"),
                   "original metadata and UTC")) {
            return false;
        }
        const auto trunc{ archive.show((*list)[1].id) };
        if (!check(trunc && trunc->contains("\"truncated\":true") && trunc->contains("\\u0001") &&
                     trunc->contains("4294967295") && (*list)[1].name.contains("-up1200"),
                   "uptime and truncation provenance")) {
            return false;
        }
        auto crash{ fault(100) };
        crash.boot_id = 0;
        auto id{ archive.importCrash(crash) };
        if (!check(id && archive.importCrash(crash) == id, "idempotent crash import")) {
            return false;
        }
        auto with_crash{ archive.list() };
        const auto final{ std::string{ store::DIRECTORY } + "/" + with_crash->back().name };
        const auto temp{ final.substr(0, final.size() - 5) + ".tmp" };
        if (!check(store::publish(final.c_str(), temp.c_str(), false) == 0,
                   "simulate interrupted publication")) {
            return false;
        }
        const auto bad{ std::string{ store::DIRECTORY } +
                        "/r-0000000000000006-c4-0000000000000ade-0000000000000065-up1200.tmp" };
        return check(store::write(bad.c_str(), "{", true) == 0 &&
                       store::write("/flash/reports/operator.txt", "keep", true) == 0,
                     "seed torn stage and unrelated file");
    }

    bool volume_full(Archive& archive)
    {
        auto* media{ runtime::storage::media(runtime::storage::Volume::Flash) };
        if (!media) {
            return false;
        }
        auto filler{ std::to_array("operator.bin") };
        FX_FILE file{};
        std::uint64_t unit{};
        const auto free{ store::free_space(unit) };
        constexpr std::uint64_t keep{ 16UZ * 1024 };
        if (!free || *free <= keep || fx_file_create(media, filler.data()) != FX_SUCCESS ||
            fx_file_open(media, &file, filler.data(), FX_OPEN_FOR_WRITE) != FX_SUCCESS) {
            return false;
        }
        // Reserve FileX clusters directly so the test fills the actual FAT without programming
        // thousands of pages of irrelevant payload on the simulated NOR device.
        bool valid{ fx_file_extended_allocate(&file, *free - keep) == FX_SUCCESS };
        if (valid) {
            const auto prior{ archive.list() };
            const auto failed{ archive.importCrash(fault(601)) };
            valid = check(!failed && failed.error() == ENOSPC && archive.status().last_error == ENOSPC &&
                            prior && prior->empty(),
                          "free-space reserve");
        }
        if (fx_file_close(&file) != FX_SUCCESS || fx_file_delete(media, filler.data()) != FX_SUCCESS) {
            return false;
        }
        return valid &&
               check(archive.importCrash(fault(601)).has_value(), "recover after restoring free space");
    }

    bool restarted_logs(Archive& archive, const char* message)
    {
        auto unidentified{ event(3) };
        unidentified.level = Level::Critical;
        unidentified.boot_id = 0;
        unidentified.message = message;
        auto known{ event(4) };
        known.level = Level::Critical;
        const auto before{ archive.list() };
        if (!check(before && archive.submit(unidentified) == Admission::Accepted &&
                     archive.submit(unidentified) == Admission::Duplicate &&
                     archive.submit(known) == Admission::Accepted,
                   "accept a repeated counter after restart, suppress current-session retry")) {
            return false;
        }
        // Drain the two eligible events synchronously and skip the idle worker wait.
        std::stop_source stop{};
        stop.request_stop();
        archive.run(stop.get_token());
        const auto after{ archive.list() };
        if (!check(after && after->size() == before->size() + 1U,
                   "only a known boot identity deduplicates a log across restarts")) {
            return false;
        }
        const auto newest{ archive.show(after->back().id) };
        return check(newest && newest->contains(message) && archive.status().last_id == after->back().id,
                     "replaying an old report preserves the latest saved report and ID");
    }

    bool recover_and_rotate(Archive& archive)
    {
        const auto list{ archive.list() };
        auto previous_crash{ fault(100) };
        previous_crash.boot_id = 0;
        if (!check(list && list->size() == 5 && archive.importCrash(previous_crash) == list->back().id,
                   "recover complete staged file and deduplicate crash with unknown boot")) {
            return false;
        }
        const auto crash{ archive.show(list->back().id) };
        if (!check(crash && crash->contains("\"pc\":4660"), "retain exception registers")) {
            return false;
        }
        if (!check(
              !store::read(
                "/flash/reports/r-0000000000000006-c4-0000000000000ade-0000000000000065-up1200.tmp", 512),
              "discard torn file")) {
            return false;
        }
        // The second instance exercises first use after storage was unavailable at startup.
        Archive first_use{};
        if (!restarted_logs(archive, "second boot") || !restarted_logs(first_use, "delayed storage")) {
            return false;
        }
        if (!check(archive.setLevel(Level::Off).has_value() &&
                     archive.submit(event(30)) == Admission::Filtered,
                   "disable regular logging")) {
            return false;
        }
        for (std::uint64_t i{ 101 }; i < 134; ++i) {
            if (!check(archive.importCrash(fault(i)).has_value(), "rotate stored crash")) {
                return false;
            }
        }
        const auto rotated{ archive.list() };
        return check(rotated && rotated->size() == 32 && !archive.show(list->front().id) &&
                       store::read("/flash/reports/operator.txt", 8) == "keep",
                     "oldest-owned rotation only");
    }
}

bool report_archive_probe(std::string_view action)
{
    Archive archive{};
    archive.initialize();
    if (action == "reports-full") {
        return volume_full(archive);
    }
    if (action == "reports-write") {
        return write_reports(archive);
    }
    if (action == "reports-stage") {
        return stage_reports(archive);
    }
    return action == "reports-recover" && recover_and_rotate(archive);
}
