# Shared TouchGFX GUI and 3D Renderer

`proto::ui::gui` provides the robot HMI on GIGA M7 and Linux. **Home is the normal startup screen**, with the full prepared robot model, telemetry, motion readiness and shared jobs. Axis, robot, preview and raw-motor pages use the same `Client`/`Robot`/ICC implementation as the CLI. The interface names the joints **Axis 1, Axis 2 and Axis 3**. Programs and presets remain empty.

The shared shell uses an 88-pixel, six-button navigation rail (including Alarms), centered controls and a persistent Stop. Home always uses estimated feedback, with frame-matched joint badges and one status card. Axis and Cartesian jogging default to Hold. Cartesian has Step, Timed and Hold modes, persistent estimated X/Y/Z, and Move To / Settings tabs; Timed/Hold use one continuous Cartesian path with local M4 deceleration, stopping at the certified path boundary or on cancellation. Robot destination moves are under More, separate from non-executing path previews. Move separates Jog, Move To and Settings; I/O and diagnostics use aligned cards/tables. Orbit by dragging, zoom with the desktop wheel or a two-finger pinch, and use Reset View to restore the camera. Physical pinch input remains pending panel testing.

Alarms/messages distinguish blue Info, yellow Warning and red Error, with an Info visibility toggle. Numeric editors open empty and validate each field before Apply. Linux supports keyboard entry, Enter/Escape and Backspace/Delete inside the editor; keyboard input never starts motion.

See the [HMI operating and architecture guide](hmi/README.md) and [verification status](hmi/verification.md). M4 does not link TouchGFX.

## SDK and assets

The required **TouchGFX 4.27.0** SDK files are versioned in [`external/touchgfx`](../../external/touchgfx): headers/support sources, the M7 and Linux engines, and Linux font/text/image converters. The devcontainer already includes the host tools. Outside it, install Ruby (including ERB), Nokogiri and librsvg (`ruby`, `ruby-erb`, `ruby-nokogiri`, `librsvg` on Arch), then:

```sh
# Only needed outside the devcontainer if Nokogiri is not installed system-wide:
gem install --install-dir "$PWD/apps/ruby-gems" nokogiri -v 1.19.4 --no-document
cmake --preset debug-linux
cmake --build --preset debug-linux
./build/debug-linux/Application
```

The SDK retains ST's **SLA0048** and third-party licenses; redistribution is permitted under those conditions, including the ST-device usage restriction. See its [license/provenance notes](../../external/touchgfx/README.md) and [original package terms](../../external/touchgfx/Package_license.html). Its pinned archive metadata and imported-file checksums are stored alongside the SDK. `scripts/touchgfx_setup.py` reproduces this subset from the original archive; it is not needed for a normal checkout/build.

`TOUCHGFX_ROOT` defaults to `external/touchgfx`; an environment or CMake cache override can select another SDK directory containing `framework/` and `lib/`. Configuration rejects versions other than 4.27.0. To clear a cached SDK path from an older build, configure with `cmake --preset debug-linux -U TOUCHGFX_ROOT` (or the appropriate hardware preset). M7 uses the GCC hard-float engine without RTTI; Linux uses the x86-64 engine with RTTI. Both link with our GCC 16 runtime. Vendor support has separate compilation flags; GUI rendering is optimized with `-O2` in Debug as well as Release, retaining symbols.

Versioned assets are in [`src/ui/gui/assets`](../../src/ui/gui/assets): Noto Sans under OFL, four font sizes (16/18/24/36), bounded Latin/German glyphs, stable text IDs in `texts.xml`, SVG/PNG sources and `images.json`. `gui-assets` runs ST's Linux font, text and image converters incrementally. SVG sources are rasterized with `rsvg-convert` first. Generated C++ stays in `build/.../generated/gui`. The font converter reports unsupported GPOS subtable 8; the selected Latin/German text is covered by the visual checks. More complex scripts need separate validation. Code, fonts, images and meshes share one 10 MiB M7 QSPI image and its normal manifest. There is no separate GUI-assets partition or asset update procedure.

## Workers, ownership and shutdown

The application owns `gui::Controller` and three workers using its shared stop token:

| Worker | ThreadX priority | Stack |
| --- | --- | --- |
| Touch acquisition | 7 | 8 KiB |
| GUI rendering / widgets | 8 | 16 KiB |
| 3D renderer | 16 | 16 KiB |

The renderer sleeps when Home is hidden. ICC remains higher priority. Widgets are accessed only by the GUI worker. CLI commands submit to an 8-entry request queue; overflow is counted and rejected. `status()` returns a thread-safe snapshot. There are no application-owned allocations during the frontend's steady-state rendering or page transitions.

### GIGA LTDC, DMA2D and touch

GIGA framebuffers are non-cacheable SDRAM at `0xC0000000` and `0xC012C000`, 1,228,800 bytes each. LTDC reload completion transfers ownership at vertical blank; a timeout never makes a pending buffer reusable. The port records dirty regions, combines overlapping/contained damage, and copies them from the completed frame into the released buffer using DMA2D. The bounded 16-region list merges the least expensive pair on overflow instead of falling back to a full-screen copy. Unchanged pixels remain synchronized.

One HAL driver owns LTDC IRQ 10; another owns DMA2D IRQ 11. Graphics transfers support RGB565 fill/copy and RGB565/ARGB8888 conversion/blending, with software fallback for unsupported engine operations. Solid-color alpha fills also use DMA2D. DMA callbacks notify the GUI worker; no widget code runs in interrupts. LTDC has priority for AXI reads and DMA2D inserts 16 bus cycles between transfers to leave scanout bandwidth. DMA2D operations are submitted one at a time and suspend the worker until completion (100 ms deadline), rather than busy-waiting. The current adapter does not overlap multiple DMA blits with CPU drawing. CRC is enabled in CubeMX.

Touch acquisition resets/probes ST1633i, samples at 8 ms while pressed and wakes on EXTI12 from idle. Unavailable devices retry at a bounded rate. `sampleTouch()` reads the cached report only; it never performs I²C. One primary contact is tracked until release for ordinary widgets; all five contacts remain available to the scene gesture recognizer. Native landscape coordinates are bounds-checked, and errors/stale reports cancel the contact. Weak MCU I²C pull-ups keep disconnected lines defined; the display adapter's external pull-ups remain required for connected operation.

### Linux SDL bridge

On Linux the original OS thread owns SDL creation, events, texture copies and presentation; a native pthread hosts ThreadX. Bounded pthread-protected mailboxes cross that boundary without invoking ThreadX-backed C++ synchronization from SDL. The runtime replacement C++ symbols are hidden from native shared libraries, so SDL/Mesa/LLVM keep their native C++ synchronization instead of entering ThreadX from the SDL thread.

The window scales proportionally, letterboxes, transforms pointer coordinates and cancels contact on focus loss/exit. SDL finishes copying a framebuffer before returning it to the GUI. Closing the window or exiting CLI stops application workers, disables callbacks/backlight and drains/aborts pending graphics work. SDL resources are destroyed before process termination. The permanent hosted ThreadX scheduler ends with the process.

## Adding screens

The HMI reuses one bounded page area rather than retaining a widget tree for every screen. Add a page to `hmi::Page`, map intent in `Presenter`, and compose it from the shared `Control`, `Panel` and `Label` components in `View`. Extend the portable `Backend` contract only for real application functionality. The adapter belongs to `ui::Application`; widgets must not block on ICC or manipulate drivers. Text uses bounded Unicode buffers, actual font metrics for centering and explicit font-measured wrapping. Page builders are split into `HomePage`, `MovePage` and `MaintenancePage`; the [layout guide](hmi/layout.md) records component and input rules. Callbacks publish bounded values; only the GUI worker draws or changes widgets.

## Shaded 3D viewport (`scene3d`)

[`scene3d`](../../src/ui/gui/scene3d) implements the 3D viewport. The generic maximum-rate benchmark remains a characterization workload: the 640×400 shaded workload does **not** meet the GIGA requirement of 20 newly presented images/s at 2,000 triangles and produces LTDC underruns.

Home uses **the same detail switching and adaptive pacing on Linux and GIGA**:
- Camera or pose changes use a **7,914-triangle** model with a 10 fps ceiling.
- After 500 ms without changes, it renders the full **36,376-triangle** model once and returns to idle.
- Both use a rest interval of at least one quarter of the preceding render wall time (minimum 1 ms); full detail has a 5 fps ceiling.

These are caps, not promised hardware rates. The measured GIGA camera workload is approximately 3.7–4.0 fps with interactive detail (stepped animation); full-detail rendering remains substantially slower. See the image-specific measurements in [HMI verification](hmi/verification.md).

Input/telemetry replaces the pending snapshot immediately; the worker samples the latest snapshot when it can render, without a separate 500 ms submission gate. An unchanged camera and joint pose submits no new render; newer telemetry timestamps alone do not redraw the model. Returning to Home requests one fresh image. Continuous rendering is reserved for animated diagnostic benchmarks. The displayed image remains immutable. Resolution stays 640×400 in both modes; full-detail geometry, link registration and motion/feedback data are unchanged.

`display scene` explicitly enables the generic benchmark; `display gui` restores Home:

```text
display scene 500
display scene 2000
display scene 5000
display status
display gui
```

The benchmark renders five independently transformed, overlapping ellipsoids and deliberately places its image at odd coordinates `(49, 137)`.

### Renderer architecture and TGX assets

- `Scene` describes immutable meshes, material overrides and up to 32 nodes; parents precede their children.
- `SceneSnapshot` contains local translation, quaternion rotation, uniform scale, camera, revision and source timestamp. Scenes/assets must outlive submitted work.
- `Renderer` uses caller-owned RGB565 and 16-bit depth buffers.
- `RenderService` has one replaceable pending snapshot, finishes the current render, and holds completed/displayed buffers until the GUI releases them. Visibility generations discard results from a hidden view. Only the GUI accesses TouchGFX/DMA2D; shutdown drains rendering before removing bitmap registrations. Presentation revisions advance after the display handoff, independently of GUI ticks or completed renders.

TGX **v1.1.4 / `d43f88906ab87f877ea249af2232896b097f15a7`** remains unchanged in `external/tgx`. The project-owned [`cmake/tgx.cmake`](../../cmake/tgx.cmake) wrapper isolates vendor flags and links it only into M7/Linux. Perspective, Gouraud lighting, clipping and depth testing are enabled; texture shaders are excluded. TGX's [LGPL-2.1 license](../../external/tgx/LICENSE) and upstream provenance remain in the submodule; keep that license/source information with distributed builds.

`scripts/scene3d_assets.py` uses the pinned TGX meshlet conversion modules and NumPy, without installing upstream GUI tools. It accepts OBJ/MTL, retains units, local origins, normals and material colours, discards UV/image references, and rejects invalid/degenerate geometry:

```sh
python3 scripts/scene3d_assets.py --tgx external/tgx \
  --input path/to/part.obj --output build/meshes --name part
```

Outputs are constant `.h`/`.cpp` mesh data and a JSON report with triangle counts, bounds and storage sizes. The benchmark's three assets are generated incrementally by CMake into `build/<preset>/generated/scene3d`; assets are linked into M7's existing QSPI image. There is no texture conversion or storage.

Prepared robot visual assets live in [`src/ui/gui/assets/robot`](../../src/ui/gui/assets/robot/README.md): the four rigid links retain their original metre/Z-up frames and colours, with 36,376 triangles instead of the CAD exports' 623,292. The reproducible Blender workflow removes cosmetic inserts and hidden surfaces and checks simplification error. Original CAD, collision and switch-contact assets remain unchanged. Normal Linux/M7 builds generate `scene3d-robot-assets`, link `proto::ui::gui::robot_assets` and set the node material's `useMeshMaterial` to use its embedded colours. [Matched view comparisons](../robot/visuals) document the visual review. The HMI restores these full-detail assets when the view settles. Its [interactive derivative](../../src/ui/gui/assets/robot/README.md#interactive-detail) removes small surface features during changes, preserving the rigid-link frames. [Matched images](../robot/visuals/interactive/comparison.png) show both levels at the same camera position.

### Memory reservations and telemetry

The linker reserves **1,536,000 bytes** at `0xC0600000`: two 640×400 RGB565 images and one 16-bit depth buffer, all cache-line aligned. Pixels are initialized before publication; arbitrary C++ objects stay in internal RAM. Existing HAL cache maintenance cleans sources before DMA2D reads. The linker enforces the reserved 2 MiB region and the 64 KiB working-storage allowance. Profiled mesh/raster hot paths use approximately **16 KiB ITCM**, with an enforced 24 KiB cap.

`display status` reports render/completion/presentation revisions, overwritten requests, frame latency, render wall time, bitmap transfer time and GUI-buffer resynchronization. Render wall time includes higher-priority GUI/ICC work; clear/grid/per-mesh sub-timings have the runtime clock's millisecond resolution. Profiling builds additionally record DWT scopes for these stages, GUI widget updates, DMA completion waits and buffer synchronization. DWT scope durations include preemption; use TraceX scheduling alongside them.

## Verification

### Host and GIGA GUI tests

```sh
cmake --build --preset debug-linux
ctest --test-dir build/debug-linux -R '^gui\.' --output-on-failure
# All host regressions, including existing motion/ICC tests:
ctest --test-dir build/debug-linux --output-on-failure

cmake --build --preset giga-debug
python3 scripts/giga_program.py flash --build build/giga-debug

# Performance acceptance uses optimized Release firmware, without a debugger:
cmake --build --preset giga-release
python3 scripts/giga_program.py flash --build build/giga-release
python3 scripts/gui_hardware_check.py --build build/giga-release --seconds 600
# After endurance, inspect pixels and deliberately remove LTDC interrupts:
python3 scripts/gui_hardware_inspect.py
```

### 3D performance checks

Reproduce the panel-free synthetic performance gate with normal Release firmware:

```sh
cmake --build --preset giga-release --target images
python3 scripts/giga_program.py flash --build build/giga-release
python3 scripts/scene3d_hardware_check.py --seconds 15
```

The script records counters and CLI/ICC diagnostics under `build/scene3d-validation`, restores Home, and returns exit code `2` when the gate is not met. No motor command is sent. The established DMA2D dead-time remains **16**.

For a bounded measurement using normal adaptive pacing, without treating the requested ceiling as guaranteed throughput:

```sh
python3 scripts/hmi_hardware_check.py --rates 5 --seconds 60 --observe \
  --output build/gui-optimization/final
# Same camera workload with the motion-detail mesh:
python3 scripts/hmi_hardware_check.py --rates 10 --seconds 30 --observe \
  --interactive --output build/robot-interactive/hardware/interactive
```

The test rotates only the rendered model; it sends no motor commands and restores Home. It checks display/ICC health, heap change and stack headroom. Ordinary tests without `--observe` retain the fixed-rate qualification gate.

### Coverage and open physical validation

The GUI tests use SDL's dummy video backend automatically. They cover pixel checks/captures, dragging, resized letterboxing, focus-loss release, screen transitions, request saturation, missing presentation completion, DMA errors, cancellation, lost wakeups, deterministic shaded output, depth/occlusion, hierarchy, near-plane/viewport clipping, invalid input, latest-only scheduling, immutable displayed images, stalled handoff, visibility changes and stopping. `gui-*.bmp` captures are written inside the test build directory.

`GraphicsDMA::verify()` also runs on GIGA at startup, comparing fill/copy/conversion/blend results and guard pixels at odd offsets and widths. `graphics verified=1` in `display status` confirms it completed successfully. The hardware scripts require `pyserial` (and `Pillow` for exported PNGs), keep motors disabled, and write artifacts under `build/`. The inspection script reads both framebuffer slots, checks color-bar pixels above the persistent Stop strip and Home image content, then masks LTDC interrupts; it requires a bounded GUI fault, zero backlight duty and working CLI/ICC before resetting both cores. Live SWD readback is not an atomic screenshot; inspect the exported images too.

Current HMI results and image-specific limits are recorded in [HMI verification](hmi/verification.md). The old showcase's frame-rate numbers do not qualify the robot HMI. Normal idle pages use dirty-region redraws; 3D presentations are counted separately from GUI ticks and LTDC scanout.

**Physical panel validation remains pending:** supply/reset timing at the panel, visible RGB ordering/orientation, pixel-clock phase, tearing, backlight response, ST1633i communication/coordinates and independent supply sequencing. Rendering and LTDC presentation counts measured without a panel do not establish any of those properties. Physical display/touch and calibrated, powered robot acceptance remain separate.
