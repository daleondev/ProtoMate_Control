# Development Environment, Build, Testing and Linting

This guide documents toolchain requirements, devcontainer details, compiler/build configuration, automated testing (CTest, pytest, sanitizers), profiling and static analysis (`clang-tidy`).

## Setup and compilers

```sh
git clone --recurse-submodules <this-repository>
# For an existing checkout:
git submodule update --init --recursive
```

### Native host prerequisites

Install:
- CMake 3.22 or newer (3.24+ for `--fresh`) and Ninja
- GCC 16 and Arm GCC 16.1 or 16.2 with Newlib
- OpenOCD, Arm GDB, Python 3, Git and `patch`
- Linux simulator libraries: `ncursesw`, SDL2 (`ncurses`, `sdl2` or `sdl2-compat` on Arch), `assimp`, `glm`, `libepoxy`
- TouchGFX asset tools: Ruby (including ERB), Nokogiri and `librsvg` (`rsvg-convert`) — see [GUI SDK and assets](gui/architecture.md#sdk-and-assets)

The project uses C++26 and a verified GCC 16 libstdc++ integration snapshot. Unknown compiler majors and unverified Arm libstdc++ snapshots are rejected by CMake. Linux tests download the pinned GoogleTest 1.17.0 source archive.

Outside the devcontainer, install the Python dependencies into a virtual environment:

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r scripts/requirements.txt
```

### VS Code devcontainer

The **ProtoMate · Arduino GIGA R1 WiFi · GCC 16** VS Code devcontainer uses Arch Linux and verifies that both compiler major versions remain 16. It includes:
- GCC 16, Arm GCC 16, CMake, Ninja, OpenOCD, Arm GDB
- SDL2, ncurses, Assimp, GLM, libepoxy
- Ruby with ERB/Nokogiri and `rsvg-convert` for GUI builds
- Mesa, Xvfb and `xauth` for headless GUI tests
- `sigrok-cli` and FX2 logic analyzer firmware for hardware work
- Python dependencies from [`scripts/requirements.txt`](../scripts/requirements.txt) (NumPy, Pillow, pyserial, pytest) in `/opt/protomate-venv`, selected automatically via `PATH` and VS Code's Python interpreter setting

After changing `.devcontainer/Dockerfile` or `scripts/requirements.txt`, run **Dev Containers: Rebuild Container**. The image build context includes only the Dockerfile and Python requirements; the workspace and downloaded SDK archives are not copied into the image. The container exposes USB and uses a development user with serial permissions. Host flashing and serial capture also require access to Atmel-ICE, USB CDC and the logic analyzer. Building and headless tests need no desktop connection; opening an interactive simulator window requires X11/Wayland access from the container, which is not enabled automatically.

When switching an existing build directory between host and container, configure with `--fresh` to discard cached host paths (for example, `cmake --preset debug-linux --fresh`).

## Build configuration and compiler policies

```sh
cmake --preset giga-debug
cmake --build --preset giga-debug
cmake --preset debug-linux
cmake --build --preset debug-linux
./build/debug-linux/Application
```

- The combined GIGA presets (`giga-debug`, `giga-release`) build `controllers` and the matching `images` bundle by default, using the per-core presets and output directories, including both memory reports. They do not flash the board. Use `--target io-controller` or `--target ui-controller` to build just one core through the combined project.
- Runtime and HAL source implementations are shared; each core compiles and links its own copy with its own CPU flags, ThreadX port and private runtime state.
- `giga-release` and `release-linux` provide optimized builds. After a compiler upgrade use `cmake --preset <preset> --fresh` and rebuild cleanly.
- Use `-DBUILD_TESTING=OFF` when configuring Linux to build without fetching or building test dependencies.

### Coroutines (`pneumo` + `stdexec`)

Pneumo uses `stdexec` as its required execution backend through `pneumo::coroutines`. CMake fetches its pinned `stdexec` headers; every coroutine consumer, including the native simulator, inherits the same configuration. Existing ICC workers continue to drive their own contexts; this does not introduce a thread pool or change the wire protocol.

Use `pnm::coro::asSender(context, factory)` and `pnm::coro::execution::when_all` to compose asynchronous operations, forwarding the factory's stop token to service requests. Domain failures such as `Busy` remain result values. `application.icc.services` tests composition, out-of-order responses, cancellation and provider shutdown/replacement across the serialized bridge on the ThreadX runtime. These tests are always built; the obsolete `PNM_CORO_ENABLE_EXECUTION` switch is no longer used.

Native coroutine awaitables retain their original frame and reference results instead of going through an allocating sender adapter. On M4, bridge startup/teardown lives in `BridgeLifecycle.cpp` in QSPI; dispatch and lane loops remain in instruction RAM and are checked by the linked-image audit. Motion buffers and RAM-region boundaries are unchanged for this integration.

The [2026-11-10 integration record](pneumo-integration-2026-11-10.json) contains the build identities, lint results, sanitizer results and analyzer captures for that integration. Software regressions pass, though it was not a full hardware release qualification (see [current motion review](motion-current-state/review.md)).

### Warning flags, optimization and memory reports

All project C/C++ sources in `src/` and `platform/`, including tests, compile with `-Wall -Wextra -Wpedantic` in both Debug and Release builds. Directory settings apply these flags to new module targets as well.

Embedded Debug builds retain debug information and use `-Os` for IO, UI, ICC and their entrypoints. Real-time M4 sources use `-Os` or `-O2` in RAM; the libstdc++ runtime shim uses `-Og` outside the selected fast paths. Source-level debugging remains available, with optimized stepping in these modules.

GIGA builds produce `io-controller` and `ui-controller` ELF/HEX/BIN/MAP files. Every default hardware build prints used bytes, region capacity and percentages, including builds where the ELF is already up to date. The `memory-usage` target can also be invoked explicitly. These are linker allocations: the stack region is fully reserved, and RAM includes the minimum heap reservation, not measured runtime stack or heap usage.

## Testing and simulator suites

Linux simulates the HAL and uses the ThreadX Linux port. Shell commands, wildcards and output redirection operate inside simulated media images. A bare launch uses temporary media; run `Application --media-dir ./sim-media` to retain `flash.img` and `sd.img` across launches. Use `SDL_VIDEODRIVER=dummy` for automated runs without a desktop. Redirecting a command script into `build/debug-linux/Application` executes it and exits at EOF.

Simulator C++ suites use GoogleTest built against the native host runtime; controller/runtime tests retain their separate ThreadX-linked GoogleTest. The link-isolation test checks that no ThreadX runtime leaks into native test executables. Python integration suites use `pytest` for process lifecycle, packaging, persistent storage, CAD parity and end-to-end motion. Their small controller probe executables retain their own ThreadX entry points.

Run suites through CTest, which supplies built executable paths and uses Xvfb for the OpenGL suite:

```sh
# All host tests:
ctest --test-dir build/debug-linux --output-on-failure

# Simulator suites:
ctest --test-dir build/debug-linux -R '^simulation\.' --output-on-failure
ctest --test-dir build/release-linux -R '^simulation\.' --output-on-failure

# Focus a native unit case without starting the controller:
build/debug-linux/src/simulation/protomate_simulation_tests --gtest_filter='SimulationMachine.*'

# Run an individual Python integration check directly:
python3 -m pytest -q scripts/tests/simulation/test_lifecycle.py --simulator=build/debug-linux/Application
```

CTest's pytest runs write JUnit reports to `build/<preset>/test-results/`. Temporary media and copied executables are isolated per case; process fixtures reap children and close pipes even when assertions fail.

## Firmware profiling

The opt-in `giga-profile` build adds native ThreadX/TraceX recording, DWT scopes, application events, and bounded resource diagnostics on both cores. Trace buffers use dedicated external SDRAM; small accounting/failure state stays internal. Normal builds retain lightweight heap and first-failure diagnostics.

Use `profile arm motion`, exercise the application, then `profile freeze`. `scripts/profile.py` exports frozen native traces, matched ELFs and a combined browser timeline through Atmel-ICE without resetting the board. See the [profiling guide](profiling/README.md) for presets, memory ownership, event semantics, exact commands and measurement limitations. The logic analyzer stays separate from this framework.

## Linux sanitizer checks

Build and run the complete Linux test suite with AddressSanitizer, UndefinedBehaviorSanitizer and leak detection:

```sh
cmake --preset sanitize-linux
cmake --build --preset sanitize-linux
ctest --preset sanitize-linux
```

The test preset enables leak detection. The ThreadX Linux port preserves an alternate signal stack already installed by the sanitizer. Each hosted worker has a protected guard page and an extra 64 KiB for native calls and pthread overhead. Sanitizer builds reserve at least 1 MiB per worker; stack diagnostics still report each thread's configured firmware budget.

Instrumented simulator workflows receive three times the host wall-time wait budget, since geometric queries and rendering run more slowly; simulated time, motion limits and controller deadlines are unchanged. GUI input latency is still recorded, but its 50 ms performance assertion applies only to uninstrumented builds. All interaction, pixel, ownership and shutdown checks remain active.

LeakSanitizer needs permission to inspect process threads; run these tests outside a ptrace-restricted sandbox. These checks exercise simulated hardware; STM32 behavior requires separate hardware validation.

## Static analysis (`clang-tidy`)

Run the configured readability, naming, bug-prone, modernization, performance, static-analyzer and Core Guidelines checks on the application, HAL, runtime, simulator, GIGA network adapter and project-owned Linux ThreadX stack adapter across production Linux and STM32 compilation commands:

```sh
cmake --preset debug-linux
cmake --build --preset debug-linux --target clang-tidy
```

Alternatively, `cmake --preset clang-tidy-linux` followed by `cmake --build --preset clang-tidy-linux` prepares a separate analysis directory. These are explicit analysis targets; normal builds still use GCC without linting.

### Container and environment requirements

The runner requires Docker, Python 3, CMake/Ninja, the project's GCC 16 Arm toolchain (including newlib/libstdc++ headers), and host ncurses/SDL2 development headers. It uses a pinned Pneumo devcontainer image with matching Clang/P2996, `clang-tidy` and reflection headers. Pull it once if not installed:

```sh
docker pull ghcr.io/daleondev/pneumo-devcontainer@sha256:1c10d580f47f4fa402da038896027629ded2d94de4ddd0f382f8a63830fae3e7
```

The container runs without network access, with project sources mounted read-only. Analysis copies of the compilation databases select Clang and reflection flags. Linux analysis uses the image's libstdc++. STM32 analysis uses `--target=arm-none-eabi`, the selected Cortex-M4/M7 and FPU settings and the real Arm toolchain's libstdc++/newlib headers, mounted read-only. Real host ncurses and SDL2 headers are copied into the report directory. Firmware build flags, dependency declarations and application sources are not rewritten.

### Source selection and reflection adaptation

The runner configures private STM32 CMake directories under `<build-directory>/clang-tidy/configurations/stm32-io/` and `stm32-ui/` to obtain the HAL and runtime's actual includes and definitions. Linux and M7 analyses generate their GUI, scene, open62541 and OPC UA standard metadata headers. The container mounts configured `stdexec` headers read-only when FetchContent uses a cache outside the checkout. Separate analysis databases preserve Linux, M4 and M7 contexts for shared sources. Every active production HAL/runtime C/C++ source must have a compilation command (retained unbuilt board implementations are excluded); setup fails if a newly added file is missing from these configurations. Runtime C sources use Clang's C driver without C++ reflection flags. The shared `runtime/startup.cpp` hook uses the main `Application` target's configuration, excluding duplicate test and example compilation commands.

All `test/` and `tests/` directories (unit tests, test helpers, model tests, hardware bench programs), external dependencies and copied `vendor/` sources (including the runtime's GCC source snapshot) are excluded from source selection, header diagnostics and reports. Their real headers are still parsed when required by a production source. Static analysis does not replace GCC builds or hardware tests.

The runner generates `reflection-include/` from the pinned Clang `<meta>` and consteval-type-trait headers. The adapter supplies libstdc++ includes and namespace wrappers, implementing `current_function()` using the declaring scope from the fork's `access_context::current()` intrinsic, including calls through default arguments. Compilation enables P3096 parameter reflection for targets that use reflection, with a constexpr evaluation budget for the full node catalog. STM32 sources are checked against real hardware headers in their ARM context. Pneumo selects its existing Clang reflection workaround by the reflection header instead of the surrounding standard library. Updating the image requires revalidating this adaptation; missing expected header markers fail setup.

### Reflection verifier

The pinned Clang/P2996 revision rejects annotation queries on function parameters and diagnoses its generated expansion-statement declarations as project identifiers. The optional verifier collects parameter annotations across redeclarations in source order, marks the compiler-generated `template for` index and range temporary implicit, and preserves the range's const qualification when selecting its iterator:

```sh
bash scripts/clang-tidy/build-reflection-tool.sh
python3 scripts/clang_tidy.py --strict
```

The first invocation builds LLVM and `clang-tidy` in the project build cache; set `PROTOMATE_STYLE_JOBS` to choose build parallelism. Subsequent invocations reuse the verifier automatically in strict mode. Use `--reflection-verifier <path>` to select a separate build. The runner uses include traces from production compilation commands to identify all reflection-enabled sources that use affected syntax (including through first-party headers) and runs the verifier on those sources and on every primary result with a finding or failure. Both executables load the same style plugin and check configuration. Pass `--clang-tidy <path>` to use the verifier as the primary tool for every source instead.

### Running, output and reports

The runner invokes `clang-tidy` directly for each source without a separate syntax precheck. Each invocation's raw output is printed as it finishes, keeping diagnostics together during parallel runs.

CLI registration uses explicit command namespace reflections, and thread annotations use reflection operations supported by both compilers. Stack and heap tables in `cli/utilities.cpp` use `std::vformat_to` to avoid Clang/libstdc++'s compile-time dynamic-width checking incompatibility; other format strings retain compile-time checking. Blocking compiler errors cannot be disabled with `clang-tidy` check filters. See the [clang-tidy documentation](https://clang.llvm.org/extra/clang-tidy/).

Reports are saved in `<build-directory>/clang-tidy/`:
- `findings.txt`: deduplicated `src/`, `platform/hal/` and `platform/runtime/` diagnostics from fully parsed files.
- `partial-findings.txt`: review-only diagnostics if `clang-tidy` fails to parse a file; normally empty.
- `summary.txt` and `report.json`: coverage, blocked files and their errors.
- Per-context directories with per-source `.log` and `.yaml` files: full diagnostics and suggested replacements. `analysis.json` lists selected commands and databases; `report.json` records each invocation's context, duration, executables used and reflection dependencies that triggered a second pass (preserving primary diagnostics in `.primary.log`). Replacements are **never applied automatically**.

Exit status is `1` for findings in fully parsed files, and `2` for tool failures or when no file can be fully checked. Partial coverage is accepted by default; to require complete coverage:

```sh
python3 scripts/clang_tidy.py --build-dir build/debug-linux --strict
```

### Coding style rules and `protomate-brace-initialization`

Variable declarations must use **direct brace initialization** — for example `double time{0};` and `auto count{10};`. Copy initialization (`double time = 0;`), copy-list initialization (`double time = {0};`) and parenthesized initialization (`double time(0);`) are lint errors. The same policy covers explicit member defaults and constructor member/base initializers. Parameters, range-for variables and lambda init-captures retain their required syntax.

The native `protomate-brace-initialization` clang-tidy check is ported from LabServer's `BraceInitializationCheck.cpp`. The runner loads it with `--load`, including during configuration verification; `.clang-tidy` promotes its diagnostics to errors. Both `modernize-use-default-member-init.UseAssignment` and `cppcoreguidelines-pro-type-member-init.UseAssignment` are explicitly false so suggested member initializers also use braces.

`scripts/clang-tidy/build-style-check.sh` builds the plugin against the **exact Clang/P2996 revision** in the pinned image. The first run downloads that revision's LLVM sources and generates matching headers (requires network access); sources, generated headers and the plugin are cached under `build/clang-tidy-plugin/`. Later unchanged runs reuse the plugin and analysis stays offline. Do not load the plugin into a different Clang version.

Run the native rule's regression fixtures with:

```sh
bash scripts/clang-tidy/test-style-check.sh
# or:
cmake --build --preset debug-linux --target clang-tidy-style-test
```

The plugin emits **no automatic replacements**, because changing constructor syntax can select a different `std::initializer_list` overload or change deduction/narrowing. Use a documented, narrowly named `NOLINT(protomate-brace-initialization)` exception where alternate construction semantics are intentional. Direct `clang-tidy` invocations must load `build/clang-tidy-plugin/protomate-style.so`.

For strict verification of the brace policy alone:

```sh
python3 scripts/clang_tidy.py --build-dir build/debug-linux \
    --checks='-*,protomate-brace-initialization' --strict
```

The full `clang-tidy` target retains every configured check. The native rule recognizes C++26 expansion-loop bindings and ignores compiler-generated range temporaries; declarations inside loop bodies are still checked.

Additional `.clang-tidy` notes:
- Clang 21 uses `GlobalConstant` for global constants including `constexpr`, and `PublicMember` for public fields including ordinary struct fields.
- `tooling.clang_tidy` tests diagnostic classification, source/test/vendor filtering, HAL/runtime inventory, C/C++ commands, target contexts and failure handling without Docker.
- Keep explicit default member initializers in aggregate configuration types, including `{}` for class-type members. [`readability-redundant-member-init`](https://clang.llvm.org/extra/clang-tidy/checks/readability/redundant-member-init.html) is disabled because removing those defaults conflicts with GCC's `-Wmissing-field-initializers` under `-Wextra`. Lint fixes must preserve a warning-free GCC build.
- Cognitive-complexity checks count application control flow, excluding macro expansions. Compiler-generated coroutine diagnostics have narrowly named, commented `NOLINT` markers; the remaining check families stay enabled.
