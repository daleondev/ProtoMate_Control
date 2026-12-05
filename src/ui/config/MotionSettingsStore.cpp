#include "MotionSettingsStore.hpp"

#include <array>
#include <cerrno>
#include <fcntl.h>
#include <span>
#include <sys/stat.h>
#include <utility>
#if PROTOMATE_MOTION_FILEX
#include "runtime/libc/filesystem.hpp"

// These descriptors always address FileX, including when the controller runs on Linux.
// NOLINTBEGIN(bugprone-reserved-identifier,readability-identifier-naming)
extern "C" int _open(const char*, int, ...);
extern "C" int _close(int);
extern "C" int _read(int, char*, int);
extern "C" int _write(int, const char*, int);
extern "C" int _fsync(int);
extern "C" int _rename(const char*, const char*);
extern "C" int _unlink(const char*);
// NOLINTEND(bugprone-reserved-identifier,readability-identifier-naming)
#endif

namespace ui::config
{
    namespace
    {
        constexpr const char* PROFILE{ "/flash/robot.toml" };
        constexpr const char* PRIMARY{ "/flash/motion.toml" };
        constexpr const char* BACKUP{ "/flash/motion.bak" };
        constexpr const char* STAGING{ "/flash/motion.tmp" };
        // #embed supplies the bounds of the checked-in commissioning document.
        // NOLINTNEXTLINE(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays)
        constexpr char TEMPLATE_BYTES[]{
#embed "../../../docs/robot/profiles/commissioning-template.toml"
        };
        constexpr std::string_view COMMISSIONING_TEMPLATE{ std::span{ TEMPLATE_BYTES } };
        static_assert(!COMMISSIONING_TEMPLATE.empty() && COMMISSIONING_TEMPLATE.size() <= MAX_PROFILE_BYTES);
        using Document = std::expected<std::string, int>;
        using FileStamp = std::expected<std::size_t, int>;
        using Result = std::expected<void, std::string>;
        using Purpose = motion::RobotConfiguration::Purpose;

#if PROTOMATE_MOTION_FILEX
        constexpr std::size_t READ_CHUNK_BYTES{ 256 };
        class Descriptor final
        {
          public:
            Descriptor(const char* path, int flags)
              // FileX exposes the Newlib variadic open ABI.
              // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg)
              : m_fd{ _open(path, flags, S_IRUSR | S_IWUSR) }
            {
            }
            Descriptor(const Descriptor&) = delete;
            Descriptor& operator=(const Descriptor&) = delete;
            Descriptor(Descriptor&&) = delete;
            Descriptor& operator=(Descriptor&&) = delete;
            ~Descriptor()
            {
                if (m_fd >= 0) {
                    static_cast<void>(_close(m_fd));
                }
            }
            [[nodiscard]] int get() const { return m_fd; }
            int close() { return _close(std::exchange(m_fd, -1)); }

          private:
            int m_fd;
        };

        Document read_file(const char* path, std::size_t limit)
        {
            const Descriptor file{ path, O_RDONLY };
            if (file.get() < 0) {
                return std::unexpected{ errno };
            }
            std::string data{};
            std::array<char, READ_CHUNK_BYTES> chunk{};
            for (;;) {
                const int size{ _read(file.get(), chunk.data(), static_cast<int>(chunk.size())) };
                if (size < 0) {
                    return std::unexpected{ errno };
                }
                if (size == 0) {
                    return data;
                }
                if (static_cast<std::size_t>(size) > limit - data.size()) {
                    return std::unexpected{ EFBIG };
                }
                data.append(chunk.data(), static_cast<std::size_t>(size));
            }
        }

        int write_file(const char* path, std::string_view text)
        {
            Descriptor file{ path, O_WRONLY | O_CREAT | O_TRUNC };
            if (file.get() < 0) {
                return errno;
            }
            while (!text.empty()) {
                const int count{ _write(file.get(), text.data(), static_cast<int>(text.size())) };
                if (count < 0) {
                    return errno;
                }
                if (count == 0) {
                    return EIO;
                }
                text.remove_prefix(static_cast<std::size_t>(count));
            }
            if (_fsync(file.get()) < 0 || file.close() < 0) {
                return errno;
            }
            return 0;
        }

        int install_staging()
        {
            // The FileX wrapper flushes destination directory metadata before returning.
            return _rename(STAGING, PRIMARY) < 0 ? errno : 0;
        }
#else
        Document read_file(const char*, std::size_t) { return std::unexpected{ ENODEV }; }
        int write_file(const char*, std::string_view) { return ENODEV; }
        int install_staging() { return ENODEV; }
#endif

        FileStamp stamp(const Document& file)
        {
            return file.transform(
              [](const std::string& data) { return std::hash<std::string_view>{}(data); });
        }

        std::string storage_error(const char* path, int error)
        {
            if (error == ENODEV) {
                return std::string{ path } + " storage unavailable";
            }
            if (error == ENOENT) {
                return std::string{ path } + " missing";
            }
            if (error == EFBIG) {
                return std::string{ path } + " exceeds size limit";
            }
            return std::string{ path } + " I/O error " + std::to_string(error);
        }

        std::expected<MotionProfile, std::string> select_profile(const Document& document,
                                                                 const ::motion::trajectory::Capabilities& hw,
                                                                 std::optional<Purpose> purpose,
                                                                 const motion::ConfigurationProvider& plant)
        {
            if (document) {
                if (*document == COMMISSIONING_TEMPLATE) {
                    return std::unexpected{ "Commission /flash/robot.toml, then restart" };
                }
                return read_profile(*document, hw, purpose);
            }
            if (purpose == Purpose::Simulation && plant &&
                (document.error() == ENOENT || document.error() == ENODEV)) {
                if (const auto model{ plant(hw) }) {
                    return plant_profile(*model, hw);
                }
                return std::unexpected{ "Simulator plant unavailable" };
            }
            return std::unexpected{ storage_error(PROFILE, document.error()) };
        }

        void restore_tuning(SettingsSnapshot& settings, const Document& primary, bool& primary_valid)
        {
            auto decode{ [&](const Document& file,
                             const char* path) -> std::expected<MotionTuning, std::string> {
                if (!file) {
                    return std::unexpected{ storage_error(path, file.error()) };
                }
                return read_tuning(*file, *settings.profile, settings.capabilities);
            } };
            auto tuning{ decode(primary, PRIMARY) };
            primary_valid = tuning.has_value();
            if (tuning) {
                settings.status = "Saved tuning";
            }
            else {
                const auto backup{ read_file(BACKUP, MAX_TUNING_BYTES) };
                auto recovered{ decode(backup, BACKUP) };
                if (recovered) {
                    settings.status = "Recovered tuning from backup. " + tuning.error();
                    tuning = std::move(recovered);
                }
                else if (!primary && primary.error() == ENOENT && !backup && backup.error() == ENOENT) {
                    settings.status = "Profile defaults";
                }
                else {
                    settings.status = "Profile defaults in use. " + tuning.error();
                    if (backup || backup.error() != ENOENT) {
                        settings.status += ". Backup error. " + recovered.error();
                    }
                }
            }
            settings.tuning = tuning.value_or(settings.profile->defaults);
            settings.mechanics = settings.profile->mechanics;
            apply_tuning(*settings.mechanics, settings.tuning);
        }

        Result check_revision(const SettingsView& view, std::uint64_t revision)
        {
            if (!view || !view->profile) {
                return std::unexpected{ "A robot profile is required" };
            }
            if (view->revision != revision) {
                return std::unexpected{ "Settings changed. Reopen the editor" };
            }
            return {};
        }

        Result check_file(const Document& file, const FileStamp& expected, const char* path)
        {
            if (!file && file.error() != ENOENT) {
                return std::unexpected{ storage_error(path, file.error()) };
            }
            if (stamp(file) != expected) {
                return std::unexpected{ std::string{ path } + " changed on disk. Restart to load it" };
            }
            return {};
        }
    }

    int ensure_commissioning_template() noexcept
    {
#if PROTOMATE_MOTION_FILEX
        constexpr const char* staging{ "/flash/.robot-init.tmp" };
        static std::mutex staging_mutex{};
        const std::scoped_lock lock{ staging_mutex };
        runtime::filex::EntryInformation info{};
        if (const int error{ runtime::filex::information(PROFILE, info) }; error != ENOENT) {
            return error;
        }
        // A power loss can leave a partial staging file. Only a complete, flushed
        // document is eligible for promotion to the installer's profile.
        if (const int error{ write_file(staging, COMMISSIONING_TEMPLATE) }; error != 0) {
            return error;
        }
        const int error{ runtime::filex::rename_if_absent(staging, PROFILE) };
        if (error == EEXIST) {
            // An installer supplied a profile after the initial directory lookup.
            return _unlink(staging) < 0 ? errno : 0;
        }
        return error;
#else
        return ENODEV;
#endif
    }

#if defined(HAL_PLATFORM_LINUX)
    int install_demo_profile(std::string_view document) noexcept
    {
#if PROTOMATE_MOTION_FILEX
        // Boot is single-threaded here. An installer-owned, even malformed, file wins.
        try {
            const auto existing{ read_file(PROFILE, MAX_PROFILE_BYTES) };
            if (existing && *existing != COMMISSIONING_TEMPLATE) {
                return 0;
            }
            if (!existing && existing.error() != ENOENT) {
                return existing.error();
            }
            constexpr const char* staging{ "/flash/.robot-demo.tmp" };
            if (const auto error{ write_file(staging, document) }; error) {
                return error;
            }
            if (existing) {
                return _rename(staging, PROFILE) < 0 ? errno : 0;
            }
            const auto error{ runtime::filex::rename_if_absent(staging, PROFILE) };
            if (error == EEXIST) {
                return _unlink(staging) < 0 ? errno : 0;
            }
            return error;
        } catch (const std::bad_alloc&) {
            return ENOMEM;
        }
#else
        static_cast<void>(document);
        return ENODEV;
#endif
    }
#endif

    SettingsView MotionSettingsStore::current() const
    {
        const std::scoped_lock lock{ m_publication };
        return m_active;
    }

    void MotionSettingsStore::publish(SettingsView settings)
    {
        const std::scoped_lock lock{ m_publication };
        m_active = std::move(settings);
    }

    SettingsView MotionSettingsStore::load(const ::motion::trajectory::Capabilities& hardware,
                                           std::optional<Purpose> purpose,
                                           const motion::ConfigurationProvider& plant)
    {
        const auto matches{ [&](const SettingsView& view) {
            return view && view->hardware == hardware.hardware_fingerprint &&
                   view->required_purpose == purpose &&
                   view->capabilities.coordinated_execution == hardware.coordinated_execution;
        } };
        if (auto active{ current() }; matches(active)) {
            return active;
        }
        const std::scoped_lock writer{ m_writer };
        auto previous{ current() };
        if (matches(previous)) {
            return previous;
        }
        auto next{ std::make_shared<SettingsSnapshot>() };
        next->hardware = hardware.hardware_fingerprint;
        next->capabilities = hardware;
        next->required_purpose = purpose;
        next->revision = previous ? previous->revision + 1U : 1U;
        const auto profile_document{ read_file(PROFILE, MAX_PROFILE_BYTES) };
        auto profile{ select_profile(profile_document, hardware, purpose, plant) };
        bool primary_valid{};
        FileStamp tuning_stamp{ std::unexpected{ ENOENT } };
        if (profile) {
            next->profile = std::make_shared<const MotionProfile>(std::move(*profile));
            const auto primary{ read_file(PRIMARY, MAX_TUNING_BYTES) };
            tuning_stamp = stamp(primary);
            restore_tuning(*next, primary, primary_valid);
        }
        else {
            next->status = std::move(profile.error());
        }
        m_profileStamp = stamp(profile_document);
        m_tuningStamp = tuning_stamp;
        m_primaryValid = primary_valid;
        publish(next);
        return next;
    }

    Result MotionSettingsStore::validate(std::uint64_t expected_revision, const MotionTuning& tuning) const
    {
        const auto active{ current() };
        if (auto valid{ check_revision(active, expected_revision) }; !valid) {
            return valid;
        }
        return validate_tuning(tuning, *active->profile, active->capabilities);
    }

    Result MotionSettingsStore::save(std::uint64_t expected_revision, const MotionTuning& tuning)
    {
        const std::scoped_lock writer{ m_writer };
        if (auto valid{ validate(expected_revision, tuning) }; !valid) {
            return valid;
        }
        const auto active{ current() };
        const auto encoded{ write_tuning(tuning, *active->profile) };
        if (!encoded) {
            return std::unexpected{ encoded.error() };
        }
        if (encoded->size() > MAX_TUNING_BYTES) {
            return std::unexpected{ storage_error(PRIMARY, EFBIG) };
        }
        if (auto check{ check_file(read_file(PROFILE, MAX_PROFILE_BYTES), m_profileStamp, PROFILE) };
            !check) {
            return check;
        }
        const auto primary{ read_file(PRIMARY, MAX_TUNING_BYTES) };
        if (auto check{ check_file(primary, m_tuningStamp, PRIMARY) }; !check) {
            return check;
        }
        if (const int error{ write_file(STAGING, *encoded) }; error != 0) {
            return std::unexpected{ storage_error(STAGING, error) };
        }
        const auto staged{ read_file(STAGING, MAX_TUNING_BYTES) };
        if (!staged || *staged != *encoded) {
            return std::unexpected{ "Tuning read-back failed" };
        }
        const auto verified{ read_tuning(*staged, *active->profile, active->capabilities) };
        if (!verified) {
            return std::unexpected{ verified.error() };
        }
        auto next{ std::make_shared<SettingsSnapshot>(*active) };
        ++next->revision;
        next->tuning = *verified;
        apply_tuning(next->mechanics.emplace(active->profile->mechanics), *verified);
        next->status = "Saved tuning";
        // Keep the valid primary in place while refreshing the backup. If boot recovered from
        // backup, the damaged or missing primary must never overwrite that only good copy.
        if (m_primaryValid && primary) {
            if (const int error{ write_file(BACKUP, *primary) }; error != 0) {
                return std::unexpected{ storage_error(BACKUP, error) };
            }
            if (read_file(BACKUP, MAX_TUNING_BYTES) != primary) {
                return std::unexpected{ "Tuning backup verification failed" };
            }
        }
        if (const int error{ install_staging() }; error != 0) {
            return std::unexpected{ storage_error(PRIMARY, error) };
        }
        m_tuningStamp = stamp(staged);
        m_primaryValid = true;
        publish(std::move(next));
        return {};
    }
}
