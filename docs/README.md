# ProtoMate Control Documentation

Documentation for the ProtoMate 3-axis SCARA robot controller firmware (Arduino GIGA R1 WiFi / STM32H747) and native Linux simulator.

## Structure

| Folder | Contents |
| --- | --- |
| [`architecture/`](architecture) | Dual-core application architecture, HAL, ICC messaging and motion/CLI reference |
| [`development/`](development) | Toolchain setup, CMake/coroutines, testing, sanitizers, `clang-tidy` and profiling |
| [`gui/`](gui) | TouchGFX HMI guide, layout rules, screenshots and TGX 3D renderer architecture |
| [`hardware/`](hardware) | Arduino GIGA bring-up, memory maps, SWD flashing, FSoE supervisor notes and datasheets |
| [`opcua/`](opcua) | OPC UA frontend guide, memory/ownership architecture, generated nodes and frozen schema |
| [`robot/`](robot) | SCARA CAD models, measured geometry, commissioning guide, profiles and visual assets |

## Quick links

### Architecture & Subsystems
- [System & Application Architecture](architecture/overview.md)
- [Motion Control, Planning & CLI Reference](architecture/motion.md)
- [Inter-Core Communication (ICC)](architecture/icc.md)
- [HAL Architecture](architecture/hal.md)
- [Motion Executor Contract](../src/io/motion/EXECUTOR.md)
- [ThreadX C/C++ Runtime](../platform/runtime/README.md)

### Interfaces & Simulation
- [Robot HMI Guide](gui/hmi/README.md) · [Layout](gui/hmi/layout.md) · [GUI & 3D Renderer Architecture](gui/architecture.md)
- [OPC UA Frontend](opcua/README.md) · [Architecture](opcua/architecture.md) · [Node Reference](opcua/nodes.md)
- [Native Linux Simulator](../src/simulation/README.md)

### Hardware, Robot & Development
- [Arduino GIGA Hardware, Boot & Bring-Up](hardware/giga-bringup.md)
- [LAN9255 SAM E53 FSoE Supervisor (Future Work)](hardware/fsoe-supervisor.md)
- [Hardware Datasheets & Reference Manuals](hardware/datasheets)
- [Robot Commissioning](robot/commissioning.md) · [Geometry](robot/geometry.md) · [Visual Assets](robot/visuals/README.md)
- [Development, Testing & Linting](development/setup-and-testing.md) · [Firmware Profiling](development/profiling.md)
