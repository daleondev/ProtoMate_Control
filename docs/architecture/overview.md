# System and Application Architecture

ProtoMate Control targets the dual-core STM32H747 on the Arduino GIGA R1 WiFi, with a packaged Linux simulator that runs the same two controller applications in separate processes over the firmware inter-core communication (ICC) transport.

## Dual-core split

**M4 runs `io::Application`; M7 runs `ui::Application`.** Each independently linked image owns its `main`, ThreadX kernel, C++ runtime, heap, TLS, threads, message bus, coroutine context and ICC bridge. Common implementations are compiled separately for each core. ICC uses bounded shared-SRAM queues with urgent, normal and background lanes; M7 writes the physical USB-C CDC console.

- **M4 (`io::Application`)** exposes STEP/DIR/enable, reference/diagnostic switches, DM542T/TMC2209 drivers, motor feedback and the future EtherCAT SPI connection. M4 does not mount the internal flash filesystem, though both runtimes include filesystem support.
- **M7 (`ui::Application`)** owns the onboard RGB LED, user button, TouchGFX display/touch HMI, USB-C CDC CLI, OPC UA server, and persistent internal-flash storage mounted at `/flash`.

Motor construction leaves all drivers disabled; initialization, enabling and motion are explicit operations. GUI and OPC UA share `ui::Services`, and all three frontends (HMI, CLI, OPC UA) share the application-owned motion client and job history. See the [HMI guide](../gui/hmi/README.md) and [OPC UA guide](../opcua/README.md).

## Platform layout

| Directory | Responsibility |
| --- | --- |
| `platform/boot/` | Board startup, recovery images, memory protection and GIGA flash partition layout |
| `platform/hal/` | Hardware contracts, drivers, devices, board wiring and core selection; includes the inter-core lane contract |
| `platform/network/` | Wi-Fi/SDIO/NetX networking stack (linked by M7 only) |
| `platform/profiling/` | Optional TraceX/DWT profiling integration |
| `platform/runtime/` | ThreadX integration, C/C++ runtime and filesystem/storage implementations |
| `platform/simulation/` | Linux simulator wire contract, shared memory, HAL mailbox and interrupt handoff |

The GIGA partition header is shared by boot MPU setup and the runtime flash adapter; the partition addresses and erase geometry are defined in one place.

## Application layout

| Directory | Responsibility |
| --- | --- |
| `src/common/` | Shared contracts, motion profiles, application lifecycle concept, ICC bridge and transports |
| `src/io/` | M4 entry point, IO application, motor ownership and motion execution |
| `src/simulation/` | Native hardware process, machine models, independent SDL/OpenGL viewer and tests |
| `src/ui/` | M7 entry point, UI application, CLI, shared GUI, OPC UA server, axis conversion and robot planning |

Each firmware compiles only its own application target, `proto::io` or `proto::ui`. Both use `proto::common`. These are compiled static libraries; their nested `INTERFACE` targets collect sources privately into the owning library. Tests and examples link the compiled libraries so implementation files are compiled once per build. Public include paths start at `src/`, for example `common/icc/bridge/Bridge.hpp` and `io/app/Application.hpp`. Linux builds the same `src/io/main.cpp` and `src/ui/main.cpp` entry points into private executables embedded in the native launcher. Component tests can link the in-process transport when they need both ends in a single test.

## Application lifecycle and threads

The [application concept](../../src/common/app/Application.hpp) enforces `void start()`, `void requestStop()` and `void join()` without inheritance. Construction initializes logging; application workers launch in `start()`. `start()` is one-shot; `requestStop()` is an idempotent thread-safe notification; `join()` waits for completion. Destruction requests a stop and joins. Call `start()`, `join()` and destruction from the lifecycle owner, outside workers.

`runtime::thread::Definition` annotations in each `app/Application.hpp` declare its threads; `app/Application.cpp` defines their entries. [ThreadGroup](../../platform/runtime/ThreadGroup.hpp) creates all workers before releasing them. The ICC worker runs the context; the application worker waits for a stop request, then drains the bridge before stopping its context. Peer shutdown or link failure wakes the application worker. Each application requires a transport; the bridge is a concrete member with no optional execution path.

### Thread priorities and stacks

| Thread in each GIGA image | ThreadX priority (lower is higher) | Stack |
| --- | --- | --- |
| ThreadX timer worker | 0 | Port default |
| `io.iccThread` | 4 | 20 KiB (32 KiB on Linux) |
| `intercore.notify` | 3 | 2 KiB (8 KiB on Linux) |
| `ui.iccThread` | 4 | 32 KiB |
| `ui.cliThread` | 5 | 16 KiB (64 KiB on Linux) |
| M4 motion executor | 1 | 8 KiB (16 KiB on Linux) |
| M4 command/preparation worker | 2 | 28 KiB (24 KiB on Linux) |
| M4 raw motion/homing worker (up to three) | 16 | 10 KiB (16 KiB on Linux) |
| `io.applicationThread` | 3 | 16 KiB |
| `ui.applicationThread` | 6 | 16 KiB |
| Runtime main/application entry | 15 | 8 KiB |
| M4 motion diagnostics | 18 | 6 KiB (8 KiB on Linux) |
| `io.diagnosticThread` (heap/stack service) | 20 | 4 KiB (16 KiB on Linux) |
| `ui.logThread` | 20 | 8 KiB |
| M7 report archive worker | 21 | 8 KiB in private on-chip RAM (32 KiB on Linux) |
| Runtime cleanup/reaper | 31 | 2 KiB |

Priorities belong to separate schedulers; M7 priorities do not preempt M4 work. See [GUI architecture](../gui/architecture.md#workers-ownership-and-shutdown) and [OPC UA architecture](../opcua/architecture.md) for GUI, 3D renderer, touch, Wi-Fi/NetX and OPC UA thread budgets.

ICC is a required part of both applications. The portable bridge and the HAL/runtime transport adapter are separate targets. Reset both cores together; independent core reconnection remains future work.

## Combined controller state and RGB LED

Each application exposes a lifecycle `state()`: `Starting`, `Ready`, `Stopping`, `Stopped` or `Fault` ([shared definition](../../src/common/app/State.hpp)). IO publishes its state on the latest-only `io/controller/state` topic every 100 ms. UI owns [`SystemState`](../../src/ui/app/SystemState.hpp), combining its local state, the received IO state and ICC connection health; `ui::Application::systemState()` returns this snapshot. Refresh uses timers on the existing ICC workers. The CLI command `state` displays the same combined state and LED colour, both controller states, and whether the received IO state is fresh. `help state` describes the command; reading state does not issue an IO request or move motors.

UI displays the combined state on the GIGA's onboard RGB LED:

| Colour | Meaning |
| --- | --- |
| Green | Both applications are `Ready`, ICC is connected and IO state is fresh |
| Yellow (red + green) | Starting, awaiting IO state, or orderly stopping/stopped |
| Red | Application fault, ICC failure, or no IO state for 500 ms while connected |

Blue stays off. Freshness uses UI's receive clock; timestamps need not be synchronized between cores. Fault indications latch until application restart; shutdown cannot clear them. Final topic delivery is best effort, with ICC's orderly goodbye distinguishing normal peer shutdown from communication failure.

These are **controller application states**, not motor readiness or enable indicators. Green does not mean drivers are initialized, motors are referenced, or motion is enabled. Motor telemetry and admission checks remain separate; an LED or lost communication cannot confirm that physical motion has stopped.

GIGA Debug verification checks the LED GPIO levels: green during normal paired operation, yellow after CLI shutdown, and red after halting M4 until a coordinated restart. Shared motor enable remains inactive throughout these checks.

## IO motor controller and dispatcher

[`io::motion::Controller`](../../src/io/motion/Controller.hpp) owns three `StepperMotor` instances, their shared STEP generator and enable output. Drivers and feedback belong to each motor. `initializeDrivers()` configures the drivers and starts the idle timebase; `enable()` verifies readiness before energizing the motors.

Controller move/reference methods preserve independent axis execution and buffering. `stop(id)` stops one motor, `stop()` stops all while retaining torque, and `disable()` also removes enable and invalidates references. Driver faults immediately drop shared enable; a diagnostic worker cancels and joins all motion. Recovery requires explicit initialization and enabling. IO shutdown disables the motors before draining ICC.

Motor settings live in `io/app/Application.cpp`: 1.8° full steps, 16/16/8 microsteps for M1/M2/M3 and placeholder 135° shaft reference coordinates. These shaft placeholders do not supply a calibrated axis or robot configuration. Install the measured machine profile in `/flash/robot.toml` and adjust operator speeds and jog increments under **Settings → Robot → Motion configuration**. The [commissioning guide](../robot/commissioning.md) includes the installer template and a native simulator example.

The motor service dispatcher handles urgent stop/disable requests and telemetry. One bounded command worker (priority 2, 28 KiB ARM stack) executes ordinary services and program preparation; additional ordinary requests return `Busy` while it is occupied. UART verification and initialization run outside the controller admission lock, and enable settling is cancellable. Stop invalidates pending initialization/enable work and queued ordinary requests; only a new explicit command can enable the motors afterwards. Velocity updates enqueue under the admission lock and wait outside it.

## ICC message catalogs and client/server ownership

The shared message catalogs live in `src/common/icc/catalog/`:

- [topics.hpp](../../src/common/icc/catalog/topics.hpp): `Topics`, with `TopicPublisher` annotations.
- [services.hpp](../../src/common/icc/catalog/services.hpp): `Services`, with `ServiceProvider` annotations.
- [actions.hpp](../../src/common/icc/catalog/actions.hpp): `Actions`, with `ActionProvider` annotations.

Both applications register all three catalogs in their constructors using their own IO/UI role:

- `Topics::io_logs`: carries IO log text to UI.
- `Topics::io_motor_state`: publishes all three motor states at up to 20 Hz, including while idle or disabled. Both the bridge and UI subscription use latest-only delivery.
- `Services::io_memory`: provides memory diagnostics.
- `Services::io_motor`: carries initialization, enable, speed and default-setting requests.
- `Services::io_motor_stop`: reserves urgent transport capacity for stop/disable.
- `Actions::io_motor_motion`: carries raw individual moves and homing, with periodic feedback and terminal results.
- `Services::io_trajectory`: handles authoritative snapshots, reservations and bounded program preparation.
- `Services::io_trajectory_control`: uses the urgent lane for batched lease renewal, stop, abort and reservation release.
- `Actions::io_motion`: starts a prepared axis/robot program and retains its lifecycle through cleanup.

Shared motor payloads live in `src/common/motion/Motor.hpp`; compact versioned program packets live in `src/common/motion/Trajectory.hpp`. Both use the existing ICC bridge rather than a separate motion transport.

`motor status` and `motor driver status` read UI's latest snapshot without a service request. Missing telemetry, disconnection and samples older than 500 ms produce explicit errors. Freshness uses UI's local receive clock; the snapshot's IO timestamp is informational, and its increasing sequence rejects duplicate or out-of-order samples. The worker waits 50 ms after publishing; blocking IO or ICC processing can extend the interval. It does not catch up missed publications in a tight loop that would starve diagnostics and logging.

Command replies contain the outcome, `commandGeneration` and operation-specific values (motion defaults or the scheduled speed-change pulse), without copying motor states. Actions still report acceptance and terminal results independently of telemetry.

IO's application worker drives `io::motion::Server`; blocking driver operations and joins stay outside the ICC context. Controller completion callbacks only wake this worker. UI's application worker caches telemetry and dispatches action callbacks for `ui::motion::Client`, retaining its job handles until completion. Services and action admission time out after three seconds; execution uses the requested motion timeout. Lease renewals have a shorter 150 ms service timeout and only one renewal request may be outstanding. No request is automatically retried.

`commandGeneration` rejects submissions overtaken by a stop, disable or initialization. Acknowledgements update UI's generation immediately, so subsequent moves do not wait for telemetry; older snapshots cannot roll it back. IO validates admission against its current state rather than trusting UI's cache. Link shutdown drains IO motion and disables the shared enable before closing its bridge. UI reports uncertain communication outcomes as unknown rather than claiming a stop.

## Diagnostics

Diagnostic snapshots and collection live in `src/common/diagnostics/`. IO's `io::diagnostics::Server` collects them on a dedicated worker; the CLI formats both local and remote results using the same tables. Remote requests have a two-second timeout, participate in UI shutdown cancellation and never fall back to UI measurements on failure.

At most two requests are outstanding at the IO provider. Each response fits one ICC frame and includes up to 32 thread records with names limited to 31 characters; omitted threads and shortened names are identified in the output. Stack usage is sampled/saved usage and a recorded high-water mark, not a continuous measurement. The collection copies thread records under the local ThreadX interrupt lock, without allocation or formatting. In the packaged Linux simulator each controller reports its own allocator and ThreadX threads. Requests for IO diagnostics use ICC on both platforms.

## System reset policy

`reset all` immediately aborts motion and resets the complete GIGA, including both controllers. STEP/enable outputs are inhibited before reset; startup leaves motors disabled and references must be established again. During reset itself, GPIOs are inputs: external STEP pull-downs and the disable-state enable bias remain required. USB CDC disconnects during reboot. This is **not** a controlled stop: use `motion stop` first when deceleration is required.

Individual `reset ui` / `reset io` requests are rejected without any reset. ST does not guarantee CPU-only watchdog reset (RM0399 §9.7.36), and the ICC transport currently requires coordinated startup. In the simulator `reset all` restarts both controller processes with fresh ICC queues. The native plant retains physical shaft positions, media and the current RTC setting.

## Logging

IO's Pneumo sink publishes already formatted records on `io/logs`; UI adds an `[IO]` prefix and writes them directly to the console without logging them again. Original timestamps and levels remain intact. Each record is limited to 384 bytes (longer records end with `[truncated]`), and both the outgoing bridge subscription and UI subscriber retain the newest 16 records. Overflow counters are available through bridge/subscriber statistics; the sink separately counts truncations. Console output runs on a notification-driven UI worker, never in ICC callbacks. On Linux it uses the console broker, including buffering before ncurses starts.

UI installs its own Pneumo sink for all levels before its first startup log. It prefixes local records with `[UI]` and calls `cli::writeLog`, the same output function used by the IO subscriber. Received IO records retain `[IO]` and bypass the local sink. The CLI frontend does not replace either logging route.

M4 installs the IO sink as its default for every severity before its first startup log. On Linux each controller has its own process-wide defaults, just as each GIGA image has its own globals. A plain `pnm::log::error(...)` from any worker retains its core and source location. Shutdown closes the IO sink before stopping ICC and wakes/joins UI's log worker. Logs are best effort and may be discarded at shutdown. These bounds apply to the ICC path; Pneumo's existing asynchronous logger queue is separate. Logging remains a thread-context operation, not an ISR-safe or allocation-free API.

## Error and crash reports

The controller saves one JSON file per admitted event in `/flash/reports/`. The default cutoff is `error`, which includes `critical`. Change it under **Settings → Diagnostics → Reports** and press **Save**, or use the console. The selection persists in `/flash/diagnostics.toml`. Available levels are `off`, `trace`, `debug`, `info`, `warn`, `error` and `critical`.

```text
clock status
clock set 2026-12-05T12:00:00Z
reports level warn
reports status
reports list
reports show 1
```

Set the GIGA clock to the actual UTC time during commissioning. If the RTC loses backup power, `clock status` shows `UTC unsynchronized` until the next `clock set`. Previously saved reports keep their original timestamps. Filenames use UTC when the RTC has been set and uptime otherwise. Each report includes its originating core, boot and event identifiers, build ID, uptime, message, and available source file, function, line, column and execution context. Use the numeric ID from `reports list` with `reports show`. The same commands work in the simulator and access its emulated flash. Setting the simulator clock affects only that run.

M7 writes ordinary reports from a dedicated worker. It can queue 16 events, write four in a burst, and replenish one write per minute. At most 32 reports and 64 KiB of report content are retained, with 32 KiB reserved for other files. The oldest managed reports rotate first. Check `reports status` for pending writes, drops, truncation and storage failures when diagnosing a busy controller.

On the GIGA, software panics and Cortex faults use a separate emergency journal even with the log cutoff set to `off`. Each core has a reserved internal flash sector. A fault handler writes a bounded record and a final commit word before parking. M7 imports committed records into the archive and acknowledges them after publication. A power cut before the commit can lose the current fault.

On the GIGA, `reports status` also shows `crash_m4` and `crash_m7`. Each should read `armed`. An `unavailable` journal also appears on the Reports screen and means that core could not reserve an empty slot at boot.

For each deployed firmware pair, keep `images/manifest.json`, `io-controller.elf` and `ui-controller.elf` together. Match the report's `build_id` to the manifest's `pair_id`, then resolve the saved hex PC with:

```sh
arm-none-eabi-addr2line -f -C -e io-controller.elf <pc>
# or for M7:
arm-none-eabi-addr2line -f -C -e ui-controller.elf <pc>
```

In `fault.flags`:
- bit 0 marks a valid exception frame
- bits 1 and 2 mark `BFAR` and `MMFAR`
- bit 3 marks verified UTC
- bit 4 marks truncated text

On the motor-disconnected GIGA, cold-start qualification recovered both debugger-injected faults after their commit words were verified and power was removed. Both saved PCs resolved to the injected instructions. A subsequent Release update preserved the reports and saved new startup records from both cores. The archive worker used 5,544 of its 8,188 usable stack bytes during that startup check.

## Archived reference code

Local archived reference material (when present under the gitignored `backups/` directory, e.g. `backups/application/README.md`) preserves earlier control/CLI implementations, retired hardware notes, bench programs and wiring; none of these are build targets.
