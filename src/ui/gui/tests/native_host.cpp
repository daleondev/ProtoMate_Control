#include "../frontend/Theme.hpp"
#include "hal/linux/DisplayHost.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
namespace
{
    std::atomic_int phase{};
    std::atomic_int scenario{ -1 };
    std::atomic_bool correct{ true };
    std::array<double, 13> latencies{};
    unsigned latencyCount{};
    std::atomic_bool editorOpen{};
    std::atomic_uint guiTicks{};
    std::atomic<double> editorValue{};
    std::atomic<std::uint64_t> editorText{};
    std::uint64_t textHash(const char* text)
    {
        std::uint64_t result{};
        for (; *text; ++text) {
            result = result * 131 + static_cast<unsigned char>(*text);
        }
        return result;
    }

    std::uint64_t inputAt{};
    unsigned sampleX{}, sampleY{}, sampleControl{};
    std::uint16_t beforePixel{};
    void mouse(Uint32 type, int x, int y)
    {
        SDL_Event e{};
        e.type = type;
        e.button.button = SDL_BUTTON_LEFT;
        e.button.x = x;
        e.button.y = y;
        SDL_PushEvent(&e);
    }
    void capture(const char* name, unsigned active)
    {
        auto p = hal::linux::display::framebuffer(active);
        unsigned foreground{};
        for (auto pixel : p) {
            foreground += pixel != p[0];
        }
        if (foreground < 10000) {
            correct = false;
        }
        auto* surface = SDL_CreateRGBSurfaceFrom(p.data(), 1024, 600, 16, 2048, 0xf800, 0x7e0, 0x1f, 0);
        if (!surface || SDL_SaveBMP(surface, name)) {
            correct = false;
        }
        SDL_FreeSurface(surface);
    }
    void observe(void*, const hal::display::State& s, std::uint32_t window)
    {
        const auto n = s.vsyncs;
        if (inputAt) {
            const auto pixels = hal::linux::display::framebuffer(s.active);
            if (pixels[sampleY * 1024 + sampleX] != beforePixel) {
                if (latencyCount < latencies.size()) {
                    latencies[latencyCount++] =
                      1000. * (SDL_GetPerformanceCounter() - inputAt) / SDL_GetPerformanceFrequency();
                }
                else {
                    correct = false;
                }
                inputAt = 0;
                std::fprintf(
                  stderr, "Press sample %u: %.2f ms\n", sampleControl, latencies[latencyCount - 1]);
            }
        }

        if (std::getenv("GUI_TEST_MESSAGES")) {
            if (n >= 15 && n <= 105 && n % 15 == 0) {
                scenario = int(n / 15);
            }
            if (n == 42) {
                capture("footer-wrapped.bmp", s.active);
            }
            const auto click = [&](unsigned frame, int x, int y) {
                if (n == frame) {
                    mouse(SDL_MOUSEBUTTONDOWN, x, y);
                }
                if (n == frame + 4) {
                    mouse(SDL_MOUSEBUTTONUP, x, y);
                }
            };
            click(122, 50, 442);
            if (n == 140) {
                capture("messages-all.bmp", s.active);
            }
            click(150, 924, 488);
            if (n == 170) {
                capture("messages-older.bmp", s.active);
            }
            click(180, 520, 480);
            if (n == 200) {
                capture("messages-filtered.bmp", s.active);
            }
            click(210, 936, 258);
            if (n == 230) {
                capture("messages-detail.bmp", s.active);
            }
            click(240, 230, 488);
            click(260, 260, 488);
            if (n == 280) {
                capture("messages-acknowledged.bmp", s.active);
                phase = 25;
                SDL_Event e{};
                e.type = SDL_QUIT;
                SDL_PushEvent(&e);
            }
            return;
        }
        if (std::getenv("GUI_TEST_KEYBOARD")) {
            const auto key = [window](SDL_Keycode code) {
                SDL_Event e{};
                e.type = SDL_KEYDOWN;
                e.key.windowID = window;
                e.key.state = SDL_PRESSED;
                e.key.keysym.sym = code;
                if (SDL_PushEvent(&e) != 1) {
                    correct = false;
                }
            };
            const auto text = [&](const char* value) {
                for (; *value; ++value) {
                    key(SDL_Keycode(*value));
                }
            };
            const auto focus = [](Uint8 event) {
                SDL_Event e{};
                e.type = SDL_WINDOWEVENT;
                e.window.event = event;
                SDL_PushEvent(&e);
            };
            const auto expect = [&](bool open, const char* value, double applied) {
                const bool ok = editorOpen == open && editorText == textHash(value) && editorValue == applied;
                if (!ok) {
                    std::fprintf(stderr,
                                 "Keyboard check failed at frame %llu: open=%d value=%.3f text=%llu\n",
                                 (unsigned long long)n,
                                 int(editorOpen.load()),
                                 editorValue.load(),
                                 (unsigned long long)editorText.load());
                }
                if (!ok) {
                    correct = false;
                }
            };
            if (n == 30) {
                mouse(SDL_MOUSEBUTTONDOWN, 50, 154);
            }
            if (n == 34) {
                mouse(SDL_MOUSEBUTTONUP, 50, 154);
            }
            if (n == 50) {
                mouse(SDL_MOUSEBUTTONDOWN, 720, 182);
            }
            if (n == 54) {
                mouse(SDL_MOUSEBUTTONUP, 720, 182);
            }
            if (n == 70 || n == 150 || n == 220 || n == 300) {
                mouse(SDL_MOUSEBUTTONDOWN, 650, 320);
            }
            if (n == 74 || n == 154 || n == 224 || n == 304) {
                mouse(SDL_MOUSEBUTTONUP, 650, 320);
            }
            if (n == 85) {
                expect(true, "", 0);
                key(SDLK_KP_MINUS);
                key(SDLK_KP_1);
                key(SDLK_KP_2);
                key(SDLK_KP_COMMA);
                key(SDLK_KP_5);
            }
            if (n == 100) {
                expect(true, "-12.5", 0);
                key(SDLK_BACKSPACE);
                text("3");
            }
            if (n == 115) {
                expect(true, "-12.3", 0);
                capture("keyboard-value.bmp", s.active);
                key(SDLK_RETURN);
            }
            if (n == 135) {
                expect(false, "-12.3", -12.3);
            }
            if (n == 165) {
                expect(true, "", -12.3);
                text("9");
                key(SDLK_ESCAPE);
                text("7");
                key(SDLK_RETURN);
            }
            if (n == 190) {
                expect(false, "", -12.3);
                key(SDLK_RETURN);
            }
            if (n == 235) {
                expect(true, "", -12.3);
                text("42");
                focus(SDL_WINDOWEVENT_FOCUS_LOST);
            }
            if (n == 250) {
                expect(false, "", -12.3);
                focus(SDL_WINDOWEVENT_FOCUS_GAINED);
            }
            if (n == 315) {
                expect(true, "", -12.3);
                text("123456789012345678901234567890");
                text("1234567890");
                key(SDLK_RETURN);
            }
            if (n == 340) {
                expect(false, "", -12.3);
                if (hal::linux::display::input_drops() == 0) {
                    correct = false;
                }
                phase = 24;
                SDL_Event e{};
                e.type = SDL_QUIT;
                SDL_PushEvent(&e);
                std::fprintf(
                  stderr, "Native keyboard editing/cancel/focus/overflow: %s\n", correct ? "PASS" : "FAIL");
            }
            return;
        }
        if (std::getenv("GUI_TEST_STALL")) {
            if (n == 25) {
                SDL_Delay(350);
            }
            return;
        }
        if (std::getenv("GUI_TEST_DETAIL")) {
            if (n == 30) {
                mouse(SDL_MOUSEBUTTONDOWN, 400, 300);
                phase = 1;
            }
            if (n > 30 && n <= 90) {
                SDL_Event e{};
                e.type = SDL_MOUSEMOTION;
                e.motion.state = SDL_BUTTON_LMASK;
                e.motion.x = 400 + int(n - 30);
                e.motion.y = 300;
                SDL_PushEvent(&e);
            }
            if (n == 91) {
                mouse(SDL_MOUSEBUTTONUP, 460, 300);
                phase = 2;
            }
            if (n == 180) {
                phase = 3;
            }
            if (n == 240) {
                SDL_Event e{};
                e.type = SDL_QUIT;
                SDL_PushEvent(&e);
            }
            return;
        }
        if (std::getenv("GUI_TEST_WHEEL")) {
            constexpr unsigned width = ui::gui::theme::VIEW_WIDTH, left = ui::gui::theme::VIEW_X;
            constexpr unsigned height = 300, maxEdgeChanges = 32;
            using ScenePixels = std::array<std::uint16_t, width * height>;
            static ScenePixels neutral{}, closer{};
            const auto captureScene = [&](ScenePixels& result) {
                const auto pixels = hal::linux::display::framebuffer(s.active);
                for (unsigned y = 0; y < height; ++y)
                    std::copy_n(pixels.begin() + (y + 150) * 1024 + left, width, result.begin() + y * width);
            };
            const auto changes = [&](const ScenePixels& scene) {
                const auto pixels = hal::linux::display::framebuffer(s.active);
                unsigned count{};
                for (unsigned y = 0; y < height; ++y)
                    for (unsigned x = 0; x < width; ++x)
                        count += pixels[(y + 150) * 1024 + x + left] != scene[y * width + x];
                return count;
            };
            const auto checkNeutral = [&](const char* stage, bool inverse) {
                const auto changed = changes(neutral);
                std::fprintf(stderr, "%s: %u changed pixels\n", stage, changed);
                // Zoom and inverse zoom multiply float camera scales. At the same
                // pose their rounded projections can differ on a few raster edges.
                if (changed > (inverse ? maxEdgeChanges : 0U))
                    correct = false;
                if (inverse)
                    captureScene(neutral); // Subsequent ignored inputs must leave this frame exactly intact.
            };
            const auto wheel = [&](float delta, int x, int y, bool flipped = false) {
                SDL_Event e{};
                e.type = SDL_MOUSEWHEEL;
                // SDL2-compat rewrites pushed precision from integer y. Fractional
                // deltas are verified at the bounded handoff/recognizer boundary.
                e.wheel.preciseY = delta;
                e.wheel.y = int(delta);
                e.wheel.direction = flipped ? SDL_MOUSEWHEEL_FLIPPED : SDL_MOUSEWHEEL_NORMAL;
#if SDL_VERSION_ATLEAST(2, 26, 0)
                e.wheel.mouseX = x;
                e.wheel.mouseY = y;
#else
                SDL_WarpMouseInWindow(SDL_GetWindowFromID(window), x, y);
#endif
                SDL_PushEvent(&e);
            };
            if (n == 120) {
                captureScene(neutral);
            }
            if (n == 130) {
                wheel(1.f, 400, 300);
            }
            if (n == 240) {
                captureScene(closer);
                if (changes(neutral) <= maxEdgeChanges)
                    correct = false;
            }
            if (n == 250) {
                wheel(-1.f, 400, 300);
            }
            if (n == 360) {
                checkNeutral("Wheel inverse", true);
            }
            if (n == 370) {
                wheel(1, 800, 300); // status card must not zoom
            }
            if (n == 480) {
                checkNeutral("Status-card wheel", false);
            }
            if (n == 490) {
                wheel(1.f, 400, 300, true);
            }
            if (n == 600) {
                if (changes(neutral) <= maxEdgeChanges || changes(closer) <= maxEdgeChanges)
                    correct = false;
            }
            if (n == 610) {
                wheel(-1.f, 400, 300, true);
            }
            if (n == 720) {
                checkNeutral("Flipped wheel inverse", true);
            }
            if (n == 730) {
                SDL_Event e{};
                e.type = SDL_WINDOWEVENT;
                e.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
                SDL_PushEvent(&e);
                // Leaving an already unfocused window must not restore focus.
                e.window.event = SDL_WINDOWEVENT_LEAVE;
                SDL_PushEvent(&e);
            }
            if (n == 740) {
                wheel(1, 400, 300);
            }
            if (n == 840) {
                checkNeutral("Unfocused wheel", false);
            }
            if (n == 850) {
                SDL_Event e{};
                e.type = SDL_WINDOWEVENT;
                e.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
                SDL_PushEvent(&e);
                SDL_SetWindowSize(SDL_GetWindowFromID(window), 1600, 600);
            }
            if (n == 860) {
                wheel(1, 50, 250); // letterbox is not scene space
            }
            if (n == 960) {
                checkNeutral("Wheel outside letterbox", false);
            }
            if (n == 970) {
                wheel(1.f, 688, 300);
            }
            if (n == 1080) {
                const auto changed = changes(closer);
                if (changed > maxEdgeChanges)
                    correct = false;
                std::fprintf(stderr, "Letterboxed wheel round-trip: %u changed edge pixels\n", changed);
                phase = 23;
                SDL_Event e{};
                e.type = SDL_QUIT;
                SDL_PushEvent(&e);
                std::fprintf(
                  stderr, "Wheel, focus, letterboxing, exactly-once: %s\n", correct ? "PASS" : "FAIL");
            }
            return;
        }
        if (std::getenv("GUI_TEST_PAGES")) {
            struct PageStep
            {
                int x, y;
                const char* name;
                int state{};
                const char* typed{};
                const char* expected_editor{};
            };
            static constexpr PageStep pages[]{ { 50, 58, "home" },
                                               { 50, 154, "axis-jog" },
                                               { 720, 182, "axis-move" },
                                               { 910, 182, "axis-settings" },
                                               { 274, 184, "axis-2" },
                                               { 378, 184, "axis-3" },
                                               { 544, 184, "axis-3-jog" },
                                               { 730, 248, "axis-timed" },
                                               { 910, 248, "axis-hold" },
                                               { 540, 248, "axis-step" },
                                               { 890, 118, "more" },
                                               { 740, 250, "robot" },
                                               { 840, 184, "robot-advanced" },
                                               { 840, 184, "robot-joints" },
                                               { 544, 184, "robot-point" },
                                               { 660, 118, "cartesian" },
                                               { 660, 118, "cartesian-invalid-tcp", 6 },
                                               { 540, 246, "cartesian-step" },
                                               { 730, 246, "cartesian-timed" },
                                               { 730, 182, "cartesian-moveto" },
                                               { 910, 182, "cartesian-settings" },
                                               { 890, 118, "more" },
                                               { 740, 328, "preview" },
                                               { 840, 184, "preview-line" },
                                               { 890, 118, "more" },
                                               { 740, 404, "motor-move", 2 },
                                               { 535, 482, "replace-motor", 2 },
                                               { 370, 380, "motor-move" },
                                               { 245, 482, "motor-dynamics" },
                                               { 710, 184, "motor-home" },
                                               { 840, 184, "motor-defaults" },
                                               { 50, 346, "io-digital" },
                                               { 780, 118, "io-drivers" },
                                               { 560, 340, "io-drivers-stale", 4 },
                                               { 175, 552, "jobs" },
                                               { 922, 122, "jobs-last" },
                                               { 922, 122, "jobs-last" },
                                               { 580, 122, "jobs-previews" },
                                               { 620, 280, "jobs-previews-empty", 3 },
                                               { 50, 538, "settings-general" },
                                               { 265, 476, "presets" },
                                               { 50, 538, "settings-general" },
                                               { 544, 118, "settings-robot" },
                                               { 670, 118, "settings-heap" },
                                               { 920, 184, "settings-heap" },
                                               { 920, 490, "settings-heap-next" },
                                               { 270, 184, "settings-io-heap" },
                                               { 590, 184, "settings-io-stacks" },
                                               { 920, 490, "settings-io-stacks-next" },
                                               { 594, 490, "settings-stack-names" },
                                               { 594, 490, "settings-io-stacks-next" },
                                               { 770, 184, "settings-graphics" },
                                               { 920, 490, "settings-graphics-next" },
                                               { 890, 118, "settings-network" },
                                               { 936, 449, "settings-network-last" },
                                               { 230, 449, "settings-network-selected" },
                                               { 300, 322, "settings-network-ssid", 0, nullptr, "Service" },
                                               { 172, 486, "settings-network-uppercase" },
                                               { 603, 297, "settings-network-ssid-edited", 0, "7!a", "ServiceZ7!a" },
                                               { 772, 486, "settings-network-applied" },
                                               { 710, 322, "settings-network-password-empty" },
                                               { 285, 486, "settings-network-symbols" },
                                               { 166, 297, "settings-network-password", 0, nullptr, "********" },
                                               { 922, 474, "settings-network-cancelled" },
                                               { 50, 58, "home-return" } };
            // VSync advances on the native thread even while sanitizer work
            // delays the GUI. Hold each edge until the GUI has processed it;
            // a native-frame-only schedule can drop an entire click.
            static unsigned page{}, stage{}, ticksAt{}, frameAt{};
            const auto ticks = guiTicks.load();
            if (n >= 30 && page < std::size(pages)) {
                if (stage == 0) {
                    scenario = pages[page].state;
                    mouse(SDL_MOUSEBUTTONDOWN, pages[page].x, pages[page].y);
                    ticksAt = ticks;
                    stage = 1;
                }
                else if (stage == 1 && ticks - ticksAt >= 4) {
                    mouse(SDL_MOUSEBUTTONUP, pages[page].x, pages[page].y);
                    ticksAt = ticks;
                    frameAt = n;
                    stage = 2;
                }
                else if (stage == 2 && pages[page].typed && ticks - ticksAt >= 4) {
                    // Physical desktop keys emit both keydown and layout-aware text input.
                    SDL_Event event{};
                    event.type = SDL_KEYDOWN;
                    event.key.keysym.sym = SDLK_7;
                    SDL_PushEvent(&event);
                    // SDL2-compat cannot push synthetic SDL_TEXTINPUT: the underlying SDL3
                    // event carries a pointer where SDL2 embeds its UTF-8 array. Feed the
                    // same native text mailbox called by the platform's SDL event pump.
                    hal::linux::display::textInput(pages[page].typed);
                    ticksAt = ticks;
                    stage = 3;
                }
                else if (stage >= 2 && ticks - ticksAt >= 4 && n - frameAt >= 24) {
                    if (const auto* expected = pages[page].expected_editor; expected &&
                        (!editorOpen || editorText != textHash(expected))) {
                        std::fprintf(stderr, "Editor contents differ on %s\n", pages[page].name);
                        correct = false;
                    }
                    char path[96];
                    std::snprintf(path, sizeof(path), "page-%s.bmp", pages[page].name);
                    capture(path, s.active);
                    ++page;
                    stage = 0;
                }
            }
            if (page == std::size(pages)) {
                phase = 22;
                SDL_Event e{};
                e.type = SDL_QUIT;
                SDL_PushEvent(&e);
            }
            return;
        }
        struct Step
        {
            int x, y;
            const char* file;
        };
        static constexpr Step steps[]{ { 50, 58, "gui-home.bmp" },      { 50, 154, "gui-axes.bmp" },
                                       { 890, 118, "gui-robot.bmp" },   { 660, 118, "gui-cartesian.bmp" },
                                       { 890, 118, "gui-preview.bmp" }, { 890, 118, "gui-motors.bmp" },
                                       { 50, 250, "gui-programs.bmp" }, { 50, 346, "gui-io.bmp" },
                                       { 50, 538, "gui-settings.bmp" }, { 180, 554, "gui-jobs.bmp" },
                                       { 50, 442, "gui-alarms.bmp" },   { 50, 154, "gui-axis-input.bmp" },
                                       { 720, 182, "gui-keypad.bmp" } };
        if (n >= 30 && n < 30 + std::size(steps) * 45) {
            const auto i = (n - 30) / 45, t = (n - 30) % 45;
            if (t == 0) {
                sampleControl = unsigned(i);
                // Observe a background pixel, not white caption/icon ink that
                // intentionally remains unchanged while the button is pressed.
                const bool sidebar = steps[i].x < 96;
                sampleX = sidebar ? 22 : steps[i].x + 10;
                sampleY = sidebar ? steps[i].y : steps[i].y + 20;
                beforePixel = hal::linux::display::framebuffer(s.active)[sampleY * 1024 + sampleX];
                inputAt = SDL_GetPerformanceCounter();
                mouse(SDL_MOUSEBUTTONDOWN, steps[i].x, steps[i].y);
            }
            if (t == 4) {
                mouse(SDL_MOUSEBUTTONUP, steps[i].x, steps[i].y);
            }
            if (t == 12 && (i == 2 || i == 4 || i == 5 || i == 12)) {
                mouse(SDL_MOUSEBUTTONDOWN,
                      i == 12 ? 650 : 740,
                      i == 2   ? 250
                      : i == 4 ? 328
                      : i == 5 ? 404
                               : 320);
            }
            if (t == 16 && (i == 2 || i == 4 || i == 5 || i == 12)) {
                mouse(SDL_MOUSEBUTTONUP,
                      i == 12 ? 650 : 740,
                      i == 2   ? 250
                      : i == 4 ? 328
                      : i == 5 ? 404
                               : 320);
            }
            if (t == 35) {
                capture(steps[i].file, s.active);
                phase = int(i + 1);
            }
        }
        if (n == 630) {
            SDL_SetWindowSize(SDL_GetWindowFromID(window), 1600, 600);
        }
        if (n == 650) {
            mouse(SDL_MOUSEBUTTONDOWN, 338, 58); // letterboxed Home
        }
        if (n == 654) {
            mouse(SDL_MOUSEBUTTONUP, 338, 58);
        }
        if (n == 675) {
            capture("gui-letterbox.bmp", s.active);
            phase = 14;
        }
        if (n == 680) {
            mouse(SDL_MOUSEBUTTONDOWN, 488, 118); // viewport, then focus loss
        }
        if (n == 684) {
            SDL_Event e{};
            e.type = SDL_WINDOWEVENT;
            e.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
            SDL_PushEvent(&e);
        }
        if (n == 700) {
            SDL_Event focus{};
            focus.type = SDL_WINDOWEVENT;
            focus.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
            SDL_PushEvent(&focus);
            mouse(SDL_MOUSEBUTTONDOWN, 1038, 365);
        } // cancel keypad after letterboxing
        if (n == 704) {
            mouse(SDL_MOUSEBUTTONUP, 1038, 365);
        }
        if (n == 710) {
            mouse(SDL_MOUSEBUTTONDOWN, 338, 58);
        }
        if (n == 714) {
            mouse(SDL_MOUSEBUTTONUP, 338, 58);
        }
        if (n >= 730 && n < 1090) {
            constexpr const char* names[]{ "ready", "disabled", "busy", "unconfigured", "stale", "fault", "invalid-tcp", "offline" };
            const auto i = (n - 730) / 45, t = (n - 730) % 45;
            if (t == 0) {
                scenario = int(i);
            }
            if (t == 35) {
                char path[80];
                std::snprintf(path, sizeof(path), "gui-state-%s.bmp", names[i]);
                capture(path, s.active);
                phase = 15 + int(i);
            }
        }
        if (n == 1110) {
            const auto count = std::min<std::size_t>(latencyCount, latencies.size());
            // Only thirteen samples: bounded insertion sort avoids the large
            // introsort machinery for this native test-side percentile.
            for (std::size_t i = 1; i < count; ++i) {
                const auto value = latencies[i];
                auto j = i;
                while (j && latencies[j - 1] > value) {
                    latencies[j] = latencies[j - 1];
                    --j;
                }
                latencies[j] = value;
            }
            const double p95 = count ? latencies[(count * 95 - 1) / 100] : 0;
            std::fprintf(stderr, "HMI visible press feedback: samples=%u p95=%.2f ms\n", latencyCount, p95);
            // Sanitizers qualify memory/lifetime correctness. Their overhead
            // must not be interpreted as normal-build interaction performance.
#if defined(GUI_TEST_INSTRUMENTED)
            constexpr bool qualifyLatency = false;
            std::fprintf(
              stderr,
              "Instrumented run: latency recorded, performance qualification deferred to normal build\n");
#else
            constexpr bool qualifyLatency = true;
#endif
            if (latencyCount < 10 || (qualifyLatency && p95 > 50)) {
                correct = false;
            }
            if (auto* file = std::fopen("gui-latency.json", "w")) {
                std::fprintf(file,
                             "{\"samples\":%u,\"p95_ms\":%.3f,\"performance_qualified\":%s}\n",
                             latencyCount,
                             p95,
                             qualifyLatency && p95 <= 50 ? "true" : "false");
                std::fclose(file);
            }
            phase = 21;
            SDL_Event e{};
            e.type = SDL_QUIT;
            SDL_PushEvent(&e);
        }
    }
}
extern "C" bool gui_test_pixels_correct() { return correct; }
extern "C" int gui_test_scenario() { return scenario; }
extern "C" int gui_test_phase() { return phase; }
extern "C" int runtime_host_main(void (*kernel)())
{
    const auto result = hal::linux::display::run(kernel, observe);
    if (!hal::linux::display::cleanup_complete()) {
        return result;
    }
    for (;;) {
        const timespec delay{ 0, 1000000 };
        nanosleep(&delay, nullptr);
    }
}

extern "C" void hmi_observe_editor(bool open, const char* text, double value)
{
    ++guiTicks;
    editorOpen = open;
    editorText = textHash(text);
    editorValue = value;
}
