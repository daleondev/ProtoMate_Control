#include "Archive.hpp"
#include "Storage.hpp"

#if defined(GIGA_APPLICATION) && defined(CORE_CM7)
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
    namespace
    {
        using pnm::log::Level;
        using ::reports::Core;
        using ::reports::Event;
        using ::reports::Kind;
        using namespace std::chrono_literals;
        constexpr std::size_t QUEUE_LIMIT{ 16 }, REPORT_LIMIT{ 32 }, BURST{ 4 };
        constexpr std::uint64_t ARCHIVE_BYTES{ 64UZ * 1024 }, FREE_RESERVE{ 32UZ * 1024 };
        constexpr char SETTINGS[]{ "/flash/diagnostics.toml" }, SETTINGS_TMP[]{ "/flash/diagnostics.tmp" };
        constexpr auto REFILL{ 1min };
        constexpr auto RETRY{ 5s };

        struct Settings
        {
            std::string level{};
        };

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
            fallback.reserve(fallback.size() + 2U * value.size());
            for (const unsigned char byte : value) {
                fallback += hex[byte >> 4U];
                fallback += hex[byte & 15U];
            }
            return fallback;
        }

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

        constexpr std::size_t HEX_DIGITS{ 16 }, KEY_START{ 19 }, KEY_LENGTH{ 36 }, STAMP_START{ 56 };
        bool hex(std::string_view s)
        {
            return s.size() == HEX_DIGITS && std::ranges::all_of(s, [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            });
        }

        auto parse_id(std::string_view name) -> std::optional<std::uint64_t>
        {
            if (!name.starts_with("r-") || !(name.ends_with(".json") || name.ends_with(".tmp"))) {
                return {};
            }
            name = name.substr(0, name.rfind('.'));
            if (name.size() <= STAMP_START || name[18] != '-' || name[21] != '-' || name[38] != '-' ||
                name[55] != '-' || (name[19] != 'c' && name[19] != 'l') ||
                (name[20] != '4' && name[20] != '7') || !hex(name.substr(2, HEX_DIGITS)) ||
                !hex(name.substr(22, HEX_DIGITS)) || !hex(name.substr(39, HEX_DIGITS))) {
                return {};
            }
            const auto date{ name.substr(STAMP_START) };
            const auto digit{ [](char c) { return c >= '0' && c <= '9'; } };
            if (date.starts_with("up")) {
                if (date.size() < 3 || date.size() > 22 || !std::ranges::all_of(date.substr(2), digit)) {
                    return {};
                }
            }
            else if (date.size() != 19 || date[8] != 'T' || date.back() != 'Z' ||
                     !std::ranges::all_of(date.substr(0, 8), digit) ||
                     !std::ranges::all_of(date.substr(9, 9), digit)) {
                return {};
            }
            const auto sequence{ name.substr(2, HEX_DIGITS) };
            std::uint64_t id{};
            const auto parsed{ std::from_chars(sequence.data(), sequence.data() + sequence.size(), id, 16) };
            if (parsed.ec != std::errc{} || id == 0) {
                return {};
            }
            return id;
        }

        template<class F>
        int visit_entries(bool staging, F&& visit)
        {
            struct Scan
            {
                bool staging;
                F& visit;
            };
            Scan scan{ staging, visit };
            return storage::visit(
              [](void* context, std::string_view name, std::uint64_t size, bool directory) noexcept {
                const auto& scan{ *static_cast<Scan*>(context) };
                if (!directory && name.ends_with(".tmp") == scan.staging) {
                    if (const auto id{ parse_id(name) }) {
                        try {
                            scan.visit(*id, name, size);
                        } catch (const std::bad_alloc&) {
                            return ENOMEM;
                        }
                    }
                }
                return 0;
            }, &scan);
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
            std::array<std::string, 6> fallback{};
            Document doc{ .schema = 1,
                          .id = id,
                          .boot_id = e.boot_id,
                          .event_id = e.event_id,
                          .uptime_ms = e.uptime_ms,
                          .utc_ms = e.utc_ms,
                          .kind = e.kind == Kind::Crash ? "crash" : "log",
                          .core = e.core == Core::IO ? "M4" : "M7",
                          .level = ::reports::level_name(e.level),
                          .build_id = json_text(e.build_id, fallback[0]),
                          .message = json_text(e.message, fallback[1]),
                          .file = json_text(e.file, fallback[2]),
                          .function = json_text(e.function, fallback[3]),
                          .context = json_text(e.context, fallback[4]),
                          .line = e.line,
                          .column = e.column,
                          .truncated = e.truncated,
                          .fault = e.fault };
            if (e.fault) {
                doc.fault->detail = json_text(e.fault->detail, fallback[5]);
            }
            // A resizable Glaze buffer reserves six bytes for every input byte in a string.
            // A bounded span measures actual escaping. Allow room for keys and integer fields.
            constexpr std::size_t padding{ glz::write_padding_bytes + 32 };
            std::size_t capacity{ padding + (doc.fault ? 576UZ : 384UZ) };
            for (const auto field :
                 { doc.build_id,
                   doc.message,
                   doc.file,
                   doc.function,
                   doc.context,
                   doc.fault ? std::string_view{ doc.fault->detail } : std::string_view{} }) {
                capacity += field.size();
                for (const unsigned char c : field) {
                    if (c < 0x20U) {
                        capacity += 5;
                    }
                    else if (c == '"' || c == '\\') {
                        ++capacity;
                    }
                }
            }
            // Keep the published limit exact even when the conservative sizing allowance exceeds it.
            capacity = std::min(capacity, storage::MAX_DOCUMENT + padding);
            std::string text(capacity, '\0');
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

        int make_room(std::uint64_t bytes, bool staged)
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
            const auto headroom{ FREE_RESERVE + (staged ? 0 : need + unit) };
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
                Document d{};
                const auto final{ item.name.substr(0, item.name.size() - 4) + ".json" };
                const bool valid{ text && !glz::read_json(d, *text) && d.schema == 1 && d.id == item.id &&
                                  (d.core == "M4" || d.core == "M7") &&
                                  (d.kind == "log" || d.kind == "crash") &&
                                  final ==
                                    filename(d.id,
                                             Event{ .kind = d.kind == "crash" ? Kind::Crash : Kind::Log,
                                                    .core = d.core == "M4" ? Core::IO : Core::UI,
                                                    .boot_id = d.boot_id,
                                                    .event_id = d.event_id,
                                                    .uptime_ms = d.uptime_ms,
                                                    .utc_ms = d.utc_ms }) };
                if (valid) {
                    bool present{};
                    if (const int err{
                          visit_entries(false, [&](auto, auto name, auto) { present |= name == final; }) };
                        err) {
                        return err;
                    }
                    if (!present) {
                        if (auto err{ make_room(item.bytes, true) }; err) {
                            return err;
                        }
                        if (auto err{ storage::publish(tmp.c_str(), path(final).c_str(), false) }; !err) {
                            continue;
                        }
                        else if (err != EEXIST) {
                            return err;
                        }
                    }
                }
                if (auto err{ storage::remove(tmp.c_str()) }; err && err != ENOENT) {
                    return err;
                }
            }
        }

        auto saved_level(const char* location) -> std::expected<Level, int>
        {
            const auto text{ storage::read(location, 512) };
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
            if (field.size() > limit) {
                while (limit > 0 && (static_cast<unsigned char>(field[limit]) & 0xC0U) == 0x80U) {
                    --limit;
                }
                field.resize(limit);
                truncated = true;
            }
        }
    }

    auto Archive::key(const Event& event) -> Key
    {
        return { event.kind, event.core, event.boot_id, event.event_id };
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
        std::array<char, glz::write_padding_bytes + 64> text{};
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

    bool Archive::requestLevel(Level value)
    {
        std::scoped_lock lock{ m_mutex };
        if (m_status.saving_level || ::reports::level_name(value).empty()) {
            return false;
        }
        m_requestedLevel = value;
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
        bound(event.build_id, 96, event.truncated);
        bound(event.message, 768, event.truncated);
        bound(event.file, 256, event.truncated);
        bound(event.function, 384, event.truncated);
        bound(event.context, 96, event.truncated);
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
        if (const auto err{ make_room(text->size(), false) }; err) {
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
            std::optional<Level> requested{};
            {
                std::scoped_lock lock{ m_mutex };
                requested = std::exchange(m_requestedLevel, {});
            }
            if (requested) {
                try {
                    const auto saved{ setLevel(*requested) };
                    std::scoped_lock lock{ m_mutex };
                    m_status.last_error = saved ? 0 : saved.error();
                } catch (const std::bad_alloc&) {
                    recordError(ENOMEM);
                }
                std::scoped_lock lock{ m_mutex };
                m_status.saving_level = false;
            }
            try {
#if defined(GIGA_APPLICATION) && defined(CORE_CM7)
                if (now >= next_try) {
                    hal::crash::Pending pending{};
                    if (hal::crash::next(pending)) {
                        const auto& record{ pending.record };
                        Event event{ .kind = Kind::Crash,
                                     .core = record.core == 4 ? Core::IO : Core::UI,
                                     .level = Level::Critical,
                                     .boot_id = record.boot,
                                     .event_id = pending.slot,
                                     .uptime_ms = record.uptime_ms,
                                     .message = record.message,
                                     .file = record.file,
                                     .function = record.function,
                                     .line = record.line,
                                     .column = record.column,
                                     .truncated = (record.flags & hal::crash::TRUNCATED) != 0,
                                     .fault = ::reports::Fault{ record.pc,
                                                                record.lr,
                                                                record.sp,
                                                                record.cfsr,
                                                                record.hfsr,
                                                                record.bfar,
                                                                record.mmfar,
                                                                record.ipsr,
                                                                record.flags,
                                                                record.detail } };
                        if ((record.flags & hal::crash::VALID_UTC) != 0) {
                            event.utc_ms = record.utc_ms;
                        }
                        for (const auto byte : std::as_bytes(std::span{ record.pair_id })) {
                            event.build_id += std::format("{:02x}", std::to_integer<unsigned>(byte));
                        }
                        const auto committed{ importCrash(event) };
                        if (committed && hal::crash::acknowledge(pending)) {
                            continue;
                        }
                        if (committed) {
                            recordError(EIO);
                        }
                        next_try = now + RETRY;
                    }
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
