#include "MotionSettingsFixture.hpp"
#include "common/icc/catalog/services.hpp"
#include "runtime/libc/filesystem.hpp"
#include "runtime/thread.hpp"
#include "ui/motion/Axis.hpp"

#include <atomic>
#include <cerrno>
#include <fcntl.h>
#include <future>
#include <gtest/gtest.h>
#include <string_view>
#include <sys/stat.h>

extern "C" int _open(const char*, int, ...);
extern "C" int _close(int);
extern "C" int _read(int, char*, int);
extern "C" int _write(int, const char*, int);
extern "C" int _stat(const char*, struct stat*);
extern "C" int _rename(const char*, const char*);
extern "C" int _unlink(const char*);
extern "C" int _mkdir(const char*, mode_t);
extern "C" int _rmdir(const char*);

namespace
{
    using namespace motion_settings_fixture;
    using namespace pnm::units::literals;
    using ui::config::ensure_commissioning_template;
    using ui::config::MotionSettingsStore;
    constexpr char PROFILE[]{ "/flash/robot.toml" };
    constexpr char PROFILE_STAGING[]{ "/flash/.robot-init.tmp" };
    constexpr char PRIMARY[]{ "/flash/motion.toml" };
    constexpr char BACKUP[]{ "/flash/motion.bak" };
    constexpr char STAGING[]{ "/flash/motion.tmp" };

    void write_file(const char* path, std::string_view text)
    {
        const int file{ _open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600) };
        ASSERT_GE(file, 0);
        EXPECT_EQ(_write(file, text.data(), static_cast<int>(text.size())), text.size());
        ASSERT_EQ(_close(file), 0);
    }

    void expect_file(const char* path, std::string_view expected)
    {
        const int file{ _open(path, O_RDONLY) };
        ASSERT_GE(file, 0) << path;
        std::string contents(expected.size() + 1U, '\0');
        const int count{ _read(file, contents.data(), static_cast<int>(contents.size())) };
        ASSERT_EQ(_close(file), 0);
        ASSERT_EQ(count, expected.size()) << path;
        contents.resize(expected.size());
        EXPECT_EQ(contents, expected) << path;
    }

    void expect_missing(const char* path)
    {
        struct stat info{};
        const auto result{ _stat(path, &info) };
        const int error{ errno };
        ASSERT_EQ(result, -1) << path;
        EXPECT_EQ(error, ENOENT) << path;
    }

    std::string_view commissioning_template()
    {
        static constexpr unsigned char content[]{
#embed "../../docs/robot/profiles/commissioning-template.toml"
        };
        return { reinterpret_cast<const char*>(content), sizeof(content) };
    }

    std::string commissioned_profile()
    {
        std::string document{ simulator_file() };
        document.replace(document.find("purpose = \"simulation\""),
                         sizeof("purpose = \"simulation\"") - 1,
                         "purpose = \"physical\"");
        document.replace(
          document.find("calibrated = false"), sizeof("calibrated = false") - 1, "calibrated = true");
        document += "\n# Installer calibration log retained verbatim.\n";
        return document;
    }

    class MotionSettingsStoreTest : public ::testing::Test
    {
      protected:
        static void SetUpTestSuite() { runtime_filex_initialize(); }
        void SetUp() override { ASSERT_TRUE(runtime::filex::initialized()); }
        void TearDown() override
        {
            for (const char* path : { PROFILE, PROFILE_STAGING, PRIMARY, BACKUP, STAGING }) {
                static_cast<void>(_unlink(path));
            }
            static_cast<void>(_rmdir(BACKUP));
            static_cast<void>(_rmdir(STAGING));
        }
        MotionSettingsStore store;
    };

    TEST_F(MotionSettingsStoreTest, FirstPhysicalBootInstallsOnlyTheUncommissionedTemplate)
    {
        using Purpose = ui::motion::RobotConfiguration::Purpose;
        const auto expected{ commissioning_template() };
        ASSERT_EQ(ensure_commissioning_template(), 0);
        expect_file(PROFILE, expected);
        expect_missing(PRIMARY);
        const auto initial{ store.load(hardware(), Purpose::Physical, plant) };
        EXPECT_FALSE(initial->profile);
        EXPECT_FALSE(initial->mechanics);
        EXPECT_EQ(initial->status, "Commission /flash/robot.toml, then restart");
        EXPECT_FALSE(store.save(initial->revision, {}));
        ASSERT_EQ(ensure_commissioning_template(), 0);
        MotionSettingsStore reboot;
        const auto after{ reboot.load(hardware(), Purpose::Physical, plant) };
        EXPECT_FALSE(after->profile);
        EXPECT_FALSE(after->mechanics);
        EXPECT_EQ(after->status, initial->status);
        expect_file(PROFILE, expected);
        expect_missing(PRIMARY);
    }

    TEST_F(MotionSettingsStoreTest, PhysicalStartupCompletesAnInterruptedTemplateInstallation)
    {
        write_file(PROFILE_STAGING, "# Incomplete first boot");
        ASSERT_EQ(ensure_commissioning_template(), 0);
        expect_file(PROFILE, commissioning_template());
        expect_missing(PROFILE_STAGING);
        expect_missing(PRIMARY);
    }

    TEST_F(MotionSettingsStoreTest, PhysicalProfileLoadLeavesMissingFilesAlone)
    {
        const auto view{ store.load(hardware(), ui::motion::RobotConfiguration::Purpose::Physical, plant) };
        EXPECT_FALSE(view->profile);
        EXPECT_FALSE(view->mechanics);
        EXPECT_TRUE(view->status.contains("robot.toml missing")) << view->status;
        expect_missing(PROFILE);
        expect_missing(PRIMARY);
    }

    TEST_F(MotionSettingsStoreTest, StartupPreservesEmptyAndMalformedInstallerProfiles)
    {
        for (const std::string_view document : { "", "# Commissioning in progress\n[invalid profile]" }) {
            SCOPED_TRACE(document);
            write_file(PROFILE, document);
            write_file(PROFILE_STAGING, "# Incomplete first boot");
            ASSERT_EQ(ensure_commissioning_template(), 0);
            MotionSettingsStore reboot;
            const auto physical{ reboot.load(
              hardware(), ui::motion::RobotConfiguration::Purpose::Physical, plant) };
            EXPECT_FALSE(physical->profile);
            EXPECT_FALSE(physical->mechanics);
            EXPECT_FALSE(physical->status.empty());
            const auto simulator{ load(reboot) };
            EXPECT_FALSE(simulator->mechanics);
            expect_file(PROFILE, document);
            expect_missing(PRIMARY);
        }
    }

    TEST_F(MotionSettingsStoreTest, SavesPersistWithoutMutatingExistingSnapshots)
    {
        const auto original{ load(store) };
        ASSERT_TRUE(original->profile) << original->status;
        expect_missing(PROFILE);
        expect_missing(PRIMARY);
        EXPECT_EQ(original, load(store));
        auto tuning{ original->tuning };
        tuning.reference[2].timeout = 22_s;
        ASSERT_TRUE(store.save(original->revision, tuning));
        const auto saved{ store.current() };
        ASSERT_TRUE(saved->mechanics);
        EXPECT_EQ(saved->tuning.reference[2].timeout, 22_s);
        EXPECT_EQ(saved->mechanics->homing[2].timeout, 22_s);
        EXPECT_EQ(original->mechanics->homing[2].timeout, original->profile->defaults.reference[2].timeout);
        EXPECT_FALSE(store.save(original->revision, tuning));
        MotionSettingsStore reboot;
        const auto loaded{ load(reboot) };
        EXPECT_EQ(loaded->status, "Saved tuning");
        EXPECT_EQ(loaded->tuning.reference[2].timeout, 22_s);
    }

    TEST_F(MotionSettingsStoreTest, InterruptedReplaceAndDamagedPrimaryRecoverLastGoodTuning)
    {
        const auto original{ load(store) };
        ASSERT_TRUE(original->profile) << original->status;
        auto tuning{ original->tuning };
        tuning.reference[1].timeout = 24_s;
        ASSERT_TRUE(store.save(original->revision, tuning));
        tuning.reference[1].timeout = 21_s;
        ASSERT_TRUE(store.save(store.current()->revision, tuning));
        // Emulate power loss while FileX is replacing the canonical directory entry.
        ASSERT_EQ(_rename(PRIMARY, STAGING), 0);
        MotionSettingsStore restart;
        const auto backup{ load(restart) };
        EXPECT_NE(backup->status.find("Recovered"), std::string::npos);
        EXPECT_EQ(backup->tuning.reference[1].timeout, 24_s);
        write_file(PRIMARY, "truncated =");
        MotionSettingsStore interrupted;
        const auto recovered{ load(interrupted) };
        EXPECT_NE(recovered->status.find("Recovered"), std::string::npos);
        ASSERT_TRUE(interrupted.save(recovered->revision, tuning));
        ASSERT_EQ(_unlink(PRIMARY), 0);
        MotionSettingsStore again;
        EXPECT_EQ(load(again)->tuning.reference[1].timeout, 24_s);
    }

    TEST_F(MotionSettingsStoreTest, LateInstallerEditsAndInvalidValuesPreserveTheActiveRevision)
    {
        const auto initial{ load(store) };
        ASSERT_TRUE(initial->profile) << initial->status;
        auto invalid{ initial->tuning };
        invalid.reference[0].latch = invalid.reference[0].seek;
        EXPECT_FALSE(store.save(initial->revision, invalid));
        EXPECT_EQ(initial, store.current());
        write_file(PRIMARY, "# External edit");
        EXPECT_FALSE(store.save(initial->revision, initial->tuning));
        ASSERT_EQ(_unlink(PRIMARY), 0);
        write_file(PROFILE, "# Calibration being installed");
        EXPECT_FALSE(store.save(initial->revision, initial->tuning));
        EXPECT_EQ(initial, store.current());
    }

    TEST_F(MotionSettingsStoreTest, FailedStagingAndBackupWritesLeaveThePreviousSaveUsable)
    {
        const auto initial{ load(store) };
        ASSERT_TRUE(initial->profile) << initial->status;
        auto tuning{ initial->tuning };
        tuning.reference[0].timeout = 23_s;
        ASSERT_EQ(_mkdir(STAGING, 0700), 0);
        EXPECT_FALSE(store.save(initial->revision, tuning));
        EXPECT_EQ(store.current(), initial);
        ASSERT_EQ(_rmdir(STAGING), 0);
        ASSERT_TRUE(store.save(initial->revision, tuning));
        const auto saved{ store.current() };
        tuning.reference[0].timeout = 26_s;
        ASSERT_EQ(_mkdir(BACKUP, 0700), 0);
        EXPECT_FALSE(store.save(saved->revision, tuning));
        EXPECT_EQ(store.current(), saved);
        MotionSettingsStore restart;
        EXPECT_EQ(load(restart)->tuning.reference[0].timeout, 23_s);
        ASSERT_EQ(_rmdir(BACKUP), 0);
        EXPECT_TRUE(store.save(saved->revision, tuning));
    }

    TEST_F(MotionSettingsStoreTest, SavingPreservesCommissioningFileAndRecommissioningDropsOldOverrides)
    {
        std::string document{ commissioned_profile() };
        const auto hw{ simulator_hardware() };
        using Purpose = ui::motion::RobotConfiguration::Purpose;
        write_file(PROFILE, document);
        ASSERT_EQ(ensure_commissioning_template(), 0);
        const auto initial{ store.load(hw, Purpose::Physical) };
        ASSERT_TRUE(initial->profile) << initial->status;
        expect_file(PROFILE, document);
        expect_missing(PRIMARY);
        auto tuning{ initial->tuning };
        tuning.reference[2].timeout = 16_s;
        ASSERT_TRUE(store.save(initial->revision, tuning));
        expect_file(PROFILE, document);
        MotionSettingsStore saved;
        EXPECT_EQ(saved.load(hw, Purpose::Physical)->tuning.reference[2].timeout, 16_s);
        document.replace(document.find("revision = 1"), sizeof("revision = 1") - 1, "revision = 2");
        write_file(PROFILE, document);
        MotionSettingsStore restart;
        const auto changed{ restart.load(hw, Purpose::Physical) };
        ASSERT_TRUE(changed->profile) << changed->status;
        EXPECT_EQ(changed->profile->revision, 2U);
        EXPECT_NE(changed->status.find("Profile defaults"), std::string::npos);
        EXPECT_EQ(changed->tuning.reference[2].timeout, initial->tuning.reference[2].timeout);
    }
    TEST_F(MotionSettingsStoreTest, ColdAxisAdmissionAndStopUseTheSameMappedMotor)
    {
        namespace tr = ::motion::trajectory;
        using namespace std::chrono_literals;
        const auto hw{ simulator_hardware() };
        auto profile{ commissioned_profile() };
        profile[profile.find("motor = 1") + sizeof("motor = ") - 1] = '2';
        profile[profile.find("motor = 2", profile.find("[elbow]")) + sizeof("motor = ") - 1] = '1';
        write_file(PROFILE, profile);
        pnm::msg::Bus bus;
        ui::motion::Client client{ bus };
        ui::motion::Robot robot{ bus, client };
        client.setConnected(true);
        robot.setConnected(true);
        std::atomic_uint8_t stopped{}, acquired{};
        std::atomic_uint inspections{};
        auto serve{ [&](const tr::Packet& packet) {
            const auto request{ tr::decode_request(packet) };
            if (request && request->operation == tr::Operation::Inspect) {
                ++inspections;
            }
            if (request && request->operation == tr::Operation::Stop) {
                stopped = request->axes;
            }
            if (request && request->operation == tr::Operation::Acquire) {
                acquired = request->axes;
            }
            return tr::encode(tr::Reply{ .capabilities = hw, .boot = 1, .session = 2 });
        } };
        auto trajectory{ bus.service<^^icc::Services::io_trajectory>().serve(serve) };
        auto control{ bus.service<^^icc::Services::io_trajectory_control>().serve(serve) };
        auto server{ runtime::thread::create_jthread({ .name = "mapped stop IO", .stack_size = 65536U },
                                                     [&](const std::stop_token& stop) {
            while (!stop.stop_requested()) {
                trajectory.poll();
                control.poll();
                std::this_thread::sleep_for(1ms);
            }
        }) };
        client.remotePermission(true);
        const auto source{ client.openRemote() };
        ASSERT_NE(source, 0U);
        using Request = ui::motion::Robot::ExecutionRequest;
        Request remote_shoulder{};
        remote_shoulder.source = source;
        remote_shoulder.family = ::motion::Family::Axis;
        remote_shoulder.kind = Request::Kind::Home;
        remote_shoulder.axes = 1;
        try {
            robot.submit(remote_shoulder);
            FAIL() << "Remote axis admission must wait for the commissioned mapping";
        } catch (const std::runtime_error& error) {
            EXPECT_STREQ(error.what(), "Robot configuration is loading; retry the axis command");
        }
        EXPECT_EQ(inspections.load(), 0U);
        EXPECT_FALSE(robot.motionSettings());
        const auto shoulder{ robot.shoulder().home() };
        EXPECT_EQ(inspections.load(), 1U);
        const auto elbow{ robot.elbow().home() };
        robot.stopAxis(0);
        EXPECT_EQ(stopped.load(), 2);
        EXPECT_TRUE(client.cancellation(shoulder).stop_requested());
        EXPECT_FALSE(client.cancellation(elbow).stop_requested());

        ASSERT_EQ(client.acquire({ .id = elbow, .configuration = 123 }).error, tr::Error::None);
        EXPECT_EQ(acquired.load(), 1);
        ASSERT_TRUE(client.renewRemote(source, {}));
        const auto second_shoulder{ robot.submit(remote_shoulder) };
        EXPECT_EQ(inspections.load(), 1U);
        robot.stopAxis(1);
        EXPECT_EQ(stopped.load(), 1);
        EXPECT_TRUE(client.cancellation(elbow).stop_requested());
        EXPECT_FALSE(client.cancellation(second_shoulder).stop_requested());
        client.remotePermission(false);
        EXPECT_THROW(robot.submit(remote_shoulder), std::runtime_error);
    }

    TEST_F(MotionSettingsStoreTest, QueuedHomesKeepTheirConfigurationAndSavingInvalidatesPreviews)
    {
        namespace tr = ::motion::trajectory;
        using Robot = ui::motion::Robot;
        using namespace std::chrono_literals;
        const auto hw{ simulator_hardware() };
        write_file(PROFILE, commissioned_profile());
        pnm::msg::Bus bus;
        ui::motion::Client client{ bus };
        Robot robot{ bus, client };
        client.setConnected(true);
        robot.setConnected(true);
        // Inspect and reserve through the ordinary service. Capture prepared home programs,
        // then reject before the client's action can arm a move.
        std::array<std::promise<tr::Request>, 2> prepared;
        std::size_t next{};
        auto serve{ [&](const tr::Packet& packet) {
            const auto request{ tr::decode_request(packet) };
            tr::Reply reply{ .boot = 1, .session = 2 };
            reply.capabilities = hw;
            if (request && request->operation == tr::Operation::Prepare) {
                if (next < prepared.size()) {
                    prepared[next++].set_value(*request);
                }
                reply.error = tr::Error::Unsupported;
            }
            return tr::encode(reply);
        } };
        auto trajectory{ bus.service<^^icc::Services::io_trajectory>().serve(serve) };
        auto control{ bus.service<^^icc::Services::io_trajectory_control>().serve(serve) };
        auto server{ runtime::thread::create_jthread({ .name = "settings test IO", .stack_size = 65536U },
                                                     [&](const std::stop_token& stop) {
            while (!stop.stop_requested()) {
                trajectory.poll();
                control.poll();
                std::this_thread::sleep_for(1ms);
            }
        }) };
        const auto original{ robot.model() };
        const auto view{ robot.motionSettings() };
        auto tuning{ view->tuning };
        tuning.reference[2].timeout = 16_s;
        tuning.return_speed.z = .5_mm_s;
        const Robot::PreviewRequest preview_request{ .move = { .joints = { 1_deg, -61_deg, 15_mm } },
                                                     .start = { 0_deg, -60_deg, 15_mm } };
        const auto preview{ robot.preview(preview_request) };
        ASSERT_TRUE(preview);
        const auto first{ robot.home() };
        std::promise<std::expected<void, std::string>> completion;
        auto saved{ completion.get_future() };
        robot.saveMotionSettings(
          view->revision, tuning, [&](const auto& result) { completion.set_value(result); });
        auto worker{ runtime::thread::create_jthread({ .name = "settings planner", .stack_size = 65536U },
                                                     [&](const std::stop_token& stop) { robot.run(stop); }) };
        ASSERT_EQ(saved.wait_for(5s), std::future_status::ready);
        const auto success{ saved.get() };
        ASSERT_TRUE(success) << success.error();
        ASSERT_EQ(robot.job(*preview)->state, Robot::JobState::Rejected);
        EXPECT_EQ(robot.job(*preview)->error, tr::Error::Configuration);
        const auto second{ robot.home() };
        const ui::motion::RobotModel updated{ *robot.motionSettings()->mechanics, hw };
        std::array<tr::Request, 2> requests{};
        for (std::size_t i{}; i < requests.size(); ++i) {
            auto captured{ prepared[i].get_future() };
            ASSERT_EQ(captured.wait_for(5s), std::future_status::ready);
            requests[i] = captured.get();
        }
        EXPECT_EQ(requests[0].job, first);
        EXPECT_EQ(requests[0].configuration, original.fingerprint());
        EXPECT_EQ(requests[0].program.home[2].timeout, 90);
        EXPECT_EQ(requests[1].job, second);
        EXPECT_EQ(requests[1].configuration, updated.fingerprint());
        EXPECT_NE(requests[1].configuration, requests[0].configuration);
        EXPECT_EQ(requests[1].program.home[2].timeout, 16);
        EXPECT_DOUBLE_EQ(requests[1].program.limits[2].velocity, requests[0].program.limits[2].velocity / 2);
        EXPECT_EQ(client.wait(second, 5s).error, tr::Error::Unsupported);

        const auto ready_preview{ robot.preview(preview_request) };
        ASSERT_TRUE(ready_preview);
        const auto deadline{ std::chrono::steady_clock::now() + 5s };
        while (std::chrono::steady_clock::now() < deadline) {
            const auto state{ robot.job(*ready_preview)->state };
            if (state != Robot::JobState::Queued && state != Robot::JobState::Planning) {
                break;
            }
            std::this_thread::sleep_for(1ms);
        }
        ASSERT_EQ(robot.job(*ready_preview)->state, Robot::JobState::Preview)
          << tr::name(robot.job(*ready_preview)->error);
        std::promise<std::expected<void, std::string>> restored;
        auto restored_result{ restored.get_future() };
        robot.saveMotionSettings(robot.motionSettings()->revision, view->tuning, [&](const auto& result) {
            restored.set_value(result);
        });
        ASSERT_EQ(restored_result.wait_for(5s), std::future_status::ready);
        ASSERT_TRUE(restored_result.get());
        EXPECT_EQ(robot.job(*ready_preview)->state, Robot::JobState::Rejected);
        EXPECT_EQ(robot.job(*ready_preview)->error, tr::Error::Configuration);
    }

}
