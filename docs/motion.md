# Motion Control, Planning and CLI Reference

M7 owns the motion client, bounded job history, axis conversion and robot planning. M4 owns admission, driver state, execution and local stopping. CLI commands are asynchronous: a returned job ID means submitted; `motion jobs <id>` reports IO acceptance and the eventual result. Returning to the prompt does not cancel a move.

## Motion API: motors, axes and robot

| Control | Units | Commands |
| --- | --- | --- |
| `motor` | Shaft degrees / rpm | Raw moves, homing, dynamics and buffering |
| `axis` | Axis 1/2 degrees; Axis 3 mm | `status`, `move`, `moveto`, `home`, `jog`, `stop` |
| `robot` | Joint coordinates or Cartesian mm | `status`, `home`, `move joints`, `moveto joints`, `move point`, `moveto point`, `stop` |
| `motion` | Shared lifecycle/jobs | `init`, `enable`, `disable`, `status`, `jobs`, `wait`, `cancel`, `stop`, `abort` |

`motion init` leaves drivers disabled. Initialize and enable explicitly, then home before absolute/axis/robot motion. Both targets create an uncommissioned `/flash/robot.toml` on blank media. Axis and robot motion require a validated profile matching the IO hardware fingerprint. On Linux, pass `--demo-profile` to install the nominal CAD/simulator profile over an absent or untouched template; an operator-edited file takes precedence. **Settings → Robot** displays the active profile and any loading error. See the [commissioning guide](robot/commissioning.md).

Examples after homing:

```text
axis move shoulder -5 --speed 10
axis jog z -1 --duration 1
robot moveto joints 30 -30 10 --speed 0.25
robot move point -1 -1 0
motion jobs
motion wait 4 --timeout 10
motion cancel 4
```

### Dynamics, interpolation and family exclusion

Axis dynamics are deg/s, deg/s², deg/s³ or mm/s, mm/s², mm/s³. Zero/omitted values select configured defaults. Robot `--speed`, `--accel`, `--decel` and `--jerk` are factors of configured limits in `(0, 1]`; zero selects defaults. Speed defaults to `0.25`. Cartesian point moves interpolate **joints**, so their TCP paths can curve. Straight Cartesian paths remain previews; blending, live override and hold/resume are not exposed as executable robot features.

M4 atomically excludes command families. Raw motor commands can coexist under existing per-motor buffering rules; axis jobs may run on separate axes; a robot job reserves all three. Families cannot mix. Reservations start before executable planning and last through deceleration and cleanup. Busy results identify the owner. Configuration/state revisions are checked again before starting; stale plans emit no pulses. Read-only status and previews remain available.

`motion jobs` retains 32 execution records. Waiting explicitly does not transfer ownership; a wait timeout leaves the motion running. `axis stop` also stops the whole group if that axis belongs to a robot job. Axis/robot stops decelerate with holding torque retained. Raw `motor stop` remains an immediate abort; abort and disable invalidate affected references. No stop or reconnect resumes motion.

### Limits, deadlines and brake construction

The configured ceiling is **6,250 pulses/s on each axis**, with microsteps **16 / 16 / 8**. Joint/point moves share one normalized profile and one scaled stopping-progress profile. Endpoints are quantized once, and completely zero moves do not arm outputs. Finite programs, including stopping continuations, are limited to **90 seconds**. Continuous jog uses rolling timing toward the actual soft-limit boundary; the default timed jog requests deceleration after one second.

Two deadlines serve different purposes:
- **UI ownership lease:** **250 ms**, renewed in one batch every **50 ms**. UI loss selects an already installed brake on M4.
- **Local M4 execution maintenance:** **40 ms** renewal and **80 ms** committed frontier. The execution worker still services refills and stops every millisecond; its local keepalive remains 40 ms.

An M4 execution failure invokes the hardware guard and invalidates uncertain references; it is not a guaranteed controlled stop.

The Linux workflow exercises the native simulated plant through the production CLI, ICC and controller. Brake construction preserves the incoming state and accepts only binary64 roundoff at acceleration limits (eight machine epsilons, relative to the limit). Exact captured-input, phase-boundary, scaling and out-of-limit regressions cover this numerical boundary.

## Robot planning and execution

`src/ui/motion/Robot` owns one asynchronous M7 planning worker for executable axis/robot requests and independent previews. Executable joint and Cartesian point commands compile into one compact normalized profile with signed per-axis pulse counts. M4 validates the reservation, hardware configuration, relevant state revisions and limits before binding outputs or accepting the execution action. The three axes share progress and a scaled stopping profile.

A Cartesian point command selects a destination and follows joint interpolation; its TCP path may curve. Straight Cartesian paths use bounded adaptive quintic subdivision for previews only. Preview certification reports numerical path approximation separately from step quantization; neither establishes mechanical accuracy. Blends, live override, hold/resume and continuous toolpath execution remain future work.

The physical controller loads calibrated transmissions, limits, homing coordinates and geometry from its commissioned profile. On blank media both targets install the uncommissioned template. The Linux `--demo-profile` option supplies the nominal plant profile for motion exercises. The `180` and `archived` fixtures provide additional models for previews. The touchscreen saves operating settings for the active profile to `/flash/motion.toml`.

### Homing, limit switches and neutral pose

Homing seeks **backward on Axis 1/2 and forward on Axis 3**. Direction is part of the IO capability fingerprint; UI configuration must agree. It rejects an already-active switch, seeks contact, releases, slowly re-latches, then backs clear again. The slow latch establishes the reference coordinate; the final release displacement is counted normally. Debounce and the overall timeout apply to every phase. Failed/cancelled stages remain unreferenced.

There is no cam-side tracking. Outside homing, either rotary cam activating its switch immediately inhibits the shared enable. Worker cleanup aborts all motion and invalidates all references. Clear the switch/check wiring, initialize the drivers, enable, and reference again. Clearing the input or re-enabling alone does not restore ordinary raw-motion permission. Cancelling homing while a switch remains pressed also invokes the hard-limit shutdown, without waiting for another GPIO edge. Active switches also prevent enabling. A timeout is not a calibrated travel-limit measurement.

Full `robot home` owns all axes while it references them in the commissioned order, then returns each axis in the same order to its neutral position. The default native simulator uses **Axis 3 → Axis 1 → Axis 2** and a bent neutral pose of **Axis 1 = 0°, Axis 2 = −60°, Axis 3 = 15 mm**. Each joint uses its configured neutral-return speed and its commissioned acceleration, deceleration and jerk limits. Completion is reported only after arrival; stopping/cancellation prevents later stages. Individual axis/raw homing only references and releases its switch. Physical robot configuration must supply a verified neutral pose before full robot homing is available; simulator coordinates are not physical calibration.

Native rotary contact geometry uses the actual two-cam bodies extracted from the CAD, not the coarse whole-link collision hulls. Nominal actuation bounds are Axis 1 **−105.588° / +113.460°**, Axis 2 **−102.911° / +114.666°**. Operational soft limits sit inside these contacts, halfway between each actuation/release coordinate; homing retains the separate contact datum. See the [simulator contact model](../src/simulation/README.md) for assumptions.

### Previews and memory budgets

```text
robot preview joints 10 80 40 --fixture 180 --start-shoulder 0 --start-elbow 68.7549354 --start-z 30
robot preview point 235 178 35 --fixture 180 --start-shoulder 0 --start-elbow 68.7549354 --start-z 30
robot preview linear 235 178 35 --fixture 180 --start-shoulder 0 --start-elbow 68.7549354 --start-z 30
robot jobs 1
robot cancel 1
```

`robot jobs` / `robot cancel` address preview jobs. Executable commands use `motion jobs` / `motion cancel`, including commands submitted through the raw motor interface. The preview history has 64 records; execution history has 32. Previews require an explicit starting pose and report duration, selected elbow branch, requested/quantized endpoint, approximation and quantization budgets, dynamic bounds and storage consumption. Cancelling a preview interrupts its inspection and numerical work; no preview generates STEP output.

The M7 planner runs at priority 15 with a dedicated 24 KiB DTCM stack and a 256 KiB POD arena in UI SDRAM. Planning state and execution history reuse this reserved arena; new motion buffers do not depend on the general UI heap. M4 uses one execution worker and a shared nine-slot profile pool for one coordinated group or three independent axis groups. Driver operations and preparation run outside ICC dispatch. Initial profile compilation releases the controller lock; final binding rechecks admission before hardware changes.

The versioned `io_trajectory` contract supports authoritative inspection, reservation and finite/jog/homing preparation. Its capability snapshot advertises the implemented coordinated executor. Urgent controls renew ownership or stop work; `io_motion` owns accepted execution through its terminal result. The older segmented upload/session model remains algorithm-test infrastructure and is not the executable Cartesian toolpath API.

Raw/homing worker stacks are reserved once at motor construction, at 10 KiB each on M4. A worker joins before reusing its stack, so repeated commands do not need large allocations from a fragmented heap. Command preparation has 28 KiB; the execution worker has 8 KiB. Cold worker admission and exception diagnostics live in `StepperMotorCommands.cpp`, outside the instruction-RAM execution path. Incoming ICC actions retain only their actual encoded feedback/result bytes, with the same 2,048-byte frame limit and terminal retention until acknowledgement. They do not reserve two maximum-size frames for every pending action.

### Verification status and workflows

| Capability | Current implementation and verification |
| --- | --- |
| Conversions, FK/IK and previews | Implemented; host mathematical and API coverage |
| Family exclusion, reservations and jobs | Implemented; controller and simulator regressions |
| Independent axes and coordinated joint/point moves | Connected through production CLI/ICC to the executor; native simulator workflows pass |
| Sequential homing, timed/continuous jog and controlled stops | Implemented; simulator checks include homing → stop → homing and group stopping |
| Cartesian lines, blends, lookahead, hold/resume and override | Preview/numerical infrastructure only; executable features remain future work |
| GIGA application qualification | The complete short application workflow passes with M4 SDRAM code, including buffered raw moves and independent-axis overlaps. QSPI execution is not qualified; normal firmware now also uses SDRAM for ordinary M4 code. No full-rate or endurance acceptance claimed |
| Powered mechanics | Pending physical calibration and commissioning |

The current motion review has separate software and electrical results. Short motor-disconnected analyzer captures pass for raw commands (**18/18/9 pulses**), coordinated completion (**400 per axis**) and controlled stopping (**266 per axis**). HIGH time is 120–121 samples at 24 MHz; coordinated rising-edge skew is at most one sample. Physical ENABLE remains inactive throughout. These captures peak near 711 pulses/s and do **not** qualify the configured 6,250-pulse/s ceiling.

Key fixes verified in the motion review include:
- The concurrent jog/independent-axis ICC failure: the M4 urgent sender previously exhausted the heap allocating a 4,228-byte temporary coroutine for another outgoing frame. Each sender now reuses one persistent frame allocated at startup. Heartbeat, ownership and motion deadlines are unchanged.
- Overall homing deadline, preparation-version validation, interrupted-wait wakeup race, telemetry waiting on raw startup's command lock, native display-mutex preemption deadlock, and unnecessary peak allocation when STEP scratch storage grows. Preparation/start failures retain their stage and allocation failures report capacity exhaustion.
- The native simulator reads its commissioned configuration from FileX. Its clock waits for interrupt-woken controller work to suspend before advancing the next event, and simulated display refresh uses that same clock, preventing instrumentation overhead from starving homing behind repeated periodic wakeups.

The ordinary interaction objective remains approximately **200 ms to start changing motion**, not to reach rest. Current captures establish pulse behavior, not a worst-case admission/stop-onset bound or maximum-rate endurance. Complete native motion workflows pass with ASan/UBSan, including homing → stop → homing and checks for unwanted seek pulses after switch contact. This functional simulation does not qualify hardware scheduling or timing. Clang-tidy is clean across all 430 production compilation contexts (Linux, M4 and M7), with no parse blockers; unit tests remain excluded.

Verification (2026-11-08): 13 targeted Release/Linux suites pass, including `simulation.hmi`, `simulation.motion_api` and `simulation.integration`. They cover neutral arrival against native plant state, cancellation/ownership, both cams, final switch release, hard-limit inhibition of concurrent motors and recovery that requires re-referencing. GIGA M4/M7 Debug and Release compile/link cleanly. These changes have not been flashed or tested with powered mechanics; physical calibration remains unset.

See the [current motion review](motion-current-state/review.md) for firmware identities, capture results and remaining physical qualification, and [executor architecture and verification](../src/io/motion/EXECUTOR.md).

Run the complete simulator workflow with:

```sh
python3 -m pytest scripts/tests/simulation/test_motion_api.py --simulator build/debug-linux/Application
```

The workflow checks independently observed simulated joint/TCP coordinates, concurrent axes, quantized endpoints, timed/continuous jog, command-family rejection, controlled group stopping, explicit waits and bounded execution history.

The motor-disabled electrical fixture runs:

```sh
python3 examples/giga_motion_api_test/verify.py --output <new-directory>
```

This additionally checks concurrent raw workers, buffered/blended successors, live speed changes and diagnostics while motion is active. Run it after a fresh board reset: its synthetic homing timeout is sized for the initial fixture pose. The fixture defines a neutral pose at 69°, 69°, 19.9 mm and starts 256 pulses away from its synthetic contacts, allowing cancellation before contact. These are test coordinates, not physical calibration. Both fixture and normal firmware presets select M4 SDRAM code placement; QSPI holds the persistent images, and STEP/IRQ call paths remain in internal instruction SRAM. These checks do not qualify ordinary M4 execution from QSPI.

Use `capture.py --raw --output <new-directory>` for independent raw STEP counts; that relative-motion test needs no homing. Add `--raw-degrees 90` to exercise full initial DMA buffers (800/800/400 pulses). Raw startup computes relative edges in bounded batches with interrupts available and samples the arm origin after filling. Publication rechecks cancellation and axis revision, so slow initial preparation neither consumes the requested lead nor masks active-axis refill interrupts. The hardware arm check still rejects insufficient lead during publication; no deadline was relaxed.

Standalone STEP benchmarks and preview captures remain useful subsystem evidence, but cannot substitute for the integrated GIGA motion tests. Powered mechanical acceptance requires calibrated limits and transmissions.

## CLI and interactive console

`src/ui/cli/` contains the annotation-based parser, filesystem and utility commands, Linux terminal frontend and direct motor commands. Registration uses `ui::cli::register_commands` with a parser owned by the CLI thread. Each command module has its own per-parser `std::call_once` guard. Motor callbacks use the application-owned `ui::motion::Client`; only IO owns the physical controller.

M7 exposes the CLI through **USB-C CDC** (no UART bridge). Use `help` or `help <command>`. Available commands include:

- Filesystem & shell: `pwd`, `cd`, `ls`, `touch`, `mkdir`, `rmdir`, `rm`, `cp`, `mv`, `cat`, `echo`, `grep`
- System & diagnostics: `time`, `stack`, `heap`, `state`, `clock`, `reports`, `reset`
- Peripherals & networking: `display`, `network`, `opcua`
- Motion: `motor`, `motion`, `axis`, `robot`

Quoting, wildcard expansion, pipes and `>`/`>>` redirection are supported — for example, `echo "hello world" | grep world` and `time "heap io"`.

`heap ui` / `stack ui` inspect UI locally; `heap io` / `stack io` request IO's memory diagnostics through the `io/memory` ICC service. The controller argument is required. `time` measures execution on UI, including any remote round-trip wait.

The Linux simulator and GIGA use the same FileX shell. It starts in `/flash`, so `ls` lists the controller's flash files, including `robot.toml`. Use `ls /` to see the mounted volumes and `cd /sd` to browse a mounted SD card. On GIGA, `/flash` is persistent internal-flash storage; see [persistent files in internal flash](hardware/giga-bringup.md#persistent-files-in-internal-flash) for capacity and behavior.

### Raw motor commands

Motor commands use **motor-shaft degrees and rpm for all three motors**, including M3. `motor` prints a guide; `help motor move` lists annotated options.

```text
motor driver init
motor enable
motor move m1 -90 --speed 5
motor jobs
motor status m1
motor stop m1
motor disable
```

- `motor status [m1|m2|m3|all]` — commanded position/velocity, feedback and reference state.
- `motor driver status [motor|all]` — driver readiness, alarms and latched faults.
- `motor driver init` — initializes/recovers drivers and the STEP timebase while disabled.
- `motor enable` / `motor disable` — operate the shared enable; disabling stops work and invalidates references.
- `motor move <motor> <degrees> --speed <rpm>` — submits a relative move.
- `motor moveto <motor> <degrees> --speed <rpm>` — requires successful homing.
- `motor home <motor> [--seek 5] [--latch 0.5] [--timeout 30]` — seeks, releases, slowly re-latches and finally releases the switch again, retaining the coordinate established at the latch.
- `motor speed <motor> <rpm>` — replans the uncommitted remainder of an active move. Can be rejected once all remaining pulses are already scheduled.
- `motor defaults <motor> [--accel <deg/s²>] [--decel <deg/s²>] [--jerk <deg/s³>]` — reads/updates idle motor defaults in RAM.
- `motor stop [motor|all]` — aborts the selected motor and its buffered successor while retaining holding torque and invalidating its reference. Other independent motors continue; targeting a current robot group aborts that whole group.
- `motor jobs [id]` — uses the shared execution-job registry. `motion jobs [id]` shows all command families; returning from a CLI command does not cancel its job.

Moves accept `--accel`, `--decel`, `--jerk` (zero selects the motor default), `--timeout` (seconds, zero means unlimited) and `--buffer` (`aborting`, `buffered`, `blending-low`, `blending-previous`, `blending-next`, `blending-high`). A motor can have one queued successor. A configured default jerk of zero selects a trapezoid. `accepted` includes queued/executing work; only a terminal result confirms its outcome. INDEX feedback is labelled as a pseudo measurement of driver phase.

### Interactive terminal and serial client

The Linux simulator and `python3 scripts/serial_tui.py /dev/ttyACM0` open the same style of interactive console. Omit the port to open the serial port picker. The serial client requires `pyserial` and, on Windows, `windows-curses`.

- **Enter** submits the edited line. **Up/Down** browse history and restore the draft.
- **Left/Right** move the cursor. **Home/End** or **Ctrl-A/E** move to either end. **Backspace** and **Delete** erase one character. **Ctrl-U/K** erase to the start/end.
- **Mouse wheel** scrolls three transcript rows per notch. **PgUp/PgDn** scroll half a screen. Scroll to the bottom to follow new output. **Ctrl-L** redraws the console.
- **Ctrl-C** closes the console. **Ctrl-D** closes it when the input is empty, or deletes the character under the cursor when editing.

Closing the simulator console shuts down the application pair. Closing the serial console disconnects the client and leaves the board running. The STM32 echoes submitted commands, so the client leaves local echo off by default. Use `--local-echo` for a device that does not echo. Use `--mode raw` for direct keystrokes and ANSI/VT100 rendering (F1 shows raw-mode controls). In raw mode Ctrl-C sends ETX to the device and Ctrl-] exits. In either mode, `--log PATH` records the original received bytes.

Redirected simulator input/output, `TERM=dumb`, or `SIMPLCITY_CLI_PLAIN=1` select the plain frontend. Console EOF and application or peer shutdown also end the simulator CLI. Plain/serial lines are limited to 4096 bytes. M7 receives bytes into a bounded IRQ buffer while commands execute. Input errors stop the console to avoid executing truncated input.
