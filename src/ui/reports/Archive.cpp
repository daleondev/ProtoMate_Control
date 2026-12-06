#include "Archive.hpp"
#include "storage.hpp"

#if defined(GIGA_APPLICATION) && defined(CORE_CM7)
#include "common/diagnostics/LogRecord.hpp"
#include "hal/crash/Journal.hpp"
#endif
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <format>
#include <glaze/json.hpp>
#include <glaze/toml.hpp>
#include <limits>
#include <utility>

namespace ui::reports
{
    namespace archive_format
    {
        struct Settings
        {
            std::string level{};
        };

        struct Document
        {
            std::uint32_t schema{};
            std::uint64_t id{}, boot_id{}, event_id{}, uptime_ms{};
            std::optional<std::int64_t> utc_ms{};
            std::string_view kind{}, core{}, level{}, build_id{}, message{}, file{}, function{}, context{};
            std::uint32_t line{}, column{};
            bool truncated{};
            std::optional<::reports::Fault> fault{};
        };

    }

    namespace
    {
        using archive_format::Document;
        using archive_format::Settings;
        using pnm::log::Level;
        using ::reports::Core;
        using ::reports::Event;
        using ::reports::Kind;
        using namespace std::chrono_literals;
        constexpr std::size_t QUEUE_LIMIT{ 16 }, REPORT_LIMIT{ 32 }, BURST{ 4 };
        constexpr std::uint64_t ARCHIVE_BYTES{ 64ULL * 1024 }, FREE_RESERVE{ 32ULL * 1024 };
        constexpr auto SETTINGS{ "/flash/diagnostics.toml" }, SETTINGS_TMP{ "/flash/diagnostics.tmp" };
        constexpr auto REFILL{ 1min };
        constexpr auto RETRY{ 5s };

        struct JsonOptions : glz::opts
        {
            bool escape_control_characters{ true };
        };

        // Preserve arbitrary diagnostic bytes without producing a malformed UTF-8 JSON string.
        std::string_view json_text(const std::string& value, std::string& fallback)
        {
            if (glz::validate_utf8(value.data(), value.size())) {
                return value;
            }
            constexpr std::string_view hex{ "0123456789abcdef" };
            fallback = "[bytes hex] ";
            fallback.reserve(fallback.size() + (2U * value.size()));
            for (const unsigned char byte : value) {
                fallback += hex[byte / hex.size()];
                fallback += hex[byte % hex.size()];
            }
            return fallback;
        }

        std::string path(std::string_view name) { return std::format("{}/{}", storage::DIRECTORY, name); }

        auto event_key(Core core, Kind kind, std::uint64_t boot, std::uint64_t event) -> std::string
        {
            return std::format("{}{}-{:016x}-{:016x}",
                               kind == Kind::Crash ? 'c' : 'l',
                               core == Core::IO ? '4' : '7',
                               boot,
                               event);
        }

        auto stamp(std::optional<std::int64_t> utc, std::uint64_t uptime) -> std::string
        {
            if (!utc) {
                return std::format("up{}", uptime);
            }
            using namespace std::chrono;
            const sys_time<milliseconds> when{ milliseconds{ *utc } };
            const auto day{ floor<days>(when) };
            const year_month_day date{ day };
            const hh_mm_ss time{ when - day };
            return std::format("{:04}{:02}{:02}T{:02}{:02}{:02}{:03}Z",
                               int(date.year()),
                               unsigned(date.month()),
                               unsigned(date.day()),
                               time.hours().count(),
                               time.minutes().count(),
                               time.seconds().count(),
                               time.subseconds().count());
        }

        auto filename(std::uint64_t id, const Event& event) -> std::string
        {
            return std::format("r-{:016x}-{}-{}.json",
                               id,
                               event_key(event.core, event.kind, event.boot_id, event.event_id),
                               stamp(event.utc_ms, event.uptime_ms));
        }

        constexpr std::size_t HEX_DIGITS{ 16 }, KEY_START{ 19 }, KEY_LENGTH{ 36 };
        bool hex(std::string_view s)
        {
            return s.size() == HEX_DIGITS && std::ranges::all_of(s, [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            });
        }

        bool valid_stamp(std::string_view date)
        {
            constexpr std::size_t date_digits{ 8 };
            constexpr std::size_t time_digits{ 9 };
            const auto digits{ [](std::string_view s) {
                return !s.empty() && std::ranges::all_of(s, [](char c) { return c >= '0' && c <= '9'; });
            } };
            if (date.starts_with("up")) {
                date.remove_prefix(2);
                return date.size() <= std::numeric_limits<std::uint64_t>::digits10 + 1 && digits(date);
            }
            return date.size() == date_digits + time_digits + 2 && date[date_digits] == 'T' &&
                   date.ends_with('Z') && digits(date.substr(0, date_digits)) &&
                   digits(date.substr(date_digits + 1, time_digits));
        }

        auto parse_id(std::string_view name) -> std::optional<std::uint64_t>
        {
            if (!name.starts_with("r-") || !(name.ends_with(".json") || name.ends_with(".tmp"))) {
                return {};
            }
            name = name.substr(2, name.rfind('.') - 2);
            const auto take_field{ [&name] {
                const auto end{ name.find('-') };
                if (end == std::string_view::npos) {
                    return std::string_view{};
                }
                const auto field{ name.substr(0, end) };
                name.remove_prefix(end + 1);
                return field;
            } };
            const auto sequence{ take_field() };
            const auto source{ take_field() };
            if (!hex(sequence) || (source != "l4" && source != "l7" && source != "c4" && source != "c7") ||
                !hex(take_field()) || !hex(take_field()) || !valid_stamp(name)) {
                return {};
            }
            constexpr int hex_base{ 16 };
            std::uint64_t id{};
            const auto parsed{ std::from_chars(
              sequence.data(), sequence.data() + sequence.size(), id, hex_base) };
            if (parsed.ec != std::errc{} || id == 0) {
                return {};
            }
            return id;
        }

        template<class F>
        int visit_entries(bool staging, const F& visit)
        {
            return storage::visit([&](std::string_view name, std::uint64_t size, bool directory) noexcept {
                if (!directory && name.ends_with(".tmp") == staging) {
                    if (const auto id{ parse_id(name) }) {
                        try {
                            visit(*id, name, size);
                        } catch (const std::bad_alloc&) {
                            return ENOMEM;
                        }
                    }
                }
                return 0;
            });
        }

        auto entries(bool staging) -> std::expected<std::vector<Entry>, int>
        {
            std::vector<Entry> list{};
            if (const int err{ visit_entries(staging,
                                             [&](auto id, auto name, auto size) {
                list.push_back({ id, std::string{ name }, size });
            }) };
                err) {
                return std::unexpected{ err };
            }
            std::ranges::sort(list, {}, &Entry::id);
            return list;
        }

        auto serialize(std::uint64_t id, const Event& e) -> std::expected<std::string, int>
        {
            struct Fallback
            {
                std::string build{}, message{}, file{}, function{}, context{}, detail{};
            } fallback{};
            Document doc{ .schema = 1,
                          .id = id,
                          .boot_id = e.boot_id,
                          .event_id = e.event_id,
                          .uptime_ms = e.uptime_ms,
                          .utc_ms = e.utc_ms,
                          .kind = e.kind == Kind::Crash ? "crash" : "log",
                          .core = e.core == Core::IO ? "M4" : "M7",
                          .level = ::reports::level_name(e.level),
                          .build_id = json_text(e.build_id, fallback.build),
                          .message = json_text(e.message, fallback.message),
                          .file = json_text(e.file, fallback.file),
                          .function = json_text(e.function, fallback.function),
                          .context = json_text(e.context, fallback.context),
                          .line = e.line,
                          .column = e.column,
                          .truncated = e.truncated,
                          .fault = e.fault };
            if (e.fault) {
                doc.fault->detail = json_text(e.fault->detail, fallback.detail);
            }
            // A resizable Glaze buffer reserves six bytes for every input byte in a string.
            // A bounded span measures actual escaping. Allow room for keys and integer fields.
            constexpr std::size_t padding{ glz::write_padding_bytes + 32 };
            constexpr std::size_t fault_overhead{ 576 };
            constexpr std::size_t log_overhead{ 384 };
            std::size_t capacity{ padding + (doc.fault ? fault_overhead : log_overhead) };
            for (const auto field :
                 { doc.build_id,
                   doc.message,
                   doc.file,
                   doc.function,
                   doc.context,
                   doc.fault ? std::string_view{ doc.fault->detail } : std::string_view{} }) {
                capacity += field.size();
                for (const unsigned char c : field) {
                    if (c < ' ') {
                        capacity += std::string_view{ "\\u0000" }.size() - 1;
                    }
                    else if (c == '"' || c == '\\') {
                        ++capacity;
                    }
                }
            }
            // Keep the published limit exact even when the conservative sizing allowance exceeds it.
            capacity = std::min(capacity, storage::MAX_DOCUMENT + padding);
            std::string text{};
            text.resize(capacity);
            auto output{ std::span{ text } };
            const auto result{ glz::write<JsonOptions{}>(doc, output) };
            if (result || result.count >= storage::MAX_DOCUMENT) {
                return std::unexpected{ result.ec == glz::error_code::buffer_overflow ||
                                            result.count >= storage::MAX_DOCUMENT
                                          ? EFBIG
                                          : EINVAL };
            }
            text.resize(result.count);
            text.push_back('\n');
            return text;
        }

        enum class Publication : std::uint8_t
        {
            New,
            Staged
        };

        int make_room(std::uint64_t bytes, Publication publication)
        {
            std::uint64_t unit{};
            auto free{ storage::free_space(unit) };
            if (!free || !unit) {
                return free ? EIO : free.error();
            }
            const auto allocated{ [unit](std::uint64_t n) { return ((n + unit - 1) / unit) * unit; } };
            const auto need{ allocated(bytes) };
            if (need > ARCHIVE_BYTES) {
                return EFBIG;
            }
            // Staging and publication can extend the FAT directory by one cluster.
            const auto headroom{ FREE_RESERVE + (publication == Publication::Staged ? 0 : need + unit) };
            for (;;) {
                // Keep one name for rotation. Holding all 32 long FileX names while encoding a
                // report needlessly consumes several KiB of the M7 heap.
                Entry oldest{};
                std::size_t count{};
                std::uint64_t used{};
                const int error{ visit_entries(false, [&](auto id, auto name, auto size) {
                    ++count;
                    used += allocated(size);
                    if (!oldest.id || id < oldest.id) {
                        oldest.id = id;
                        oldest.name.assign(name);
                    }
                }) };
                if (error) {
                    return error;
                }
                if (*free + used < headroom) {
                    return ENOSPC;
                }
                if (used + need <= ARCHIVE_BYTES && count < REPORT_LIMIT && *free >= headroom) {
                    return 0;
                }
                if (const int err{ storage::remove(path(oldest.name).c_str()) }; err && err != ENOENT) {
                    return err;
                }
                free = storage::free_space(unit);
                if (!free) {
                    return free.error();
                }
            }
        }

        bool valid_staging(std::string& text, std::uint64_t id, const std::string& final)
        {
            Document doc{};
            if (glz::read_json(doc, text) || doc.schema != 1 || doc.id != id ||
                (doc.core != "M4" && doc.core != "M7") || (doc.kind != "log" && doc.kind != "crash")) {
                return false;
            }
            return final == filename(id,
                                     Event{ .kind = doc.kind == "crash" ? Kind::Crash : Kind::Log,
                                            .core = doc.core == "M4" ? Core::IO : Core::UI,
                                            .boot_id = doc.boot_id,
                                            .event_id = doc.event_id,
                                            .uptime_ms = doc.uptime_ms,
                                            .utc_ms = doc.utc_ms });
        }

        // A duplicate leaves its staging file for the caller to remove.
        auto publish_staged(const Entry& item, const std::string& tmp, const std::string& final)
          -> std::expected<bool, int>
        {
            bool present{};
            if (const int err{
                  visit_entries(false, [&](auto, auto name, auto) { present |= name == final; }) };
                err) {
                return std::unexpected{ err };
            }
            if (present) {
                return false;
            }
            if (const int err{ make_room(item.bytes, Publication::Staged) }; err) {
                return std::unexpected{ err };
            }
            const int error{ storage::publish(tmp.c_str(), path(final).c_str(), false) };
            if (error && error != EEXIST) {
                return std::unexpected{ error };
            }
            return error == 0;
        }

        // Every fully closed staging document can be recovered after power loss; short JSON is discarded.
        int recover(std::uint64_t& high)
        {
            for (;;) {
                Entry item{};
                if (const int err{ visit_entries(true,
                                                 [&](auto id, auto name, auto size) {
                    if (!item.id || id < item.id) {
                        item.id = id;
                        item.name.assign(name);
                        item.bytes = size;
                    }
                }) };
                    err) {
                    return err;
                }
                if (!item.id) {
                    return 0;
                }
                high = std::max(high, item.id);
                const auto tmp{ path(item.name) };
                auto text{ storage::read(tmp.c_str(), storage::MAX_DOCUMENT) };
                if (!text && text.error() != EFBIG) {
                    return text.error();
                }
                const auto final{ item.name.substr(0, item.name.size() - std::string_view{ ".tmp" }.size()) +
                                  ".json" };
                if (text && valid_staging(*text, item.id, final)) {
                    const auto published{ publish_staged(item, tmp, final) };
                    if (!published) {
                        return published.error();
                    }
                    if (*published) {
                        continue;
                    }
                }
                if (auto err{ storage::remove(tmp.c_str()) }; err && err != ENOENT) {
                    return err;
                }
            }
        }

        auto saved_level(const char* location) -> std::expected<Level, int>
        {
            constexpr std::size_t max_settings_bytes{ 512 };
            const auto text{ storage::read(location, max_settings_bytes) };
            if (!text) {
                return std::unexpected{ text.error() };
            }
            Settings settings{};
            if (glz::read_toml(settings, *text)) {
                return std::unexpected{ EINVAL };
            }
            const auto value{ ::reports::parse_level(settings.level) };
            if (!value) {
                return std::unexpected{ EINVAL };
            }
            return *value;
        }

        void bound(std::string& field, std::size_t limit, bool& truncated)
        {
            field.resize(::reports::bounded_text(field, limit, truncated).size());
        }
    }

    auto Archive::key(const Event& event) -> Key
    {
        return { .kind = event.kind, .core = event.core, .boot = event.boot_id, .id = event.event_id };
    }

    auto Archive::level() const noexcept -> Level { return m_level.load(std::memory_order_relaxed); }

    void Archive::recordError(int error)
    {
        std::scoped_lock lock{ m_mutex };
        ++m_status.failures;
        m_status.last_error = error;
    }

    void Archive::initialize()
    try {
        std::scoped_lock lock{ m_storage };
        const auto primary{ saved_level(SETTINGS) };
        if (primary) {
            m_level.store(*primary);
        }
        else {
            if (primary.error() != ENOENT) {
                recordError(primary.error());
            }
            // FileX replace moves the old entry aside before renaming the new one.
            // If that operation was interrupted, the synced stage still owns the requested setting.
            if (const auto stage{ saved_level(SETTINGS_TMP) }; stage) {
                m_level.store(*stage);
                if (const int error{ storage::publish(SETTINGS_TMP, SETTINGS, true) }; error) {
                    recordError(error);
                }
            }
            else if (stage.error() != ENOENT) {
                recordError(stage.error());
            }
        }
        if (const auto err{ storage::ensure_directory() }; err) {
            recordError(err);
            return;
        }
        if (const auto err{ recover(m_highestId) }; err) {
            recordError(err);
        }
        std::uint64_t latest{};
        if (const int err{
              visit_entries(false, [&](auto id, auto, auto) { latest = std::max(latest, id); }) };
            err) {
            recordError(err);
        }
        else {
            m_highestId = std::max(m_highestId, latest);
            std::scoped_lock state{ m_mutex };
            m_status.last_id = latest;
        }
    } catch (const std::bad_alloc&) {
        recordError(ENOMEM);
    }

    auto Archive::setLevel(Level value) -> std::expected<void, int>
    try {
        const auto name{ ::reports::level_name(value) };
        if (name.empty()) {
            return std::unexpected{ EINVAL };
        }
        std::scoped_lock lock{ m_storage };
        constexpr std::size_t settings_capacity{ 64 };
        std::array<char, glz::write_padding_bytes + settings_capacity> text{};
        const auto result{ glz::write_toml(Settings{ std::string{ name } }, text) };
        if (result) {
            return std::unexpected{ EINVAL };
        }
        int err{ storage::write(SETTINGS_TMP, std::string_view{ text.data(), result.count }, false) };
        if (!err) {
            err = storage::publish(SETTINGS_TMP, SETTINGS, true);
        }
        if (err) {
            recordError(err);
            return std::unexpected{ err };
        }
        m_level.store(value, std::memory_order_relaxed);
        return {};
    } catch (const std::bad_alloc&) {
        recordError(ENOMEM);
        return std::unexpected{ ENOMEM };
    }

    bool Archive::requestLevel(Level value,
                               std::function<void(int)> completed,
                               std::function<bool()> authorized)
    {
        std::scoped_lock lock{ m_mutex };
        if (m_status.saving_level || ::reports::level_name(value).empty()) {
            return false;
        }
        m_requestedLevel.emplace(value, std::move(completed), std::move(authorized));
        m_status.saving_level = true;
        m_wake.signal();
        return true;
    }

    auto Archive::submit(Event event) -> Admission
    try {
        const auto cutoff{ level() };
        if (event.kind != Kind::Log || cutoff == Level::Off || event.level < cutoff ||
            ::reports::level_name(event.level).empty()) {
            return Admission::Filtered;
        }
        constexpr std::size_t max_build_bytes{ 96 };
        constexpr std::size_t max_context_bytes{ 96 };
        bound(event.build_id, max_build_bytes, event.truncated);
        bound(event.message, ::reports::MESSAGE_BYTES, event.truncated);
        bound(event.file, ::reports::SOURCE_FILE_BYTES, event.truncated);
        bound(event.function, ::reports::FUNCTION_BYTES, event.truncated);
        bound(event.context, max_context_bytes, event.truncated);
        const auto identity{ key(event) };
        std::scoped_lock lock{ m_mutex };
        if (std::ranges::contains(std::span{ m_recent }.first(m_recentCount), identity)) {
            return Admission::Duplicate;
        }
        if (m_queue.size() == QUEUE_LIMIT) {
            ++m_status.dropped;
            return Admission::Full;
        }
        if (event.truncated) {
            ++m_status.truncated;
        }
        m_queue.emplace_back(std::move(event));
        m_recent[m_nextRecent] = identity;
        m_nextRecent = (m_nextRecent + 1U) % m_recent.size();
        m_recentCount = std::min(m_recentCount + 1U, m_recent.size());
        m_wake.signal();
        return Admission::Accepted;
    } catch (const std::bad_alloc&) {
        transportLoss(1);
        return Admission::Full;
    }

    void Archive::transportLoss(std::uint64_t delta)
    {
        std::scoped_lock lock{ m_mutex };
        m_status.dropped += delta;
    }

    auto Archive::status() const -> Status
    {
        std::scoped_lock lock{ m_mutex };
        auto copy{ m_status };
        copy.level = level();
        copy.pending = m_queue.size();
#if defined(GIGA_APPLICATION) && defined(CORE_CM7)
        const auto armed{ hal::crash::arming() };
        copy.m4_crash_armed = armed.m4;
        copy.m7_crash_armed = armed.m7;
#endif
        return copy;
    }

    auto Archive::list() -> std::expected<std::vector<Entry>, int>
    try {
        std::scoped_lock lock{ m_storage };
        return entries(false);
    } catch (const std::bad_alloc&) {
        return std::unexpected{ ENOMEM };
    }

    auto Archive::show(std::uint64_t id) -> std::expected<std::string, int>
    try {
        std::scoped_lock lock{ m_storage };
        std::string found{};
        if (const int err{ visit_entries(false,
                                         [&](auto item, auto name, auto) {
            if (item == id) {
                found.assign(name);
            }
        }) };
            err) {
            return std::unexpected{ err };
        }
        if (found.empty()) {
            return std::unexpected{ ENOENT };
        }
        return storage::read(path(found).c_str(), storage::MAX_DOCUMENT);
    } catch (const std::bad_alloc&) {
        return std::unexpected{ ENOMEM };
    }

    auto Archive::store(const Event& event) -> std::expected<std::uint64_t, int>
    {
        std::scoped_lock lock{ m_storage };
        if (const auto err{ storage::ensure_directory() }; err) {
            return std::unexpected{ err };
        }
        if (const auto err{ recover(m_highestId) }; err) {
            return std::unexpected{ err };
        }
        const auto identity{ event_key(event.core, event.kind, event.boot_id, event.event_id) };
        // A log counter can repeat after restart if the boot nonce was unavailable.
        // Crash slots keep their identity across restarts even with an unknown boot.
        const bool durable_identity{ event.kind == Kind::Crash || event.boot_id != 0 };
        std::uint64_t duplicate{};
        const int scan_error{ visit_entries(false, [&](auto id, auto name, auto) {
            m_highestId = std::max(m_highestId, id);
            if ((durable_identity || (m_firstAllocatedId && id >= *m_firstAllocatedId)) &&
                name.substr(KEY_START, KEY_LENGTH) == identity) {
                duplicate = id;
            }
        }) };
        if (scan_error) {
            return std::unexpected{ scan_error };
        }
        if (duplicate) {
            return duplicate;
        }
        if (m_highestId == std::numeric_limits<std::uint64_t>::max()) {
            return std::unexpected{ EOVERFLOW };
        }
        const auto id{ ++m_highestId };
        if (!m_firstAllocatedId) {
            m_firstAllocatedId = id;
        }
        const auto final{ filename(id, event) };
        const auto temporary{ path(final.substr(0, final.size() - 5) + ".tmp") };
        auto text{ serialize(id, event) };
        if (!text) {
            return std::unexpected{ text.error() };
        }
        if (const auto err{ make_room(text->size(), Publication::New) }; err) {
            return std::unexpected{ err };
        }
        if (const auto err{ storage::write(temporary.c_str(), *text, true) }; err) {
            return std::unexpected{ err };
        }
        if (const auto err{ storage::publish(temporary.c_str(), path(final).c_str(), false) }; err) {
            return std::unexpected{ err };
        }
        {
            std::scoped_lock state{ m_mutex };
            ++m_status.written;
            m_status.last_id = id;
        }
        return id;
    }

    auto Archive::importCrash(const Event& event) -> std::expected<std::uint64_t, int>
    try {
        if (event.kind != Kind::Crash) {
            return std::unexpected{ EINVAL };
        }
        auto result{ store(event) };
        if (!result) {
            recordError(result.error());
        }
        else {
            std::scoped_lock lock{ m_mutex };
            m_status.last_id = std::max(m_status.last_id, *result);
        }
        return result;
    } catch (const std::bad_alloc&) {
        recordError(ENOMEM);
        return std::unexpected{ ENOMEM };
    }

    void Archive::saveRequestedLevel()
    {
        std::optional<LevelRequest> requested{};
        {
            std::scoped_lock lock{ m_mutex };
            requested = std::exchange(m_requestedLevel, {});
        }
        if (requested) {
            const auto saved{ requested->authorized && !requested->authorized()
                                ? std::unexpected{ EACCES }
                                : setLevel(requested->level) };
            const auto error{ saved ? 0 : saved.error() };
            {
                std::scoped_lock lock{ m_mutex };
                m_status.last_error = error;
                m_status.saving_level = false;
            }
            if (requested->completed) {
                requested->completed(error);
            }
        }
    }

#if defined(GIGA_APPLICATION) && defined(CORE_CM7)
    bool Archive::importPendingCrash(std::chrono::steady_clock::time_point now,
                                     std::chrono::steady_clock::time_point& next_try)
    {
        hal::crash::Pending pending{};
        if (!hal::crash::next(pending)) {
            return false;
        }
        const auto& record{ pending.record };
        const auto text{ [](const auto& field) {
            return std::string{ field.begin(), std::ranges::find(field, '\0') };
        } };
        Event event{ .kind = Kind::Crash,
                     .core = record.core == 4 ? Core::IO : Core::UI,
                     .level = Level::Critical,
                     .boot_id = record.boot,
                     .event_id = pending.slot,
                     .uptime_ms = record.uptime_ms,
                     .build_id = ::reports::format_build_id(std::as_bytes(std::span{ record.pair_id })),
                     .message = text(record.message),
                     .file = text(record.file),
                     .function = text(record.function),
                     .line = record.line,
                     .column = record.column,
                     .truncated = (record.flags & hal::crash::TRUNCATED) != 0,
                     .fault = ::reports::Fault{ .pc = record.pc,
                                                .lr = record.lr,
                                                .sp = record.sp,
                                                .cfsr = record.cfsr,
                                                .hfsr = record.hfsr,
                                                .bfar = record.bfar,
                                                .mmfar = record.mmfar,
                                                .ipsr = record.ipsr,
                                                .flags = record.flags,
                                                .detail = text(record.detail) } };
        if ((record.flags & hal::crash::VALID_UTC) != 0) {
            event.utc_ms = record.utc_ms;
        }
        const auto committed{ importCrash(event) };
        if (committed && hal::crash::acknowledge(pending)) {
            return true;
        }
        if (committed) {
            recordError(EIO);
        }
        next_try = now + RETRY;
        return false;
    }
#endif

    void Archive::run(const std::stop_token& stop)
    {
        using Clock = std::chrono::steady_clock;
        std::stop_callback notify{ stop, [this] { m_wake.signal(); } };
        unsigned tokens{ BURST };
        auto next_refill{ Clock::now() + REFILL };
        auto next_try{ Clock::time_point::min() };
        // On orderly shutdown finish eligible queued writes without waiting for
        // a future rate-limit token or an unavailable volume.
        for (;;) {
            const auto now{ Clock::now() };
            if (now >= next_refill) {
                auto minutes{ 1 + (now - next_refill) / REFILL };
                tokens = static_cast<unsigned>(std::min<std::int64_t>(BURST, tokens + minutes));
                next_refill += minutes * REFILL;
            }
            auto deadline{ Clock::time_point::max() };
            saveRequestedLevel();
            try {
#if defined(GIGA_APPLICATION) && defined(CORE_CM7)
                if (now >= next_try && importPendingCrash(now, next_try)) {
                    continue;
                }
                deadline = now + RETRY;
#endif
                const Event* next{};
                {
                    std::scoped_lock lock{ m_mutex };
                    if (!m_queue.empty()) {
                        if (now < next_try) {
                            deadline = std::min(deadline, next_try);
                        }
                        else if (tokens == 0) {
                            deadline = std::min(deadline, next_refill);
                        }
                        else {
                            next = &m_queue.front();
                        }
                    }
                }
                if (next) {
                    auto written{ store(*next) };
                    if (written) {
                        std::scoped_lock lock{ m_mutex };
                        m_queue.pop_front();
                        m_status.last_id = std::max(m_status.last_id, *written);
                        --tokens;
                        continue;
                    }
                    recordError(written.error());
                    next_try = Clock::now() + RETRY;
                    deadline = next_try;
                }
            } catch (const std::bad_alloc&) {
                recordError(ENOMEM);
                next_try = Clock::now() + RETRY;
                deadline = next_try;
            }
            if (stop.stop_requested()) {
                std::scoped_lock lock{ m_mutex };
                m_status.dropped += m_queue.size();
                m_queue.clear();
                return;
            }
            m_wake.waitUntil(deadline);
        }
    }
}
