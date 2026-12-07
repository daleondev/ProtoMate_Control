#include "common/motion/VisualGeometry.hpp"
#include "common/reports/Event.hpp"
#include "ui/gui/hmi/Keyboard.hpp"
#include "ui/gui/hmi/NumericField.hpp"
#include "ui/gui/hmi/Presenter.hpp"
#include "ui/gui/hmi/Viewport.hpp"
#include "ui/gui/scene3d/Renderer.hpp"
#include "ui/gui/scene3d/Robot.hpp"
#include <algorithm>
#include <gtest/gtest.h>
#include <numbers>
#include <vector>
using namespace ui::gui::hmi;

TEST(Viewport, DefaultCameraFramesTheCompleteExtendedAndReferencedArm)
{
    using namespace ui::gui::scene3d;
    auto scene = robot_scene();
    scene.ground_grid = false;
    std::vector<std::uint16_t> color(PIXELS), depth(PIXELS);
    for (const auto& joints :
         { std::array<double, 3>{}, std::array<double, 3>{ 0, -std::numbers::pi / 3, .015 } }) {
        auto pose = robot_snapshot(joints);
        pose.camera = Viewport::HOME_CAMERA;
        ASSERT_TRUE(render({ &scene, pose }, color, depth));
        unsigned left = WIDTH, right = 0, top = HEIGHT, bottom = 0;
        for (unsigned i = 0; i < PIXELS; ++i) {
            if (depth[i]) {
                left = std::min(left, i % WIDTH);
                right = std::max(right, i % WIDTH);
                top = std::min(top, i / WIDTH);
                bottom = std::max(bottom, i / WIDTH);
            }
        }
        EXPECT_GE(left, 20U);
        EXPECT_LT(right, WIDTH - 20);
        EXPECT_GE(top, 20U);
        EXPECT_LT(bottom, HEIGHT - 20);
        EXPECT_GT(right, left + 320);
        EXPECT_GT(bottom, top + 200);
    }
}
TEST(HmiNetwork, CredentialsAreBoundedAndErasedOnNavigation)
{
    Model model;
    Presenter presenter{ model };
    presenter.navigate(Page::Settings);
    presenter.act(SettingsNetwork, true);
    presenter.act(NetworkSSID, true);
    for (unsigned i{}; i < 40; ++i)
        presenter.key('s');
    EXPECT_EQ(std::strlen(model.network.editor.data()), 32U);
    presenter.key('\n');
    EXPECT_EQ(std::strlen(model.network.ssid.data()), 32U);
    EXPECT_EQ(model.network.editing, 0);
    presenter.act(NetworkPassword, true);
    for (unsigned i{}; i < 7; ++i)
        presenter.key('x');
    presenter.key('\n');
    EXPECT_EQ(model.network.editing, 2);
    presenter.key('y');
    presenter.key('\n');
    EXPECT_STREQ(model.network.password.data(), "xxxxxxxy");
    EXPECT_EQ(model.network.editing, 0);
    EXPECT_EQ(model.network.editor, (std::array<char, 64>{}));
    presenter.navigate(Page::Home);
    EXPECT_EQ(model.network.password, (std::array<char, 64>{}));
    EXPECT_EQ(model.network.ssid, (std::array<char, 33>{}));
}
TEST(HmiNetwork, CancelAndSettingsChangesErasePrivateText)
{
    Model model;
    Presenter presenter{ model };
    presenter.navigate(Page::Settings);
    presenter.act(SettingsNetwork, true);
    presenter.act(NetworkPassword, true);
    presenter.key('x');
    presenter.key('\x1b');
    EXPECT_EQ(model.network.editor, (std::array<char, 64>{}));
    EXPECT_EQ(model.network.editing, 0);
    presenter.act(NetworkPassword, true);
    presenter.key('q');
    presenter.act(SettingsGeneral, true);
    EXPECT_EQ(model.network.editor, (std::array<char, 64>{}));
    EXPECT_EQ(model.network.editing, 0);
}
TEST(HmiNetwork, PasswordDraftIsMaskedBoundedAndRestoredAfterCancel)
{
    Model model;
    Presenter presenter{ model };
    presenter.act(NetworkPassword, true);
    for (unsigned index{}; index < 70; ++index)
        presenter.key('x');
    ASSERT_EQ(std::strlen(model.network.editor.data()), 63U);
    EXPECT_STREQ(model.network.editorLabel(), "********");
    presenter.act(TextApply, true);
    presenter.act(NetworkPassword, true);
    presenter.act(TextDelete, true);
    presenter.key('!');
    presenter.act(TextCancel, true);
    EXPECT_EQ(model.network.editor, (std::array<char, 64>{}));
    presenter.act(NetworkPassword, true);
    EXPECT_EQ(std::string_view(model.network.editor.data()), std::string(63, 'x'));
    EXPECT_STREQ(model.network.editorLabel(), "********");
}

TEST(HmiNetwork, TouchGridCoversPrintableAsciiAndPlacesZAndYOnQwertzRows)
{
    Model model;
    Presenter presenter{ model };
    presenter.act(NetworkPassword, true);
    Keyboard keyboard;
    keyboard.setPosition(0, 0, 864, 242);
    std::array<bool, 95> seen{};
    for (const auto layer : { KeyboardLayer::Lower, KeyboardLayer::Upper, KeyboardLayer::Symbols }) {
        const bool symbols{ layer == KeyboardLayer::Symbols };
        const std::array<int, 4> lengths{ symbols ? std::array{ 10, 11, 11, 10 }
                                                  : std::array{ 10, 10, 9, 10 } };
        const int pitch{ (keyboard.getWidth() + 6) / (symbols ? 11 : 10) };
        if (symbols)
            presenter.act(TextSymbols, true);
        for (int row{}; row < 4; ++row) {
            const int left{ (keyboard.getWidth() - (lengths[row] * pitch - 6)) / 2 };
            const auto y{ static_cast<std::int16_t>(row * 62 + 28) };
            for (int col{}; col < lengths[row]; ++col) {
                if (layer == KeyboardLayer::Upper)
                    presenter.act(TextShift, true);
                keyboard.configure(presenter, model.network.layer, model.editor_revision);
                const auto x{ static_cast<std::int16_t>(left + col * pitch + pitch / 2) };
                keyboard.handleClickEvent({ touchgfx::ClickEvent::PRESSED, x, y });
                keyboard.handleClickEvent({ touchgfx::ClickEvent::RELEASED, x, y });
                const char key{ model.network.editor[0] };
                ASSERT_GE(key, ' ');
                ASSERT_LE(key, '~');
                seen[key - ' '] = true;
                if (!symbols && row == 1 && col == 5) {
                    EXPECT_EQ(key, layer == KeyboardLayer::Upper ? 'Z' : 'z');
                }
                if (!symbols && row == 3 && col == 0) {
                    EXPECT_EQ(key, layer == KeyboardLayer::Upper ? 'Y' : 'y');
                }
                if (!symbols) {
                    EXPECT_EQ(model.network.layer, KeyboardLayer::Lower);
                }
                presenter.act(TextDelete, true);
            }
        }
    }
    presenter.act(TextSpace, true);
    ASSERT_STREQ(model.network.editor.data(), " ");
    seen[0] = true;
    for (std::size_t i{}; i < seen.size(); ++i)
        EXPECT_TRUE(seen[i]) << char(' ' + i);
}

TEST(HmiNetwork, GridGapsDragCancelAndModalReplacementNeverCommitAKey)
{
    Model model;
    Presenter presenter{ model };
    presenter.act(NetworkSSID, true);
    Keyboard keyboard;
    keyboard.setPosition(0, 0, 864, 242);
    keyboard.configure(presenter, model.network.layer, model.editor_revision);
    using Event = touchgfx::ClickEvent;
    keyboard.handleClickEvent({ Event::PRESSED, 84, 70 });
    keyboard.handleClickEvent({ Event::RELEASED, 84, 70 });
    keyboard.handleClickEvent({ Event::PRESSED, 30, 70 });
    keyboard.handleDragEvent({ touchgfx::DragEvent::DRAGGED, 30, 70, 120, 70 });
    keyboard.handleDragEvent({ touchgfx::DragEvent::DRAGGED, 120, 70, 30, 70 });
    keyboard.handleClickEvent({ Event::RELEASED, 30, 70 });
    keyboard.handleClickEvent({ Event::PRESSED, 30, 70 });
    keyboard.handleClickEvent({ Event::CANCEL, 30, 70 });
    keyboard.handleClickEvent({ Event::RELEASED, 30, 70 });
    EXPECT_STREQ(model.network.editor.data(), "");
    keyboard.handleClickEvent({ Event::PRESSED, 30, 70 });
    presenter.act(TextCancel, true);
    presenter.act(NetworkPassword, true);
    keyboard.configure(presenter, model.network.layer, model.editor_revision);
    keyboard.handleClickEvent({ Event::RELEASED, 30, 70 });
    EXPECT_STREQ(model.network.editor.data(), "");
}
namespace
{
    class BackendFixture : public Backend
    {
      public:
        Command last{};
        unsigned submissions{}, releases{}, holds{};
        void read(Snapshot&) override {}
        Outcome submit(const Command& c) override
        {
            last = c;
            ++submissions;
            return { .job = 17, .accepted = true };
        }
        unsigned jobs(unsigned, std::span<Job>, bool, unsigned* total) override
        {
            if (total)
                *total = 0;
            return 0;
        }
        Outcome hold(const Command& c, ui::gui::hmi::layout::Bounds) override
        {
            last = c;
            ++holds;
            return { .job = 18, .accepted = true };
        }
        void input(const Input&) override {}
        void release() override { ++releases; }
    };
}
TEST(HmiReports, CutoffIsSavedOnlyOnApplyAndTracksExternalChanges)
{
    struct Reporting : BackendFixture
    {
        ReportStatus status{ .level = pnm::log::Level::Error, .utc_valid = true };
        std::optional<pnm::log::Level> requested{};
        std::optional<ReportStatus> reportStatus() const override { return status; }
        bool saveReportLevel(pnm::log::Level level) override
        {
            requested = level;
            return true;
        }
    } backend;
    Model model{};
    model.backend = &backend;
    Presenter presenter{ model };
    presenter.act(Settings, true);
    presenter.act(SettingsDiagnostics, true);
    presenter.act(DiagnosticReports, true);
    ASSERT_TRUE(model.reports);
    EXPECT_EQ(model.reports->level, pnm::log::Level::Error);
    presenter.act(ReportLevelWarn, true);
    EXPECT_FALSE(backend.requested);
    presenter.act(ReportLevelSave, true);
    EXPECT_EQ(backend.requested, pnm::log::Level::Warn);
    backend.status.level = pnm::log::Level::Warn;
    presenter.tick();
    EXPECT_FALSE(model.report_level_draft);
    backend.status.level = pnm::log::Level::Critical;
    presenter.tick();
    EXPECT_EQ(model.reports->level, pnm::log::Level::Critical);
}

TEST(HmiNetwork, RenameKeepsExistingKeyAndRevealClearsOnNavigation)
{
    struct Hotspot : BackendFixture
    {
        NetworkStatus networkStatus() const override
        {
            return { .wifi = true, .saved = true, .ssid = { 'A', 'P' } };
        }
        bool configured{};
        bool configureNetwork(std::string_view ssid, std::string_view password) override
        {
            configured = ssid == "AP2" && password.empty();
            return configured;
        }
        bool revealPassphrase(Passphrase& out) const override
        {
            std::ranges::copy(std::string_view{ "example-key" }, out.begin());
            return true;
        }
    } backend;
    Model model;
    model.backend = &backend;
    Presenter presenter{ model };
    presenter.act(Settings, true);
    presenter.act(SettingsNetwork, true);
    presenter.act(NetworkSSID, true);
    presenter.key('2');
    presenter.act(TextApply, true);
    presenter.act(HotspotSave, true);
    EXPECT_TRUE(backend.configured);
    presenter.act(HotspotReveal, true);
    EXPECT_STREQ(model.network.revealed.data(), "example-key");
    model.network.hide_at = {};
    presenter.tick();
    EXPECT_EQ(model.network.revealed, Passphrase{});
    presenter.act(HotspotReveal, true);
    presenter.act(SettingsGeneral, true);
    EXPECT_EQ(model.network.revealed, Passphrase{});
}
TEST(Hmi, KeypadEditingAndCancellationNeverSubmit)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    Presenter p{ m };
    p.act(Field0, true);
    p.act(Key0 + 1, true);
    p.act(KeySign, true);
    EXPECT_EQ(b.submissions, 0U);
    p.act(KeyCancel, true);
    EXPECT_DOUBLE_EQ(m.values[0], 0);
    EXPECT_FALSE(m.keypad);
    p.act(Field0, true);
    std::snprintf(m.number.data(), m.number.size(), "-2.5");
    p.act(KeyApply, true);
    EXPECT_DOUBLE_EQ(m.values[0], -2.5);
    EXPECT_EQ(b.submissions, 0U);
}
TEST(Hmi, RejectsInvalidNumericFactorsAndNonfiniteValues)
{
    Model m;
    Presenter p{ m };
    m.page = Page::Robot;
    p.act(Field0 + 10, true);
    for (const auto* invalid : { "nan", "inf", "2", "-1", "" }) {
        std::snprintf(m.number.data(), m.number.size(), "%s", invalid);
        p.act(KeyApply, true);
        EXPECT_TRUE(m.keypad);
        EXPECT_DOUBLE_EQ(m.values[10], .25);
    }
    std::snprintf(m.number.data(), m.number.size(), ".5");
    p.act(KeyApply, true);
    EXPECT_FALSE(m.keypad);
    EXPECT_DOUBLE_EQ(m.values[10], .5);
}
TEST(Hmi, HeldJogUsesTenPercentAndReleaseDoesNotWaitForAcceptance)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    m.page = Page::Axes;
    EXPECT_EQ(m.jog_mode, 2U);
    m.state.axes[0].max_speed = 40;
    Presenter p{ m };
    p.act(JogMinus, true);
    EXPECT_EQ(b.holds, 1U);
    EXPECT_DOUBLE_EQ(b.last.speed, -4);
    EXPECT_TRUE(b.last.continuous);
    p.act(JogMinus, false);
    EXPECT_EQ(b.releases, 1U);
    p.navigate(Page::Home);
    EXPECT_EQ(b.releases, 2U);
}
TEST(Hmi, RawAbortingReplacementNeedsConfirmation)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    m.page = Page::Motors;
    m.state.axes[0].owner = 8;
    Presenter p{ m };
    p.act(Execute, true);
    EXPECT_TRUE(m.confirmation);
    EXPECT_EQ(b.submissions, 0U);
    p.act(Confirm, true);
    EXPECT_EQ(b.submissions, 1U);
    EXPECT_TRUE(b.last.confirmed);
}
TEST(Hmi, CartesianHoldSubmitsDirectionIndependentOfStepSize)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    m.page = Page::Cartesian;
    Presenter p{ m };
    p.act(StepLarge, true);
    p.act(YMinus, true);
    EXPECT_EQ(b.last.kind, Kind::PointJog);
    EXPECT_DOUBLE_EQ(b.last.position[1], -1);
    EXPECT_DOUBLE_EQ(b.last.position[0], 0);
    EXPECT_TRUE(b.last.continuous);
    EXPECT_DOUBLE_EQ(b.last.speed, .25);
    EXPECT_EQ(b.holds, 1U);
    EXPECT_EQ(b.submissions, 0U);
    p.act(YMinus, false);
    EXPECT_EQ(b.releases, 1U);
}
TEST(Hmi, ProgramsAndPresetsGenerateNoCommands)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    Presenter p{ m };
    p.navigate(Page::Programs);
    p.navigate(Page::Presets);
    EXPECT_EQ(b.submissions, 0U);
}
TEST(VisualRegistration, PreservesCadLocalOrigins)
{
    const auto a = ::motion::visual::relative(0, .3), b = ::motion::visual::relative(1, -.2),
               c = ::motion::visual::relative(2, .04);
    EXPECT_DOUBLE_EQ(a.translation[2], .052);
    EXPECT_DOUBLE_EQ(a.yaw, .3);
    EXPECT_NEAR(b.translation[2], .3179, 1e-12);
    EXPECT_NEAR(c.translation[0], .3584, 1e-12);
    EXPECT_NEAR(
      a.translation[2] + b.translation[2] + c.translation[2] + ::motion::visual::TOOL_Z, .0689, 1e-12);
}
TEST(Hmi, PreviewSelectionNeverSubmitsAndLineNeverExecutes)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    Presenter p{ m };
    p.navigate(Page::Preview);
    p.act(PreviewLine, true);
    EXPECT_EQ(b.submissions, 0U);
    EXPECT_EQ(m.coordinates, 2U);
    p.act(RunPreview, true);
    EXPECT_EQ(b.last.kind, Kind::PreviewLine);
    EXPECT_EQ(b.submissions, 1U);
    p.act(PreviewPoint, true);
    EXPECT_EQ(b.submissions, 1U);
    p.act(RunPreview, true);
    EXPECT_EQ(b.last.kind, Kind::PreviewPoint);
}
TEST(Hmi, RobotUnitsFactorsAndRawBufferAreExplicit)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    Presenter p{ m };
    p.navigate(Page::Robot);
    m.values[0] = 30;
    m.values[1] = -45;
    m.values[2] = 12;
    p.act(Execute, true);
    EXPECT_EQ(b.last.kind, Kind::JointRelative);
    EXPECT_DOUBLE_EQ(b.last.position[1], -45);
    EXPECT_DOUBLE_EQ(b.last.speed, .25);
    EXPECT_DOUBLE_EQ(b.last.acceleration, 1);
    p.act(PreviewPoint, true);
    p.act(Absolute, true);
    p.act(Execute, true);
    EXPECT_EQ(b.last.kind, Kind::PointAbsolute);
    p.navigate(Page::Motors);
    m.buffer = 4;
    p.act(Execute, true);
    EXPECT_EQ(b.last.buffer, 4U);
    EXPECT_EQ(b.last.kind, Kind::MotorAbsolute);
}
TEST(Hmi, MotorMetadataRemainsInMotorOrderWithPermutedAxes)
{
    Snapshot s;
    s.joint_for_motor = { 2, 0, 1 };
    s.axes[2].owner = 99;
    s.axes[0].owner = 7;
    EXPECT_EQ(s.motor(0).owner, 99U);
    EXPECT_EQ(s.motor(1).owner, 7U);
}

TEST(Hmi, SupportedControlsUseTheSharedBackendOperations)
{
    struct Case
    {
        Page page;
        Action action;
        Kind kind;
    };
    constexpr Case cases[]{ { Page::Home, Initialize, Kind::Initialize },
                            { Page::Home, Enable, Kind::Enable },
                            { Page::Home, Disable, Kind::Disable },
                            { Page::Home, Reference, Kind::RobotHome },
                            { Page::Axes, Reference, Kind::AxisHome },
                            { Page::Axes, AxisStop, Kind::AxisStop },
                            { Page::Motors, Reference, Kind::MotorHome },
                            { Page::Motors, Abort, Kind::MotorAbort },
                            { Page::Motors, ActiveSpeed, Kind::MotorSpeed },
                            { Page::Motors, ApplyDefaults, Kind::MotorDefaults },
                            { Page::Settings, MemoryUI, Kind::MemoryUI },
                            { Page::Settings, MemoryIO, Kind::MemoryIO },
                            { Page::Settings, MemoryUIStack, Kind::MemoryUIStack },
                            { Page::Settings, MemoryIOStack, Kind::MemoryIOStack } };
    for (const auto& c : cases) {
        Model m;
        BackendFixture b;
        m.backend = &b;
        m.page = c.page;
        m.axis = 2;
        Presenter p{ m };
        p.act(c.action, true);
        EXPECT_EQ(b.submissions, 1U);
        EXPECT_EQ(b.last.kind, c.kind);
        EXPECT_EQ(b.last.axis, 2U);
    }
}

TEST(Hmi, StopRemainsAvailableDuringKeypadConfirmationAndEmptyPages)
{
    for (const auto page :
         { Page::Home, Page::Axes, Page::Robot, Page::Motors, Page::Programs, Page::Presets }) {
        Model m;
        BackendFixture b;
        m.backend = &b;
        m.page = page;
        m.keypad = true;
        m.confirmation = true;
        Presenter p{ m };
        p.act(GlobalStop, true);
        EXPECT_EQ(b.last.kind, Kind::Stop);
        EXPECT_EQ(b.submissions, 1U);
        EXPECT_EQ(b.releases, 1U);
    }
}

TEST(Hmi, AllCartesianStepDirectionsAndJobCancellationHaveExplicitIdentity)
{
    for (unsigned i = 0; i < 6; ++i) {
        Model m;
        BackendFixture b;
        m.backend = &b;
        m.page = Page::Cartesian;
        Presenter p{ m };
        p.act(StepSmall, true);
        p.act(StepMode, true);
        p.act(XMinus + i, true);
        EXPECT_EQ(b.last.kind, Kind::PointRelative);
        for (unsigned axis = 0; axis < 3; ++axis) {
            EXPECT_DOUBLE_EQ(b.last.position[axis], axis == i / 2 ? (i % 2 ? .1 : -.1) : 0);
        }
    }
    Model m;
    BackendFixture b;
    m.backend = &b;
    m.page = Page::Jobs;
    m.state.connected = m.state.fresh = true;
    m.job_count = 2;
    m.jobs[1].id = 123;
    Presenter p{ m };
    p.act(Cancel1, true);
    EXPECT_EQ(b.last.kind, Kind::Cancel);
    EXPECT_EQ(b.last.job, 123U);
    m.previews = true;
    p.act(Cancel1, true);
    EXPECT_EQ(b.last.kind, Kind::CancelPreview);
    EXPECT_EQ(b.last.job, 123U);
    m.jobs[1].terminal = true;
    p.act(Cancel1, true);
    m.jobs[1].terminal = false;
    m.state.fresh = false;
    p.act(Cancel1, true);
    EXPECT_EQ(b.submissions, 2U);
}

#include "ui/gui/hmi/Gestures.hpp"
TEST(Gestures, PinchIsRelativeBoundedAndRequiresRelease)
{
    Gestures g;
    hal::device::TouchReport r{};
    r.points[0] = { true, 300, 250 };
    EXPECT_FALSE(g.update(r, true, true).captured);
    r.points[1] = { true, 400, 250 };
    auto v = g.update(r, true, true);
    EXPECT_TRUE(v.captured);
    EXPECT_EQ(v.scale, 1);
    r.points[1].x = 500;
    v = g.update(r, true, true);
    EXPECT_NEAR(v.scale, .5f, 1e-6);
    r.points[1].active = false;
    EXPECT_TRUE(g.update(r, true, true).captured);
    EXPECT_TRUE(g.update(r, true, true).captured);
    r.points[0].active = false;
    EXPECT_FALSE(g.update(r, true, true).captured);
    r.points[0].active = true;
    EXPECT_FALSE(g.update(r, true, true).captured);
}
TEST(Gestures, ContactBegunOutsideCannotBecomeAPinch)
{
    Gestures g;
    hal::device::TouchReport r{};
    r.points[0] = { true, 40, 200 };
    g.update(r, true, true);
    r.points[0].x = 300;
    r.points[1] = { true, 400, 200 };
    EXPECT_TRUE(g.update(r, true, true).captured);
    r.points[1].x = 500;
    EXPECT_EQ(g.update(r, true, true).scale, 1);
}
TEST(Gestures, NearZeroJitterAndSlotReorderingDoNotJump)
{
    Gestures g;
    hal::device::TouchReport r{};
    r.points[0] = { true, 300, 250 };
    r.points[1] = { true, 301, 250 };
    EXPECT_EQ(g.update(r, true, true).scale, 1);
    r.points[1].x = 400;
    EXPECT_EQ(g.update(r, true, true).scale, 1);
    r.points[1].x = 401;
    EXPECT_EQ(g.update(r, true, true).scale, 1);
    std::swap(r.points[0], r.points[1]);
    EXPECT_EQ(g.update(r, true, true).scale, 1);
    r.cancelled = true;
    EXPECT_TRUE(g.update(r, true, true).captured);
}
TEST(Gestures, WheelOnlyZoomsVisibleViewportAndHonorsFocus)
{
    Gestures g;
    hal::device::TouchReport r{};
    r.pointer_x = 300;
    r.pointer_y = 300;
    r.wheel = .5f;
    EXPECT_NEAR(g.update(r, true, true).scale, std::exp(-.06f), 1e-6);
    r.wheel = -1;
    EXPECT_GT(g.update(r, true, true).scale, 1);
    r.pointer_x = 800;
    EXPECT_EQ(g.update(r, true, true).scale, 1);
    r.pointer_x = 300;
    EXPECT_EQ(g.update(r, false, true).scale, 1);
    EXPECT_EQ(g.update(r, true, false).scale, 1);
}
TEST(Hmi, ChangingModesAndTabsCancelsHeldInput)
{
    for (Action action : { AxisJogPage,
                           AxisPosition,
                           AxisDynamics,
                           StepMode,
                           Timed,
                           Continuous,
                           Axis1,
                           Axis2,
                           Axis3,
                           More,
                           Advanced }) {
        Model m;
        BackendFixture backend;
        m.backend = &backend;
        Presenter p{ m };
        m.page = Page::Axes;
        p.act(action, true);
        EXPECT_EQ(backend.submissions, 0U);
        EXPECT_GT(backend.releases, 0U);
    }
}

#include "ui/gui/hmi/Annotations.hpp"
TEST(Gestures, OverlayControlsNeverStartPinchOrWheelZoom)
{
    ui::gui::hmi::Gestures gesture;
    hal::device::TouchReport report{};
    const ui::gui::hmi::Gestures::Exclusion overlay{ 200, 200, 100, 56 };
    report.pointer_x = 220;
    report.pointer_y = 220;
    report.wheel = 1;
    EXPECT_EQ(gesture.update(report, true, true, { &overlay, 1 }).scale, 1);
    report.points[0] = { .active = true, .x = 220, .y = 220 };
    report.points[1] = { .active = true, .x = 350, .y = 220 };
    EXPECT_TRUE(gesture.update(report, true, true, { &overlay, 1 }).captured);
    report.points[1].x = 450;
    EXPECT_EQ(gesture.update(report, true, true, { &overlay, 1 }).scale, 1);
}
TEST(Annotations, CrowdedAnchorsStayInsideAndDoNotOverlap)
{
    using namespace ui::gui;
    for (int x : { 0, 320, 639 }) {
        for (int y : { 0, 200, 399 }) {
            std::array<scene3d::ProjectedAnchor, 3> anchors{};
            for (auto& a : anchors) {
                a = { int16_t(x), int16_t(y), 12.5f, true };
            }
            const auto boxes = hmi::layout_badges(anchors);
            for (unsigned i = 0; i < 3; ++i) {
                ASSERT_TRUE(anchors[i].visible);
                EXPECT_GE(boxes[i].x, 0);
                EXPECT_GE(boxes[i].y, 56); // below the scene's top controls
                EXPECT_LE(boxes[i].right(), 640);
                EXPECT_LE(boxes[i].bottom(), 356); // above Reset View
                for (unsigned j = 0; j < i; ++j) {
                    EXPECT_FALSE(boxes[i].intersect(boxes[j]));
                }
            }
        }
    }
}
#include "ui/gui/util/WheelQueue.hpp"
TEST(Gestures, WheelQueueKeepsCoordinatesAndConsumesEachDeltaOnce)
{
    ui::gui::util::WheelQueue q;
    using namespace std::chrono_literals;
    const auto now = ui::gui::util::WheelQueue::Clock::now();
    hal::device::TouchReport r{};
    r.wheel = .25;
    r.pointer_x = 900;
    r.pointer_y = 300;
    ASSERT_TRUE(q.push(r, now));
    r.pointer_x = 400;
    r.wheel = -.5;
    ASSERT_TRUE(q.push(r, now));
    q.consume(r, now + 1ms);
    EXPECT_EQ(r.pointer_x, 900);
    EXPECT_EQ(r.wheel, .25);
    q.consume(r, now + 2ms);
    EXPECT_EQ(r.pointer_x, 400);
    EXPECT_EQ(r.wheel, -.5);
    q.consume(r, now + 3ms);
    EXPECT_EQ(r.wheel, 0);
    r.wheel = 1;
    ASSERT_TRUE(q.push(r, now));
    q.consume(r, now + 101ms);
    EXPECT_EQ(r.wheel, 0);
    r.wheel = 1;
    for (unsigned i = 0; i < 8; ++i) {
        ASSERT_TRUE(q.push(r, now));
    }
    EXPECT_FALSE(q.push(r, now));
    EXPECT_EQ(q.dropped(), 1);
    q.consume(r, now);
    EXPECT_EQ(r.wheel, 0);
    r.wheel = 1;
    ASSERT_TRUE(q.push(r, now));
    r.cancelled = true;
    ASSERT_TRUE(q.push(r, now));
    q.consume(r, now);
    EXPECT_EQ(r.wheel, 0);
}

TEST(Hmi, CartesianTimedJogUsesDurationAndFactorsWithoutInputSupervision)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    Presenter p{ m };
    p.navigate(Page::Cartesian);
    p.act(Timed, true);
    p.act(StepLarge, true);
    m.values[8] = 2.5;
    m.values[10] = .2;
    m.values[4] = .5;
    p.act(ZPlus, true);
    EXPECT_EQ(b.last.kind, Kind::PointJog);
    EXPECT_DOUBLE_EQ(b.last.position[2], 1);
    EXPECT_DOUBLE_EQ(b.last.duration, 2.5);
    EXPECT_DOUBLE_EQ(b.last.speed, .2);
    EXPECT_DOUBLE_EQ(b.last.acceleration, .5);
    EXPECT_DOUBLE_EQ(b.last.deceleration, 1);
    EXPECT_FALSE(b.last.continuous);
    EXPECT_EQ(b.holds, 0U);
    EXPECT_EQ(b.submissions, 1U);
    EXPECT_EQ(m.jog_mode, 2U);
    p.act(StepSmall, true);
    EXPECT_DOUBLE_EQ(m.cartesianStep(), .1);
    EXPECT_DOUBLE_EQ(m.axisStep(), 1);
}
TEST(Hmi, CartesianMoveToUsesPointCoordinatesAndSettings)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    Presenter p{ m };
    p.navigate(Page::Cartesian);
    p.act(CartesianDynamics, true);
    EXPECT_EQ(m.cartesian_tab, 2U);
    p.act(Field0 + 4, true);
    std::snprintf(m.number.data(), m.number.size(), "2");
    p.act(KeyApply, true);
    EXPECT_TRUE(m.keypad);
    p.act(KeyCancel, true);
    p.act(CartesianPosition, true);
    EXPECT_EQ(m.cartesian_tab, 1U);
    m.values[0] = -25;
    m.values[1] = 200;
    m.values[2] = 15;
    m.values[5] = .6;
    m.values[7] = 20;
    p.act(Absolute, true);
    p.act(Execute, true);
    EXPECT_EQ(b.last.kind, Kind::PointAbsolute);
    EXPECT_EQ(b.last.position, (std::array<double, 3>{ -25, 200, 15 }));
    EXPECT_DOUBLE_EQ(b.last.speed, .25);
    EXPECT_DOUBLE_EQ(b.last.deceleration, .6);
    EXPECT_DOUBLE_EQ(b.last.timeout, 20);
    p.act(Relative, true);
    p.act(Execute, true);
    EXPECT_EQ(b.last.kind, Kind::PointRelative);
    p.act(CartesianJogPage, true);
    EXPECT_EQ(m.cartesian_tab, 0U);
    EXPECT_GE(b.releases, 4U);
}

TEST(Hmi, NumericEditorStartsEmptyAndCancelPreservesTheForm)
{
    Model m;
    Presenter p{ m };
    m.values[0] = 42.5;
    p.act(Field0, true);
    EXPECT_STREQ(m.number.data(), "");
    const auto session = m.editor_revision;
    p.key('1');
    p.key('2');
    p.key('\x1b');
    EXPECT_FALSE(m.keypad);
    EXPECT_DOUBLE_EQ(m.values[0], 42.5);
    p.act(Field0, true);
    EXPECT_NE(m.editor_revision, session);
    EXPECT_STREQ(m.number.data(), "");
    p.key('\n');
    EXPECT_TRUE(m.keypad);
    EXPECT_DOUBLE_EQ(m.values[0], 42.5);
}
TEST(Hmi, KeyboardUsesTheSameRulesAndNeverSubmitsMotion)
{
    Model m;
    BackendFixture b;
    m.backend = &b;
    Presenter p{ m };
    m.page = Page::Robot;
    p.act(Field0 + 10, true);
    p.key('-');
    p.key('0');
    p.key(',');
    p.key('2');
    p.key('5');
    EXPECT_STREQ(m.number.data(), "0.25");
    p.key('\b');
    p.key('3');
    p.key('\n');
    EXPECT_FALSE(m.keypad);
    EXPECT_DOUBLE_EQ(m.values[10], .23);
    p.key('9');
    p.key('\n'); // closed modal ignores further input
    EXPECT_DOUBLE_EQ(m.values[10], .23);
    EXPECT_EQ(b.submissions, 0U);
    p.act(Field0, true);
    for (char k : std::string_view{ "-12.5" }) {
        p.key(k);
    }
    p.key('-'); // minus sets sign, it does not toggle a typed negative back to positive
    EXPECT_STREQ(m.number.data(), "-12.5");
    p.key('\x7f');
    EXPECT_STREQ(m.number.data(), "");
    for (char k : std::string_view{ "-2.5" }) {
        p.key(k);
    }
    p.key('\n');
    EXPECT_DOUBLE_EQ(m.values[0], -2.5);
}
TEST(Hmi, FieldValidationChecksNumericSyntaxLimitsAndDefaults)
{
    Model m;
    m.page = Page::Axes;
    m.state.connected = m.state.configured = m.state.fresh = true;
    m.state.axes[0] = {
        .commanded = 20, .minimum = -100, .maximum = 100, .max_speed = 30, .referenced = true
    };
    m.field = 0;
    auto r = NumericField::forModel(m);
    EXPECT_TRUE(r.parse("80."));
    EXPECT_FALSE(r.parse("80.01"));
    EXPECT_TRUE(r.parse("-120"));
    EXPECT_FALSE(r.parse("-120.01"));
    m.state.axes[0].referenced = false;
    m.state.axes[0].commanded = -145;
    r = NumericField::forModel(m);
    EXPECT_TRUE(r.parse("-4"));
    EXPECT_TRUE(r.parse("4"));
    m.state.axes[0].referenced = true;
    m.state.axes[0].commanded = 20;
    m.absolute = true;
    r = NumericField::forModel(m);
    EXPECT_TRUE(r.parse("100"));
    EXPECT_FALSE(r.parse("101"));
    for (const auto* text : { "", "-", ".", "-.", "+1", "nan", "inf", "0x10", "1e2", " 1", "1.2.3" }) {
        EXPECT_FALSE(r.parse(text)) << text;
    }
    m.page = Page::Preview;
    m.absolute = false; // previews are destinations regardless of the move-page selection
    r = NumericField::forModel(m);
    EXPECT_TRUE(r.parse("100"));
    EXPECT_FALSE(r.parse("-101"));
    m.page = Page::Axes;
    m.field = 3;
    r = NumericField::forModel(m);
    EXPECT_TRUE(r.parse("0"));
    EXPECT_TRUE(r.parse("30"));
    EXPECT_FALSE(r.parse("31"));
    EXPECT_FALSE(r.parse("-1"));
    EXPECT_FALSE(r.parse("-0"));
    for (unsigned f : { 4U, 5U, 6U }) {
        m.field = f;
        r = NumericField::forModel(m);
        EXPECT_TRUE(r.parse("0"));
        EXPECT_FALSE(r.parse("-1"));
        m.page = Page::Robot;
        r = NumericField::forModel(m);
        EXPECT_TRUE(r.parse("1"));
        EXPECT_FALSE(r.parse("1.01"));
        m.page = Page::Axes;
    }
    m.field = 8;
    r = NumericField::forModel(m);
    EXPECT_FALSE(r.parse("0"));
    EXPECT_TRUE(r.parse(".1"));
    EXPECT_FALSE(r.parse("1000001"));
    m.field = 11;
    r = NumericField::forModel(m);
    EXPECT_TRUE(r.parse("0"));
    EXPECT_TRUE(r.parse("100"));
    EXPECT_FALSE(r.parse("100.01"));
    m.page = Page::Motors;
    m.motor_tab = 1;
    m.values[3] = 10;
    m.values[9] = .5;
    m.field = 3;
    r = NumericField::forModel(m);
    EXPECT_FALSE(r.parse("0"));
    EXPECT_FALSE(r.parse("-1"));
    EXPECT_FALSE(r.parse(".5"));
    EXPECT_TRUE(r.parse("1"));
    m.field = 9;
    r = NumericField::forModel(m);
    EXPECT_FALSE(r.parse("0"));
    EXPECT_FALSE(r.parse("10"));
    EXPECT_TRUE(r.parse(".5"));
    m.field = 7;
    r = NumericField::forModel(m);
    EXPECT_FALSE(r.parse("0"));
    EXPECT_TRUE(r.parse("10"));
    m.motor_tab = 2;
    for (unsigned f : { 4U, 5U }) {
        m.field = f;
        r = NumericField::forModel(m);
        EXPECT_FALSE(r.parse("0"));
        EXPECT_TRUE(r.parse("1"));
    }
}
TEST(Hmi, MessageSeverityAndInfoFilterSurviveRingWrap)
{
    Model m;
    Presenter p{ m };
    for (unsigned i = 0; i < 10; ++i) {
        char text[32];
        std::snprintf(text, sizeof(text), "Info %u", i);
        m.report(text);
    }
    m.report("Busy", Severity::Warning);
    m.report("Fault", Severity::Error);
    m.report("Ready");
    EXPECT_EQ(m.visibleMessage(0)->severity, Severity::Info);
    p.act(ToggleInfo, true);
    ASSERT_NE(m.visibleMessage(0), nullptr);
    EXPECT_STREQ(m.visibleMessage(0)->text.data(), "Fault");
    EXPECT_EQ(m.visibleMessage(0)->severity, Severity::Error);
    EXPECT_STREQ(m.visibleMessage(1)->text.data(), "Busy");
    EXPECT_EQ(m.visibleMessage(2), nullptr);
    p.navigate(Page::Home);
    p.navigate(Page::Alarms);
    EXPECT_FALSE(m.show_info);
    p.act(ToggleInfo, true);
    EXPECT_STREQ(m.visibleMessage(0)->text.data(), "Ready");
    EXPECT_NE(m.visibleMessage(7), nullptr);
    EXPECT_EQ(m.visibleMessage(8), nullptr);
    m.state.failed = true;
    p.act(Acknowledge, true);
    EXPECT_TRUE(m.state.failed);
    EXPECT_EQ(m.message_count, 0U);
    EXPECT_EQ(m.visibleMessage(0), nullptr);
}

TEST(Hmi, PagedMessagesAndAcknowledgementRespectTheFilter)
{
    Model model;
    Presenter presenter{ model };
    for (unsigned i{}; i < MESSAGE_HISTORY_CAPACITY; ++i) {
        Text<text_capacity::SHORT> message{};
        format(message, "Event {}", i);
        model.report(message.data(), i % 2 ? Severity::Info : Severity::Warning);
    }
    presenter.act(MessagesNext, true);
    EXPECT_STREQ(model.visibleMessage(model.message_offset)->text.data(), "Event 3");
    presenter.act(Message0, true);
    ASSERT_LT(model.message_detail, MESSAGE_HISTORY_CAPACITY);
    EXPECT_STREQ(model.messages[model.message_detail].text.data(), "Event 3");
    model.report("New event");
    EXPECT_STREQ(model.messages[model.message_detail].text.data(), "Event 3");
    presenter.act(CloseMessage, true);
    presenter.act(ToggleInfo, true);
    EXPECT_EQ(model.message_offset, 0U);
    presenter.act(MessagesNext, true);
    EXPECT_EQ(model.message_offset, 0U);
    EXPECT_STREQ(model.visibleMessage(2)->text.data(), "Event 2");
    presenter.act(ConditionDetail, true);
    EXPECT_EQ(model.message_detail, CURRENT_CONDITION);
    presenter.act(CloseMessage, true);
    presenter.act(Acknowledge, true);
    EXPECT_EQ(model.visibleMessage(0), nullptr);
    EXPECT_STREQ(model.notice.data(), "Messages acknowledged");
}

TEST(Hmi, JobHistoryOnlyPagesToExistingRecords)
{
    struct Histories : BackendFixture
    {
        unsigned executions{ JOBS_PER_PAGE }, previews{ JOBS_PER_PAGE + 1 };
        unsigned jobs(unsigned offset, std::span<Job> rows, bool preview, unsigned* available) override
        {
            unsigned count{};
            const auto total{ preview ? previews : executions };
            if (available)
                *available = total;
            for (unsigned i{ offset }; i < total && count < rows.size(); ++i)
                rows[count++].id = total - i;
            return count;
        }
    } backend;
    Model model;
    model.backend = &backend;
    Presenter presenter{ model };
    presenter.navigate(Page::Jobs);
    presenter.tick();
    EXPECT_FALSE(model.job_has_next);
    presenter.act(NextJobs, true);
    EXPECT_EQ(model.job_offset, 0U);
    presenter.act(TogglePreviews, true);
    EXPECT_EQ(model.job_count, 0U);
    presenter.tick();
    EXPECT_TRUE(model.job_has_next);
    presenter.act(NextJobs, true);
    presenter.tick();
    EXPECT_EQ(model.job_offset, JOBS_PER_PAGE);
    EXPECT_EQ(model.job_count, 1U);
    EXPECT_FALSE(model.job_has_next);
    backend.previews = 2;
    presenter.tick();
    EXPECT_EQ(model.job_offset, 0U);
    EXPECT_EQ(model.job_count, 2U);
}

TEST(Hmi, DiagnosticPagingUsesMatchingSnapshotTotalsAndGraphicsStayLive)
{
    struct Diagnostics : BackendFixture
    {
        void diagnostics(unsigned, DiagnosticPage& page) override
        {
            page.available = true;
            page.total = DIAGNOSTIC_ROWS + 1;
            page.stacks = true;
        }
    } backend;
    Model model;
    model.backend = &backend;
    Presenter presenter{ model };
    presenter.act(DiagnosticNext, true);
    EXPECT_EQ(model.diagnostic_offset, 0U);
    presenter.act(DiagnosticStacks, true);
    presenter.act(DiagnosticNext, true);
    presenter.act(DiagnosticNext, true);
    EXPECT_EQ(model.diagnostic_offset, DIAGNOSTIC_ROWS);
    presenter.act(ThreadNames, true);
    EXPECT_TRUE(model.thread_names);
    EXPECT_EQ(model.diagnostic_offset, DIAGNOSTIC_ROWS);
    presenter.act(DiagnosticGraphics, true);
    presenter.act(DiagnosticNext, true);
    presenter.act(DiagnosticRefresh, true);
    presenter.act(DiagnosticIO, true);
    EXPECT_FALSE(model.diagnostic_io);
    EXPECT_EQ(model.diagnostic_offset, DIAGNOSTIC_ROWS);
    EXPECT_EQ(backend.submissions, 1U);
}

TEST(HmiText, BoundedFormattingTerminatesAndPreservesNumericPresentation)
{
    std::array<char, 64> text{};
    ui::gui::hmi::format(text, "{:.1f} ° / {:.2f} mm / {}", -12.25, 0.125, 18446744073709551615ULL);
    EXPECT_STREQ(text.data(), "-12.2 ° / 0.12 mm / 18446744073709551615");
    std::array<char, 4> small{};
    ui::gui::hmi::format(small, "{}", "abcdef");
    EXPECT_STREQ(small.data(), "abc");
    std::array<char, 1> terminator{ 'x' };
    ui::gui::hmi::format(terminator, "{}", 42);
    EXPECT_EQ(terminator[0], '\0');
    ui::gui::hmi::format(std::span<char>{}, "{}", 42);
}

namespace
{
    class MotionBackendFixture : public BackendFixture
    {
      public:
        MotionSettings settings{};
        MotionValues saved{};
        std::uint64_t saved_revision{};
        Outcome result{ .operation = 7, .accepted = true };
        MotionBackendFixture()
        {
            settings.available = true;
            settings.revision = 8;
            settings.joint_for_motor = { 2, 0, 1 };
            settings.values.reference = { ReferenceValues{ 20, 1, 15 },
                                          ReferenceValues{ 30, 2, 25 },
                                          ReferenceValues{ 60, 3, 35 } };
            settings.values.return_speed = { 4, 5, 2 };
            settings.values.feed_mm_s = 20;
            settings.max_seek_rpm = { 30, 45, 80 };
            settings.max_return_speed = { 20, 30, 5 };
            settings.max_rotary_step_deg = 120;
            settings.max_linear_step_mm = 60;
            settings.max_feed_mm_s = 30;
        }
        void readMotionSettings(MotionSettings& out) const override { out = settings; }
        Outcome saveMotionSettings(std::uint64_t revision, const MotionValues& values) override
        {
            saved_revision = revision;
            saved = values;
            return result;
        }
        std::optional<Outcome> motionSaveOutcome(std::uint64_t id) const override
        {
            EXPECT_EQ(id, result.operation);
            return result;
        }
    };
    void set_field(Presenter& presenter, Action field, std::string_view value)
    {
        presenter.act(field, true);
        for (const char digit : value) {
            presenter.key(digit);
        }
        presenter.key('\n');
    }
}

TEST(HmiConfiguration, EditsMultipleAxesAndTabsAndRetainsDraftAfterFailedSave)
{
    Model model;
    MotionBackendFixture backend;
    model.backend = &backend;
    Presenter presenter{ model };
    presenter.act(OpenMotionConfiguration, true);
    presenter.act(MotionElbow, true);
    set_field(presenter, Field0, "35");
    presenter.act(MotionZ, true);
    set_field(presenter, Field1, "4");
    presenter.act(MotionReturn, true);
    set_field(presenter, Field2, "3");
    presenter.act(MotionJog, true);
    set_field(presenter, Field0, "21");
    set_field(presenter, Field4, "0.2");
    presenter.act(MotionSave, true);
    EXPECT_EQ(backend.saved_revision, backend.settings.revision);
    EXPECT_EQ(backend.saved.reference[1].seek_rpm, 35);
    EXPECT_EQ(backend.saved.reference[2].latch_rpm, 4);
    EXPECT_EQ(backend.saved.return_speed[2], 3);
    EXPECT_EQ(backend.saved.feed_mm_s, 21);
    EXPECT_EQ(backend.saved.linear_steps_mm[0], .2);
    EXPECT_EQ(backend.submissions, 0U);
    EXPECT_TRUE(model.motion->operation);
    presenter.act(GlobalStop, true);
    EXPECT_EQ(backend.last.kind, Kind::Stop);
    backend.result.phase = Outcome::Phase::Rejected;
    backend.result.accepted = false;
    format(backend.result.message, "Flash write failed");
    presenter.tick();
    EXPECT_STREQ(model.motion->error.data(), "Flash write failed");
    EXPECT_EQ(model.motion->draft, backend.saved);
    EXPECT_FALSE(model.motion->operation);

    presenter.act(MotionBack, true);
    ASSERT_TRUE(model.discard_destination);
    presenter.act(Reject, true);
    EXPECT_EQ(model.page, Page::MotionConfiguration);
    presenter.act(MotionBack, true);
    presenter.act(Confirm, true);
    EXPECT_EQ(model.page, Page::Settings);
    EXPECT_FALSE(model.motion->dirty());
}

TEST(HmiConfiguration, FieldRangesAndActiveJogPresetsUseDisplayedUnits)
{
    Model model;
    MotionBackendFixture backend;
    model.backend = &backend;
    Presenter presenter{ model };
    presenter.act(OpenMotionConfiguration, true);
    set_field(presenter, Field0, "31");
    EXPECT_TRUE(model.keypad);
    EXPECT_FALSE(model.motion->dirty());
    presenter.act(KeyCancel, true);
    presenter.act(MotionJog, true);
    set_field(presenter, Field1, ".2");
    set_field(presenter, Field4, ".4");
    presenter.act(MotionSave, true);
    backend.settings.revision++;
    backend.settings.values = backend.saved;
    backend.result.phase = Outcome::Phase::Completed;
    presenter.tick();
    EXPECT_FALSE(model.motion->dirty());

    presenter.navigate(Page::Axes);
    presenter.act(StepSmall, true);
    presenter.act(Plus, true);
    EXPECT_EQ(backend.last.position[0], .2);
    presenter.act(Axis3, true);
    presenter.act(Minus, true);
    EXPECT_EQ(backend.last.position[0], -.4);
    presenter.navigate(Page::Cartesian);
    presenter.act(StepMode, true);
    presenter.act(StepSmall, true);
    presenter.act(YPlus, true);
    EXPECT_EQ(backend.last.position[1], .4);
}

TEST(HmiConfiguration, RawReferenceUsesMappedJointAndPreservesExplicitOverride)
{
    Model model;
    MotionBackendFixture backend;
    model.backend = &backend;
    Presenter presenter{ model };
    presenter.tick();
    presenter.navigate(Page::Motors);
    presenter.act(MotorHomeTab, true);
    EXPECT_EQ(model.values[fields::SPEED], 60);
    EXPECT_EQ(model.values[fields::TIMEOUT], 35);
    presenter.act(Axis2, true);
    EXPECT_EQ(model.values[fields::SPEED], 20);
    set_field(presenter, Field3, "25");
    backend.settings.revision++;
    presenter.tick();
    presenter.act(Reference, true);
    EXPECT_EQ(backend.last.kind, Kind::MotorHome);
    EXPECT_EQ(backend.last.speed, 25);
    EXPECT_EQ(backend.last.latch, 1);
    EXPECT_EQ(backend.last.timeout, 15);
    presenter.navigate(Page::Motors);
    EXPECT_EQ(model.motor_tab, 0U);
    EXPECT_EQ(model.values[fields::SPEED], 10);
    EXPECT_EQ(model.values[fields::TIMEOUT], 0);
}

TEST(HmiConfiguration, UncommissionedBoardShowsStateAndCannotSave)
{
    Model model;
    MotionBackendFixture backend;
    backend.settings.available = false;
    format(backend.settings.status, "Physical robot requires commissioning");
    model.backend = &backend;
    Presenter presenter{ model };
    presenter.act(OpenMotionConfiguration, true);
    EXPECT_STREQ(model.motion->active.status.data(), "Physical robot requires commissioning");
    presenter.act(Field0, true);
    EXPECT_FALSE(model.keypad);
    presenter.act(MotionSave, true);
    EXPECT_EQ(backend.saved_revision, 0U);
}

TEST(HmiConfiguration, MotorDefaultsSyncOnSwitchAndExternalTelemetryUpdate)
{
    struct TelemetryBackend : BackendFixture
    {
        Snapshot state{};
        void read(Snapshot& out) override { out = state; }
    };
    Model model;
    TelemetryBackend backend;
    backend.state.connected = backend.state.fresh = true;
    backend.state.axes[0].acceleration = 3600;
    backend.state.axes[0].deceleration = 3600;
    backend.state.axes[0].jerk = 36000;
    backend.state.axes[1].acceleration = 1200;
    backend.state.axes[1].deceleration = 1500;
    backend.state.axes[1].jerk = 18000;
    model.backend = &backend;
    Presenter presenter{ model };
    presenter.tick();
    presenter.act(OpenMotorDefaults, true);
    EXPECT_EQ(model.page, Page::Motors);
    EXPECT_EQ(model.motor_tab, 2U);
    EXPECT_DOUBLE_EQ(model.values[fields::ACCELERATION], 3600);
    EXPECT_DOUBLE_EQ(model.values[fields::DECELERATION], 3600);
    EXPECT_DOUBLE_EQ(model.values[fields::JERK], 36000);

    // Switching motors reloads the selected motor's defaults.
    presenter.act(Axis2, true);
    EXPECT_DOUBLE_EQ(model.values[fields::ACCELERATION], 1200);
    EXPECT_DOUBLE_EQ(model.values[fields::DECELERATION], 1500);
    EXPECT_DOUBLE_EQ(model.values[fields::JERK], 18000);

    // External update (e.g. OPC UA SetDefaults) refreshes the displayed defaults on tick.
    backend.state.axes[1].acceleration = 900;
    backend.state.axes[1].deceleration = 1100;
    backend.state.axes[1].jerk = 9000;
    presenter.tick();
    EXPECT_DOUBLE_EQ(model.values[fields::ACCELERATION], 900);
    EXPECT_DOUBLE_EQ(model.values[fields::DECELERATION], 1100);
    EXPECT_DOUBLE_EQ(model.values[fields::JERK], 9000);

    // Local unsubmitted edit is preserved while telemetry defaults are unchanged.
    set_field(presenter, Field4, "750");
    presenter.tick();
    EXPECT_DOUBLE_EQ(model.values[fields::ACCELERATION], 750);
}
