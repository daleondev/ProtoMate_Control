# ProtoMate Control

Dual-core C++26 robot controller firmware and full-system Linux simulator for the **ProtoMate 3-axis SCARA robot**, targeting the **Arduino GIGA R1 WiFi (STM32H747)**.

![ProtoMate Robot HMI — Home screen in the native Linux simulator](docs/gui/hmi/screens/home-referenced.png)

## Highlights

- **Dual-core STM32H747 firmware:** Cortex-M4 (`io::Application`) owns deterministic STEP/DMA pulse generation, driver admission, reference/fault switches and local stopping; Cortex-M7 (`ui::Application`) runs kinematics, motion planning, persistent FileX storage and user frontends.
- **Three unified frontends** sharing one motion client, planner and job history:
  - **TouchGFX 3D HMI** (1024×600 touchscreen & Linux SDL window) with an interactive 3D SCARA viewport, axis/Cartesian jogging, move targets, job history, alarms and diagnostics.
  - **Interactive CLI** over USB-C CDC (or local terminal) with a FileX shell, raw motor/axis/robot commands, memory inspection and crash reports.
  - **OPC UA server** (`open62541`, `urn:protomate:control:v1`) over an on-board WPA2 Wi-Fi hotspot or simulator loopback, gated by local permission and heartbeat-supervised control leases.
- **Native Linux simulator:** A single packaged executable launches separate M4 and M7 controller processes alongside an OpenGL 3D robot viewer with CAD-derived kinematics, virtual DM542T/TMC2209 drivers and mesh-collision home switches.

## Interface Overview

![ProtoMate HMI screens: overview, axis jog, Cartesian control, diagnostics, alarms and network entry](docs/gui/hmi/screens/modern-overview.png)

## Architecture

```mermaid
flowchart LR
    subgraph M7["Cortex-M7 · ui::Application"]
        HMI["TouchGFX 3D HMI"]
        CLI["USB-C CDC CLI"]
        OPCUA["OPC UA Server"]
        PLAN["Motion Client & Planner"]
        HMI & CLI & OPCUA --> PLAN
    end

    subgraph M4["Cortex-M4 · io::Application"]
        EXEC["Motion Admission & Executor"]
        STEP["TIM2/DMA STEP & Drivers"]
        EXEC --> STEP
    end

    PLAN <-->|"Shared-SRAM ICC\n(Urgent / Normal / Background)"| EXEC
    STEP --> HW["SCARA Mechanics\n(or Native Linux Plant)"]
```

### Repository layout

| Path | Description |
| --- | --- |
| [`src/common/`](src/common) | Shared contracts, motion profiles, application lifecycle and ICC bridge |
| [`src/io/`](src/io) | M4 IO application, motor ownership and real-time motion executor |
| [`src/ui/`](src/ui) | M7 UI application, TouchGFX HMI, 3D renderer, CLI, OPC UA server and planner |
| [`src/simulation/`](src/simulation) | Native Linux plant simulator, CAD collision sensors and OpenGL viewer |
| [`platform/`](platform) | Bootloaders, HAL, ThreadX/FileX C++ runtime, Wi-Fi/NetX stack and profiling |
| [`hardware/`](hardware) | KiCad projects for the [motor perfboard](hardware/perfboard/README.md) and [display adapter](hardware/display/README.md) |
| [`scripts/`](scripts) | Programming, serial TUI, OPC UA client, profiling and hardware check tools |
| [`docs/`](docs/README.md) | Architecture, hardware bring-up, HMI, OPC UA, commissioning and development docs |

## Installation & Setup

Clone the repository with all submodules:

```sh
git clone --recurse-submodules <repository-url>
cd ProtoMate_Control

# Or update an existing checkout:
git submodule update --init --recursive
```

### Option 1: VS Code Devcontainer (Recommended)

Open the repository in VS Code and choose **Dev Containers: Reopen in Container** using the **ProtoMate · Arduino GIGA R1 WiFi · GCC 16** configuration. It provides an Arch Linux environment preconfigured with GCC 16, Arm GCC 16, CMake, Ninja, OpenOCD, Arm GDB, SDL2, ncurses, Assimp, Ruby/Nokogiri, `rsvg-convert`, Xvfb, `sigrok-cli` and the isolated Python environment (`/opt/protomate-venv`).

### Option 2: Native Linux Host

Install the required toolchain and libraries (Arch Linux package names shown in parentheses):

- **Build & compilers:** CMake ≥ 3.22 (≥ 3.24 for `--fresh`), Ninja, Git, `patch`, **GCC 16** (`gcc`), **Arm GCC 16.1/16.2 + Newlib** (`arm-none-eabi-gcc`, `arm-none-eabi-newlib`), OpenOCD, Arm GDB
- **Simulator & GUI libraries:** `ncurses`, `sdl2` (or `sdl2-compat`), `assimp`, `glm`, `libepoxy`
- **TouchGFX asset tools:** Ruby with ERB & Nokogiri (`ruby`, `ruby-erb`, `ruby-nokogiri`), `librsvg`
- **Python 3** with dependencies from [`scripts/requirements.txt`](scripts/requirements.txt):

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r scripts/requirements.txt
```

See [Development Environment & Build Details](docs/development/setup-and-testing.md) for host/container switching notes and TouchGFX SDK details.

## Quick Start: Linux Simulator Demo

Build and launch the native Linux simulator with the nominal CAD demo profile and persistent simulated flash storage:

```sh
cmake --preset debug-linux
cmake --build --preset debug-linux
./build/debug-linux/Application --demo-profile --media-dir ./sim-media
```

This opens the **TouchGFX HMI window**, the **OpenGL 3D robot plant viewer**, and an **interactive controller CLI** in your terminal (pass `--headless` to omit the 3D plant viewer).

### Try it from the CLI (or directly in the HMI)

```text
# Check controller health and mounted storage
state
ls

# Initialize drivers, enable motors and run full SCARA homing
motion init
motion enable
robot home

# Move individual axes or coordinated robot poses
axis move shoulder -15 --speed 20
axis jog z -1 --duration 1
robot moveto joints 30 -30 10 --speed 0.25
robot move point -10 10 0

# Inspect running or completed jobs and stop safely
motion jobs
motion stop
motion disable
```

In the HMI, you can also click **Initialize → Enable → Reference robot**, drag to orbit the 3D view, jog axes or Cartesian coordinates under **Move**, or connect an OPC UA client to `opc.tcp://127.0.0.1:4840`.

## Building & Flashing for Arduino GIGA R1 WiFi

Build both M4 and M7 firmware images together:

```sh
cmake --preset giga-debug       # or giga-release for optimized firmware
cmake --build --preset giga-debug
```

Connect an **Atmel-ICE** to the GIGA SWD header (with board powered via USB-C and **motor power disconnected**), create the required one-time factory backup, verify external memory and flash the matched image pair:

```sh
python3 scripts/giga_program.py probe
python3 scripts/giga_program.py backup
python3 scripts/giga_program.py memory-test
python3 scripts/giga_program.py flash --build build/giga-debug
```

Open the interactive USB-C CDC console on the host:

```sh
python3 scripts/serial_tui.py /dev/ttyACM0
```

To connect over OPC UA, join the controller's WPA2 hotspot shown under **Settings → Network → Show key** and open `opc.tcp://192.168.4.1:4840`. Full wiring, memory layout, debugging and commissioning steps are in [Arduino GIGA Bring-Up](docs/hardware/giga-bringup.md) and [Robot Commissioning](docs/robot/commissioning.md).

## Testing & Verification

```sh
# Run the full host CTest suite (unit, ICC, GUI and native simulator tests)
ctest --test-dir build/debug-linux --output-on-failure

# Run the suite with AddressSanitizer, UndefinedBehaviorSanitizer and LeakSanitizer
cmake --preset sanitize-linux
cmake --build --preset sanitize-linux
ctest --preset sanitize-linux

# Run static analysis across Linux, M4 and M7 production contexts (requires Docker)
cmake --build --preset debug-linux --target clang-tidy
```

See [Development, Testing & Linting](docs/development/setup-and-testing.md) for focused test filters, sanitizer details, profiling and clang-tidy options.

## Project Status & Safety Notice

> **Note:** ProtoMate Control is a hobby robotics project and makes **no safety certification or SIL/PL claims**. The software Stop button is not a physical emergency stop. Always keep motor power disconnected during initial flashing and electrical verification, and fit the specified external STEP pull-downs and enable pull-up before powered operation.

- **Verified:** Dual-core QSPI/SDRAM boot, persistent internal-flash FileX storage, USB-C CDC CLI, ICC messaging, TouchGFX HMI rendering, OPC UA v1 schema/monitoring, full Linux simulation workflows (including ASan/UBSan), clang-tidy across all production contexts, and motor-disconnected GIGA STEP/analyzer captures.
- **Pending / Future work:** Powered mechanical commissioning with calibrated `/flash/robot.toml`, physical display/touch panel bring-up, long-duration remote-motion qualification over Wi-Fi, executable straight-line/blended toolpaths, and the [LAN9255 SAM E53 FSoE supervisor](docs/hardware/fsoe-supervisor.md).

## Documentation

Browse the full [documentation index](docs/README.md), or jump directly to a topic:

### Architecture & Subsystems
- [System & Application Architecture](docs/architecture/overview.md) — dual-core split, lifecycle, RGB LED state, diagnostics, logging, crash reports and thread budgets
- [Motion Control, Planning & CLI Reference](docs/architecture/motion.md) — `motor`/`axis`/`robot`/`motion` commands, homing, limits, previews and serial TUI
- [Inter-Core Communication (ICC)](docs/architecture/icc.md) — reflected catalogs, lanes, wire protocol, heartbeats and failure semantics
- [HAL Architecture](docs/architecture/hal.md) — driver/device/board/core layers, compile-time core catalog and architecture checks
- [ThreadX C/C++ Runtime](platform/runtime/README.md) — ThreadX, Newlib/FileX POSIX layer and libstdc++ integration

### Interfaces & Simulation
- [Robot HMI Guide](docs/gui/hmi/README.md) · [Layout](docs/gui/hmi/layout.md) — touchscreen operation and layout rules
- [TouchGFX GUI & 3D Renderer Architecture](docs/gui/architecture.md) — SDK/assets, LTDC/DMA2D, ST1633i touch, SDL bridge and TGX `scene3d`
- [OPC UA Frontend](docs/opcua/README.md) · [Architecture](docs/opcua/architecture.md) · [Node Reference](docs/opcua/nodes.md) — Wi-Fi hotspot, UCUM units and client contract
- [Native Linux Simulator](src/simulation/README.md) — CLI flags, CAD physical profile, virtual TMC2209 and collision switches

### Hardware, Commissioning & Development
- [Arduino GIGA Hardware, Boot & Bring-Up](docs/hardware/giga-bringup.md) — clocks, pinouts, memory maps, internal flash storage, SWD flashing, GDB and bench gates
- [Robot Commissioning](docs/robot/commissioning.md) · [Geometry](docs/robot/geometry.md) — calibrating `/flash/robot.toml` and CAD geometry report
- [Motion Executor](src/io/motion/EXECUTOR.md) — real-time execution architecture and ownership contract
- [Development, Testing & Linting](docs/development/setup-and-testing.md) · [Firmware Profiling](docs/development/profiling.md) — build flags, sanitizers, `clang-tidy` and TraceX/DWT profiling
- [Hardware PCBs: Motor Perfboard](hardware/perfboard/README.md) · [Display Adapter](hardware/display/README.md)
- [Future Work: LAN9255 SAM E53 FSoE Supervisor](docs/hardware/fsoe-supervisor.md)

## Third-Party Components

This repository integrates third-party libraries under their respective licenses, including:
- **TouchGFX 4.27.0** (`external/touchgfx`) — ST SLA0048 and third-party terms (see [`external/touchgfx/README.md`](external/touchgfx/README.md) and [`Package_license.html`](external/touchgfx/Package_license.html))
- **TGX v1.1.4** (`external/tgx`) — LGPL-2.1 (see [`external/tgx/LICENSE`](external/tgx/LICENSE))
- **open62541**, **Eclipse ThreadX / FileX / LevelX / NetX Duo**, **STM32CubeH7**, **Pneumo** and **stdexec**
