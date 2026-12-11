# Arduino GIGA R1 WiFi Hardware, Boot and Bring-Up

This document covers the STM32H747 hardware configuration, wiring, memory map, persistent internal-flash storage, programming/debugging workflow and bring-up acceptance gates for the Arduino GIGA R1 WiFi target.

Local board/MCU and panel datasheets live in [`docs/hardware/datasheets/arduino-giga`](datasheets/arduino-giga) and [`docs/hardware/datasheets/display`](datasheets/display).

## Bring-up status and bench measurements

**Software status:** the STM32H747 port, external-flash loader, USB console, ICC transport, motor peripherals and display/touch bring-up commands are implemented. Debug, Release, M4 RAM-debug and the isolated bench build as separate M4/M7 images. Host tests exercise motion/ICC behavior, STM32 STEP/encoder register models, USB buffering and boot-image validation.

**Verified on the GIGA:**
- Atmel-ICE SWD access to both cores, QSPI identity `0x1F8901`, full factory backup, QSPI erase/program/readback, and both internal bootstraps plus the matched external-flash application pair.
- Factory images, original option registers and SHA256 checksums remain in `backups/hardware/giga-factory/`. Both reserved 1 MiB QSPI factory regions verify unchanged after programming.
- The complete 8 MiB SDRAM test passes across **10 hardware-reset cycles** (~1.56 s each with caches disabled: walking bits, byte/halfword writes, full-memory address/complement and pseudorandom patterns, 250 ms refresh retention and final zero verification). Flashing requires this test to pass.
- Both ThreadX runtimes start at M7 480 MHz / M4 240 MHz, with vectors relocated to `0x20000000` / `0x10000000`. USB CDC enumerates, the ICC handshake completes, and `help`, `heap ui`, `heap io`, `stack ui`, `stack io` and `motor status` work with no external peripherals. Drivers remain disabled.
- Missing/corrupt manifests, invalid image CRCs and mismatched pair identifiers enter recovery with STEP low and enable inactive; restoring the valid activation record restores startup.
- The M4 RAM-debug pair passes these commands; a software breakpoint at `diagnostics::collectMemory` in SDRAM was hit and removed successfully.
- The normal Debug pair starts after a physical USB power cycle with no debugger session active; twelve CLI checks passed across three subsequent serial close/reopen cycles, including heap/stack requests to M4 over ICC.
- Hardware logs are in `build/giga-debug/{flash,boot-validation,cold-start-results,cold-start-console,icc-console-check}.log` and `build/giga-ram-debug/{icc-console-check,icc-breakpoint}.log`.
- The 24 MHz logic analyzer verifies STEP counts and timing in all nine bench scenarios: tiny moves, independent starts, 100 kHz, velocity updates, stop/restart, timer wrap, deliberate underrun, combined load and variable periods. All interval residuals are below one analyzer sample (41.7 ns) after removing the common clock offset. The measured frequency differs by about +0.0138% from the analyzer's reference; neither clock is independently calibrated.

| Measured STEP check with the shared GUI active | Result |
| --- | --- |
| Three channels at 100 kHz, including combined load | Exactly 100,000 pulses per channel |
| Programmed 5 µs HIGH phase | 120–121 analyzer samples (5.000–5.042 µs) |
| Refill interrupts withheld before arming | Hardware guard stops at 512 / 256 / 128 pulses, all outputs LOW |
| Combined-load worst STEP service time | 145,327 cycles / 605.53 µs; 4.23× headroom against the 2.56 ms DMA buffer window |
| Measured individual stop call | 11,947 cycles / 49.78 µs; other channels continue |
| ICC echo packets validated during combined-load cases | 39–47 per run, zero payload errors |
| Urgent ICC echo service under combined load | Zero errors; worst observed round trip 63 ms |

All nine analyzer scenarios and an additional combined-load capture pass with zero LTDC underruns. M7 runs the same TouchGFX controller as the normal application while the load case exercises QSPI reads, USB output, normal ICC topics and urgent services. Each combined-load capture verifies 100,000 pulses on each channel. The captures cover STEP only (`--step-only`); driver enable remains inactive in firmware but was not connected to an analyzer channel. Topic traffic is best effort; urgent round-trip time includes both bridge contexts and the service worker and is not the hardware stop latency. Raw captures, console logs, image manifest and measurements are in `build/gui-step-results-final/`, including `repeat-1/`.

**Scope limits:**
- These measurements cover the isolated bench, not powered motors or external feedback/switch inputs. Stop-call duration is not external-input-to-stop latency.
- Reset-state verification remains a separate acceptance step: with only the bare board and analyzer connected, all three STEP inputs read HIGH for approximately 172 ms during a debugger-held reset, while enable reads inactive throughout. Fit the specified external STEP pull-downs and enable pull-up before repeating the reset capture; firmware cannot maintain GPIO output drive while reset is asserted. The capture and transitions are recorded in `build/giga-step-results/reset-results.json`.
- These bench results do not qualify the integrated motion API (see [motion control and verification](../architecture/motion.md#verification-status-and-workflows)). EtherCAT robot integration remains future work. Use the GIGA KiCad wiring; Nucleo connector numbers do not apply.

## Clocks and peripheral ownership

The [CubeMX project](../../external/CubeMX/CubeMX.ioc) targets STM32H747XIH6 and exports separate CM4/CM7 CMake peripheral files, preserving user code. Application entry points and ThreadX remain repository-owned. Do not start the generated `SystemClock_Config`, FMC or QSPI initialization from an application.

| Resource | Configuration / owner |
| --- | --- |
| Supply / reference | LDO, VOS0, onboard 16 MHz HSE crystal; LSE 32.768 kHz |
| PLL1 | HSE /4 ×240, P2/Q20: M7 480 MHz, USB 48 MHz |
| Bus clocks | HCLK/M4 240 MHz; APB 120 MHz; timer kernels 240 MHz |
| PLL2 | HSE /4 ×100, R2: FMC/QSPI 200 MHz; SDRAM 100 MHz; QSPI 50 MHz |
| PLL3 | HSE /5 ×128, R10: LTDC 40.96 MHz |
| M4 | TIM2 CH1/3/4 STEP, CH2 guard; DMA1 streams 0–3; TIM3 encoder; TIM6 sampling; TIM7 completion; USART2; SPI5 |
| Runtime | M4 TIM5 and M7 TIM12 at 1 MHz; per-core 1 kHz ThreadX/HAL SysTick |
| M7 | USB-C CDC, LED/button, LTDC/DMA2D, TIM8 backlight, I2C4 touch |
| Shared | M7 initializes RTC/RNG once; HAL serializes later access with hardware semaphores; SRAM4/HSEM for ICC |

TIM2 uses `PSC=23` for the **10 MHz timeline**. STEP interrupt priority and runtime timer priority remain 5; SysTick priority is 4. DMA generates edges; IRQs refill buffers and report progress. M4 has no physical LED or console writer; M7 receives IO logs through ICC's bounded background lane. USB-A host, DSI, camera and audio are disabled. The board uses its own crystal: there is no ST-Link MCO clock setting to change.

## Motor and EtherCAT wiring

**Enable polarity is HIGH = disabled, LOW = enabled**, matching the DM542T transistor stage and TMC2209 EN inputs. Both bootstrap and fault paths force enable HIGH and STEP LOW. Provide an external enable pull-up and STEP pull-downs so these levels also hold while reset makes the MCU pins high impedance. The STEP backend forces OC inactive before switching GPIOs into timer AF mode.

| Signal | Arduino label | STM32 pin / function |
| --- | --- | --- |
| M1 / M2 / M3 STEP | A7 / D3 / D2 | PA0 / PA2 / PA3, TIM2 CH1/3/4 AF1 |
| M1 / M2 / M3 DIR | D4 / D6 / D16 | PJ8 / PD13 / PH13 |
| Shared enable | D15 | PC7, initially HIGH |
| M1 encoder A / B | D7 / D5 | PB4 / PA7, TIM3 CH1/2 AF2 |
| M1 encoder Z | D53 | PG7, EXTI7 |
| M1 / M2 / M3 reference | D49 / D51 / D47 | PE4 / PE5 / PB2, EXTI4/5/2 |
| DM542T ALM | A3 | PB1, EXTI1 |
| M2 / M3 DIAG | A4 / A6 | PC3 / PC0, EXTI3/0 |
| M2 / M3 INDEX | D8 / D9 | PB8 / PB9, EXTI8/9 |
| TMC UART TX / RX | D18 / D19 | PD5 / PD6, USART2 |
| ESC SCK / MISO / MOSI | D13 / D12 / D11 | PH6 / PJ11 / PJ10, SPI5 |
| ESC CS | D10 | PK1, initially HIGH |
| ESC IRQ / SYNC0 | D64 / D63 | PH10 / PH11, EXTI10/11 |
| ESC reset | D65 | PH9, open-drain, released |

Retain the established voltage-conversion circuits and shared TMC UART wiring. M2/M3 UART addresses are `0`/`1`; microstepping is `1/16` for M2 and `1/8` for M3. M1 retains `1/16` on the DM542T DIP switches. StealthChop is the TMC2209 default. The [motor perfboard KiCad project](../../hardware/perfboard/README.md) provides the GIGA wiring schematic, hand-soldering layout and complete harness table. Power the GIGA through USB-C or the display shield's protected VIN supply; the perfboard receives its 3.3 V output and shares ground, while the buck's 5 V output stays on the motor-interface board.

Reference inputs use pull-ups and both edges; LOW is the healthy NC circuit, HIGH means switch activation or an open cable. ALM is pulled up; DIAG/INDEX are pulled down. GPIO callbacks and motion-blocking rules retain their existing polarity. Shared EXTI handlers process only their own core's enabled lines.

SPI5 is initialized for mode 0, 8 bits, MSB first at 937.5 kHz. Board/core factories expose SPI, CS, reset, IRQ and SYNC0; the portable `Lan9253` adapter remains available. No EtherCAT stack starts automatically, and DMA2 remains reserved for future SPI transfers. Connect EVB `J3.1=SCK`, `.5=MISO`, `.4=MOSI`, `.3=CS`, `.2/.8=GND`; `TP1=IRQ`, `J15=SYNC0` and `J5.1=RSTn`. Use ordinary-SPI straps and the previously verified ESC configuration. See [future LAN9255 SAM E53 supervisor with FSoE](fsoe-supervisor.md) for the planned supervisor variant.

## Display and USB-C console

Smartwin SMMH0701024600S-C20: RGB24 physical bus, **1024×600 RGB565** buffers. LTDC timing is `1+47+1024+48` horizontal and `1+4+600+5` vertical, totaling `1120×610` at 40.96 MHz (approximately 60 Hz). DE is active high; pixel-clock phase still requires checking on the actual panel. DSI is disabled.

| Display signal | STM32 pins |
| --- | --- |
| R0–R7 | PG13, PJ0, PJ1, PJ2, PJ3, PJ4, PJ5, PJ6 |
| G0–G7 | PJ7, PE6, PI15, PG10, PH15, PK0, PI11, PK2 |
| B0–B7 | PJ12, PG12, PJ14, PJ15, PK3, PK4, PK5, PK6 |
| CLK / DE / HSYNC / VSYNC | PI14 / PK7 / PI10 / PI13 |
| Backlight / standby / TFT reset | PC6/D68 TIM8_CH1, PI0/D69, PI2/D71 |
| Touch reset / interrupt | PI3/D72, PB12/D74 EXTI12 |
| Touch SCL / SDA | PB6/D101, PH12/D102, I2C4 100 kHz |
| Adapter power READY | PI1/D70, input with pull-down |

The [Smartwin–GIGA adapter projects](../../hardware/display/README.md) accept regulated 24 V on the GIGA shield, convert it to 12 V for GIGA VIN, and carry protected 24 V through the ribbon to independent backlight and precision LCD/touch supplies on the display adapter. Hardware supervisors gate PWM/reset/standby; PI1/D70 reports supply readiness so firmware repeats initialization after power recovery. USB-C remains available for CDC; GIGA and display 3.3 V rails stay separate. The projects include protected interfaces, cable specifications and AISLER bare-board upload packages: display revision G and GIGA revision F (both four layers, 1.6 mm with ENIG, continuous inner ground planes and stitched outer fills). Local fabrication checks and the regional visual review pass; AISLER processed-job acceptance and first-board fit/electrical/display testing remain pending. The [hardware review](../../hardware/display/manufacturing/REVIEW.md) identifies open RGB timing and supply-transient qualification; fabrication readiness does not mean the complete display interface has been electrically qualified.

The GUI starts automatically. Backlight stays off until the adapter reports stable supplies, panel sequencing completes and a valid framebuffer is scanned, then starts at 10%. Rendering continues without panel power.
- `display bars` selects the diagnostic pattern; `display gui` returns to Home.
- `display backlight 0..100` controls the 1 kHz PWM.
- `display touch` reports cached primary-contact coordinates, availability and age, without performing I²C transactions.
- `display status` reports rendering/presentation counters, deadlines, transfer errors and queue overflow.

Missing touch does not prevent rendering, CLI or ICC operation. Device logic lives above `IRgbOutput`, `IGraphics` and `II2c`; STM32 drivers own the peripherals.

USB-C uses `USB_OTG_FS` PA11/PA12, device-only CDC with VBUS sensing disabled and ST USB Device middleware matching Cube H7 V1.13.0. Open the CDC port (`/dev/ttyACM*` on Linux); nominal baud is immaterial for USB. Startup never waits for a host. The 4 KiB input and 8 KiB output queues are bounded; dropped output is counted in `giga_console_dropped_bytes`. Disconnect/overflow clears partial commands; suspend/resume retains the host's open state. Callbacks notify the console worker, which owns transmit submission and never parses CLI commands. Motor fault shutdown does not depend on USB or log delivery.

## Images, RAM and startup

### QSPI flash map

| QSPI address | Size | Contents |
| --- | ---: | --- |
| `0x90000000` | 1 MiB | Preserved factory reserve |
| `0x90100000` | 3 MiB | M4 executable and RAM load images |
| `0x90400000` | 10 MiB | M7 executable, GUI assets and RAM load images |
| `0x90E00000` | 1 MiB | Manifest / activation / maintenance |
| `0x90F00000` | 1 MiB | Preserved factory wireless reserve |

The M7 image ends before `0x90E00000`, including its 32-byte image-pair footer. The linker, packer and bootstrap validator enforce the 10 MiB allocation. Use the combined flash command so the bootstrap is updated with the applications; older bootstraps reject M7 images larger than 4 MiB. Images are programmed at their actual length, not padded to the partition size. This allocation does not change the RAM map or the internal-flash filesystem.

The loader verifies AT25SF128A JEDEC `1F8901` and the SFDP signature, preserves status bits, enables volatile QE, then uses `0x6B` quad-output, 24-bit addresses, eight dummy clocks at 50 MHz. Reserved areas do not imply Arduino filesystem compatibility. No application filesystem writes to XIP flash.

### Internal flash and RAM/SDRAM map

| RAM / internal flash | Allocation |
| --- | --- |
| `0x08000000` / `0x08100000` | One 128 KiB sector per internal M7/M4 bootstrap |
| `0x080C0000` / `0x080E0000` | Independent 128 KiB emergency crash journals for M4 / M7 |
| `0x08180000`–`0x081FFFFF` | 512 KiB persistent storage, bank 2 sectors 4–7; M7 owner |
| `0x10000000` | 2 KiB M4 vectors; remaining 192 KiB SRAM1/SRAM2 instruction alias for motion, runtime and ICC code/constants |
| `0x30030800` / `0x30046000` | 86 KiB M4 data/DMA; 8 KiB M4 MSP |
| `0x24000000` / `0x24040000` | 256 KiB M7 data/heap; 256 KiB M4 unwind metadata/heap |
| `0x00000000` | 32 KiB M7 ITCM code; renderer cap 24 KiB |
| `0x00008000` | 32 KiB execute-never ITCM for GUI metadata (up to 24 KiB) and the 8 KiB report worker stack |
| `0x20000000` | M7 vectors (2 KiB), `.dtcm`/`.dtcm_bss` working data (110 KiB) |
| `0x2001C000` / `0x2001E000` | 8 KiB bootstrap scratch; 8 KiB M7 MSP |
| `0x38000000` / `0x3800F000` | 60 KiB ICC reservation; 4 KiB boot handoff |
| `0xC0000000` / `0xC012C000` | Packed RGB565 framebuffers; 1,228,800 bytes each |
| `0xC0258000` | 160 KiB MPU alignment padding |
| `0xC0280000` | 1 MiB contiguous OPC UA arena |
| `0xC0380000` / `0xC03C0000` | 256 KiB networking; 128 KiB snapshots / USB rings |
| `0xC03E0000` | 128 KiB unassigned UI integration headroom |
| `0xC0400000` | 512 KiB reserved for M4/M7 profiling; non-cacheable, execute-never |
| `0xC0480000` | 1,536 KiB M4 ordinary instructions, loaded from QSPI at boot |
| `0xC0600000` | 2 MiB 3D colour/depth buffers and bounded planning storage |

### SDRAM, MPU and boot sequence

The onboard SDRAM is 8 MiB AS4C4M16SA-6BIN, bank 1, 16-bit, four banks, **12 row bits / 8 column bits**, 100 MHz, CAS3; timings 2/7/5/7/3/2/2, refresh count 1542. This industrial part specifies 4096 refreshes per 64 ms; see the [industrial datasheet](https://www.alliancememory.com/wp-content/uploads/Alliance_Memory_64M-AS4C4M16SA-CI_v5.0_October_2018.pdf). FMC initialization enables its GPIO D/E/F/G/H clocks itself, since bootstrap does not run the application's general GPIO initialization. GPIOH carries SDRAM clock-enable, chip-select and write-enable.

M4's `0x10000000` code range aliases SRAM1 and the first 66 KiB of SRAM2; it is not additional RAM. The linker and both image validators exclude the corresponding data alias from application data segments. Frequently executed ICC bridge/transport code resides here so UI QSPI reads do not stall those instruction fetches. M4's separate 256 KiB AXI allocation begins with the RAM code's exception unwind metadata (13,892 bytes in normal Release); its heap starts after that data. The bootstrap copies these records and both image validators enforce M4 ownership of the region.

M7 CPU-only filesystem metadata, startup/reaper stacks and console rings occupy `.dtcm`/`.dtcm_bss`; USB FS copies through its FIFO and its DMA-capable Cube buffers remain in AXI SRAM. The general M7 heap remains in AXI SRAM. Both copy and zero tables cover these DTCM sections. The normal HMI reserves the upper 32 KiB of ITCM for CPU-only GUI metadata (up to 24 KiB) and the 8 KiB report worker stack. The bootstrap zeros this execute-never region before startup. The motion benchmark variant retains its separate all-ITCM-code layout. Renderer code remains bounded to 24 KiB in normal builds.

MPU is configured before M7 caches. A low-priority, no-access/XN region blocks unused external addresses (`0x60000000..0xDFFFFFFF`); higher-priority regions explicitly map the installed QSPI/SDRAM. This prevents speculative M7 accesses to unused FMC banks from stalling SDRAM and underrunning LTDC, as described in [ST AN4861](https://www.st.com/resource/en/application_note/an4861-introduction-to-lcdtft-display-controller-ltdc-on-stm32-mcus-stmicroelectronics.pdf). The remaining attributes are:
- ICC and framebuffers: normal, non-cacheable, XN
- QSPI: read-only, executable
- Internal file storage: non-cacheable, XN
- Private RAM/heaps: XN
- UI SDRAM: cacheable, XN
- M4 code SDRAM: normal, non-cacheable, executable only when its image manifest enables it

Future DMA users of cacheable UI buffers must clean before DMA reads and invalidate after DMA writes, with exclusive 32-byte-aligned cache-line ownership. Current DMA2D framebuffers are non-cacheable and require only the existing publication barriers. Future ITCM kernels should avoid C++ exceptions across memory regions until their unwind placement has been extended. Bootstrap enters after hardware reset and invalidates retained cache contents without cleaning them, preventing old dirty lines from overwriting a newly downloaded RAM helper. M7 enables caches after memory initialization. M4 inherits its final MPU setup from the internal stub: disabling the MPU while executing an SDRAM-code image would make its instruction fetches non-executable. Boot layout **3** requires updating both bootstraps and the image pair together.

M7 waits for M4 to park before requesting D2 SRAM clocks; its clock requests would otherwise keep `D2CKRDY` asserted. M4 enables `SEVONPEND` so the HSEM event can wake its masked-interrupt STOP wait. M7 configures clocks/memories, validates both images and loads explicit copy/zero records. M4 ignores unrelated wake events until the boot semaphore is released. Application vectors, stack, segment bounds, image CRCs and matching pair identifiers are checked; invalid pairs stay in internal recovery with motor outputs disabled. M7 application startup enables caches and initializes local HAL plus shared RTC/RNG/ICC memory. Its runtime mounts/recovers storage before `hal::start_secondary_cores()` releases M4, so filesystem startup cannot consume the ICC handshake deadline. Each core runs its own constructors, TLS setup and ThreadX exactly once. Applications do not initialize shared clocks, QSPI, FMC or peer-owned memory. Generated application clock requests are wrapped by a read-only check against bootstrap settings; a mismatch fails instead of restarting a shared PLL. ICC must establish its session before accepting commands.

The linker bounds every region. M4 STEP/refill, sequence evaluation, feedback, fault handling, scheduler/timekeeping hooks, synchronization, memory copies and allocator hot paths, and their selected constants are copied to internal RAM. `scripts/giga_ram_audit.py` checks the linked direct call graph and explicitly listed callback/virtual targets and writes `ram-audit.json`; new callback types need reviewing there. Separate Arm exception-unwind tables cover RAM and XIP. This static audit does not replace latency measurements under bus contention.

## Persistent files in internal flash

The **512 KiB physical partition** at `0x08180000` contains a **256 KiB logical FileX volume**, with **247.5 KiB free** on an empty formatted volume after FAT and recovery metadata. The remaining space accommodates append-only records and a spare erase sector for recycling. Two further 128 KiB sectors in bank 1 hold independent emergency journals for M4 at `0x080C0000` and M7 at `0x080E0000`. This leaves **1 MiB of internal flash unallocated** in addition to the two reserved bootstrap sectors. No extra component is required and QSPI stays in execution mode during file operations.

```text
mkdir /flash/config
echo "prototype" > /flash/config/name.txt
cat /flash/config/name.txt
ls -l /flash/config
```

Existing `cp`, `mv`, `rm`, `>` and `>>` commands work on this volume. Files survive board resets and normal `giga_program.py flash` updates. A full-chip erase or factory restoration can destroy them; the factory backup is not a backup of files created later. M7 exclusively owns the mounted volume; M4 file access would require a future ICC service.

The runtime formats only a completely erased partition. Unrecognized or corrupt contents leave storage unavailable, with no automatic erase. FileX fault-tolerant metadata recovery is enabled. The sector journal writes each 32-byte ECC flashword once, writes the commit record last, and copies live records before reclaiming an erase sector. Releasing a previously written sector takes a single 32-byte commit word; later reads return a zero-filled sector. The journal avoids the repeated small metadata writes required by the LevelX NOR backend used by the Linux storage tests. Sector updates are atomic; an arbitrary multi-sector file overwrite is not a whole-file transaction.

The bootstrap sets `FLASH_ACR.WRHIGHFREQ=2` for VOS0 / 240 MHz, as required by RM0399 table 16; setting read latency alone is insufficient for programming. Storage is non-cacheable and guarded reads detect uncorrectable flash ECC. MPU attributes also apply at fault priority, keeping these reads non-cacheable. The journal, FileX media state and buffers occupy about 22 KiB of M7 DTCM, preserving AXI heap space for the CLI and ICC workers. Use this volume for settings and occasional saved files. Flash reclamation is synchronous on UI and has finite write endurance; high-rate logs belong elsewhere. Storage operations run on M7; M4 does not wait for the filesystem or access the storage bank, though its motion timing under simultaneous writes remains a separate hardware load test.

Implementation: [partition](../../platform/boot/giga/InternalFlashLayout.h), [journal](../../platform/runtime/libc/storage/FlashJournal.hpp), [STM32 access](../../platform/runtime/libc/stm32/InternalFlash.cpp), and [FileX driver](../../platform/runtime/libc/stm32/storage_media.cpp).

Validation includes 45 host CTest targets (including journal interruption, corruption and reclamation tests), image/MPU checks, and both cores' Debug and Release builds. On the GIGA, filesystem CLI operations, 240 verified overwrites and 12 reclamation erases passed while ICC diagnostics remained responsive. Saved contents survived a coordinated reset and a normal firmware update. Hardware logs are in `build/giga-storage-results/`; simulated interrupted writes are covered by host tests, not a claim of physical power-cut qualification.

## Build, backup, program and debug

### Presets and M4 SDRAM code placement

```sh
cmake --preset giga-debug
cmake --build --preset giga-debug
# Also available: giga-release, giga-ram-debug, giga-bench-debug.
# Individual applications: giga-io-debug, giga-ui-debug, -release variants,
# and giga-io-ram-debug.
```

Normal Debug/Release and profiling presets select `GIGA_M4_SDRAM_CODE=ON`: ordinary M4 instructions occupy the reserved 1,536 KiB at `0xC0480000`. QSPI remains the persistent image storage, and the same bootstrap validates and copies the code before starting M4. Timing-critical code remains in internal instruction SRAM. This option is enabled in normal firmware and the electrical motion fixtures. QSPI instruction fetches on the uncached M4 exceeded the unchanged command/lease budgets; the SDRAM application workflow passes. The lower 512 KiB remains reserved for both cores' profiling data. For example, configure the paired test with `cmake --preset giga-motion-api-release -DGIGA_M4_SDRAM_CODE=ON`. Combined builds pass the selection to their normal IO child preset; it does not substitute another application or drop a test fixture. The `giga-ram-debug` preset is a Debug convenience for the same mechanism, not a separate runtime.

M7's internal bootstrap sets `AXI_INI1_FN_MOD_AHB.RD_INC_OVERRIDE` before releasing M4. This is ST's workaround for incorrect M4 byte/half-word FMC reads ([ES0445 §2.3.14](https://www.st.com/resource/en/errata_sheet/es0445-stm32h745xig-stm32h755xi-stm32h747xig-stm32h757xi-device-errata-stmicroelectronics.pdf)). It matters even when ordinary constants remain in QSPI: compiler-generated `TBB` branch tables can reside inside SDRAM instructions. The electrical fixture checks byte and half-word reads against 1,024 aligned words from that code region before creating the application. The separate prohibition on unaligned FMC accesses still applies. Updating application images alone does not install this bootstrap correction; use the combined flash command below.

Per-core directories contain ELF, BIN, HEX, MAP and separate `.debug` symbols, internal bootstrap images, memory percentages and M4 RAM audit reports. The M7 build also produces `memory-helper.elf`. Combined builds produce `images/io.bin`, `ui.bin`, a fixed little-endian `manifest.bin`, and readable `manifest.json`. The manifest carries lengths, CRC32s, SHA256 pair ID, entry/vector/stack addresses and at most 16 explicit copy/zero segments per core. The pair ID is also appended to each image. It binds a pair; this is corruption detection, not secure boot.

### SWD connection, backup and flashing

Connect Atmel-ICE's **SAM/Cortex** SWD port to GIGA SWDIO, SWCLK, NRST, GND and 3.3 V VTref; power the board separately through USB-C. VTref is not board power. Keep motor power disconnected during initial validation. One CMSIS-DAP OpenOCD instance connects under reset at 1 MHz and exposes M7 on GDB `3333` and M4 on `3334`. Full factory readback has also been verified at 4 MHz SWD.

```sh
python3 scripts/giga_program.py probe
python3 scripts/giga_program.py backup
python3 scripts/giga_program.py memory-test
python3 scripts/giga_program.py flash --build build/giga-debug
# Equivalent combined target, after the verified backup exists:
cmake --build --preset giga-debug --target flash
```

Backup writes `backups/hardware/giga-factory/`: all 2 MiB internal flash, all 16 MiB external flash, readable option registers, MCU UID and SHA256 metadata. It verifies repeated reads and refuses to overwrite an existing backup. The RAM helper needs no valid application images. Backup initializes QSPI alone; `memory-test` and `flash` additionally initialize SDRAM and run the physical memory tests described above.

Results are in `giga_boot_status` / `GigaHandoff` at `0x3800F000`:
- Status `0x600D` means the requested helper operation succeeded; `memory_test == 1` additionally confirms SDRAM passed.
- The maintenance request is at `0x3800F024` (`0` for QSPI only, `1` for SDRAM testing).
- `0x3800F028`–`0x3800F03C` hold six words: failing phase, address, expected/actual data, elapsed milliseconds and successful coverage in bytes.
- Phase `0` means no failing test; phases `1`–`8` identify walking ones, walking zeros, byte writes, halfword writes, address patterns, inverted address patterns, retained pseudorandom data and final zeros.

Always check status `0x600D` and `memory_test == 1` before treating a run as passed. For complete debug-port reads, the helper maps a 32 MiB address window around the physical 16 MiB QSPI device, avoiding a bus stall from read-ahead at its end. The backup remains exactly 16 MiB, and application mappings remain unchanged. The helper uses ordinary 1-1-1 fast reads (`0x0B`) so OpenOCD infers the correct status/program command widths. Application boot uses quad-output reads (`0x6B`). Programming runs at 4 MHz SWD after initialization and verifies every image. No factory flash or nonvolatile QSPI status is changed by backup/memory testing.

Flashing validates the backup UID and exact ELF-derived image contents, halts both cores, initializes external memory, invalidates activation, programs and verifies both applications and bootstraps, then writes activation **last**. Each bootstrap occupies a single internal sector. When installing a pair that supports crash recording, the programmer also provisions its two reserved bank-1 sectors: it compares all 128 KiB of each halted target sector with the verified factory backup for that board and erases/verifies a sector only when the nonblank bytes match exactly and the backup contains no crash journal. Later updates preserve any existing journals and the bank-2 FileX volume, including `/flash/robot.toml` and `/flash/motion.toml`.

Check `reports status` for the M4 and M7 capture state after startup. If a core is unarmed, check `flash.log` for its sector provisioning result. A sector containing unrecognized data stays untouched. A sector full of unarchived reports also stays unarmed; once every report has been archived, the next startup can recycle that sector.

Only boot-address/core-enable option bits are changed; protection/watchdog settings are preserved. `BOOT0` high retains the M7 ROM loader. An interrupted update must be retried through SWD; no automatic mixed-pair activation occurs. Never program QSPI while either application executes from it. This replaces the Arduino installation; retaining the backup is required by the flash tool.

### Dual-core GDB debugging

For debugging an already programmed pair:

```sh
openocd -f scripts/openocd/arduino_giga.cfg \
  -c "reset_config srst_only srst_nogate connect_deassert_srst"
arm-none-eabi-gdb build/giga-ui-debug/ui-controller.elf
# GDB: target extended-remote :3333
# A second GDB loads the matching io-controller.elf and connects to :3334.
```

The board configuration disables GDB flash-map discovery and GDB flash programming on attachment. Probing `stmqspi` interrupts memory-mapped reads while M7 executes code and both cores read constants from QSPI. After detaching, explicitly resume any core left halted. A deliberate core halt will trigger the ICC connection-loss policy; reset both cores afterwards.

Use `monitor giga_halt_both` before reset/maintenance; flash with `scripts/giga_program.py`, not GDB `load`. Ordinary M4 XIP code cannot use FPB hardware breakpoints at `0x90xxxxxx`. `GIGA_M4_SDRAM_CODE=ON` stores the image in QSPI but executes its ordinary M4 code in SDRAM at `0xC0480000`, permitting **software** breakpoints after bootstrap has copied it. Read-only data and exception metadata remain in QSPI: prebuilt libc/C++ routines can use unaligned reads that FMC does not support ([ES0445 §2.7.3](https://www.st.com/resource/en/errata_sheet/es0445-stm32h745xig-stm32h755xi-stm32h747xig-stm32h757xi-device-errata-stmicroelectronics.pdf)). Attach after startup; use `set mem inaccessible-by-default off` and `set breakpoint auto-hw off` before setting software breakpoints. RAM-resident fast code at `0x10000000` supports hardware breakpoints. The OpenOCD helper workspace uses upper AXI RAM/M4 SRAM2, never ICC; applications are halted first. M7 planning can later opt into the reserved ITCM/DTCM sections.

## Acceptance gates and bench checklist

Run these in order. SWD access, factory backup, QSPI readback, complete SDRAM testing across hardware resets, matched-pair boot, invalid-image recovery, USB console, basic ICC services and M4 SDRAM software breakpoints are verified. Use this checklist for subsequent regression and load tests:

1. Probe both cores and verify factory backup. Check clocks, disabled outputs, LED/button and debugger-free power cycling with internal recovery/startup.
2. Verify QSPI identity/repeated reads and the complete 8 MiB SDRAM test. Review MPU attributes, including executable helper workspace.
3. Boot the matched pair; inspect vectors, constructors, TLS and timers. Exercise missing/corrupt/mismatched images and interrupted updates. Test an M4 SDRAM software breakpoint with the RAM-debug pair.
4. Check USB open/close/unplug/replug, runtime counter rollover, ICC lanes, heartbeat/peer restart and background-log saturation. Reset both cores for recovery; stale queued motion must not resume.
5. With motor power off, flash `giga-bench-debug`. Connect analyzer `D0 → A7/PA0`, `D1 → D3/PA2`, `D2 → D2/PA3`, `D3 → D15/PC7`, `GND → GND`. Commands 1–9 test small exact counts, independent starts, 100 kHz, velocity changes, stop/restart, timer wrap, intentional underrun, combined load and variable periods. `python3 examples/giga_step_bench/capture.py --port /dev/ttyACM0` runs them with the 24 MHz analyzer. Test 8 exercises QSPI reads, USB output, ICC traffic, DMA2D fills and LTDC scanout while all STEP channels run. Bench reports worst ISR cycles, stop-call cycles and LTDC underruns; 100 kHz tests require at least 2× DMA-buffer service headroom. Results need confirming with edge captures; the cycle counter does not measure external switch-to-stop latency.
6. Flash the normal pair; verify `display bars`, both buffers, RGB ordering, DE/clock phasing, underrun counts and `display touch` with the actual panel.
7. Exercise encoder/INDEX, reference and diagnostic edges, then powered motor moves and homing → stop → homing. Measure interrupt-entry/stop latency under combined load before establishing a supported motion rate.
8. With LAN9255 connected, repeat ordinary-SPI identification/stress and recovery using bench command `e` (identification followed by 100,000 `BYTE_TEST` reads). The EVB must already supply valid ESC boot configuration/EEPROM; check 81 means identification was not ready. This command does not program its EEPROM or provide SII emulation. SOES robot control remains subsequent work.
