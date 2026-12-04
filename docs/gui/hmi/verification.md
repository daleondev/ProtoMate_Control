# Control HMI verification

The graphite-and-blue TouchGFX interface was qualified on Linux and on the motor-disconnected Arduino GIGA on 4 December 2026. The GIGA starts on Robot overview. Its header reports that the controller is Ready while the motion panel reports the driver fault present on this fixture. The three joint readouts and estimated TCP show unavailable feedback.

![GIGA Home framebuffer](screens/giga-home.png)

## Linux

The Linux Debug build passed 16 CTest suites covering the GUI and simulated display clock. The screenshot suite compares 85 reviewed 1024×600 screens and checks the page gutters, the Jobs and Stop button insets, and the alignment of numeric fields, controls, and one- and two-line footer messages. Coverage includes independently invalid Cartesian feedback, frozen and disconnected telemetry, the last full history page, disappearing job rows, complete alarm text, long device thread names, and masked credential editing. The full gallery is retained in the test fixtures. [Screen overview](screens/modern-overview.png)

A renderer test checks that the extended and referenced robot silhouettes each have at least 20 pixels of clearance on every side of the Home viewport. The referenced pose has 61 pixels below the tool. [Home after referencing](screens/home-referenced.png)

The native plant workflow exercised initialize, enable, reference, global Stop, coordinated motion, axis jog, Cartesian Step/Timed/Hold, cancellation on focus loss or release, and CLI stop during a hold. The test checks the resulting jobs, joint positions and Cartesian feedback. The diagnostics, robot API, remote-control and OPC UA catalog tests also passed.

| Visible press feedback | Samples | p95 |
|---|---:|---:|
| Before, SDL dummy display | 13 | 34.10 ms |
| Updated, SDL dummy display | 13 | 34.74 ms |
| Updated, native X11 | 13 | 36.53 ms |

The normal-build threshold is 50 ms over at least ten presses. The before run used the existing native fixture executable. Its 19 comparable screen captures matched the previous reviewed pixels. The deterministic comparisons cover controls, status, units and provenance text. Their masks exclude asynchronous scene rendering, changing image-age digits, and changing graphics counter values.

## Firmware and memory

The programmer verified both application images and bootstraps before activating Release pair `5c0a93d5b406616428d1230c962da68b16bdd3517886d7716c8b0d29c4237518`. The comparison uses the Control Release linker map and image manifest saved before the refresh.

| Release resource | Before | Updated | Limit or allocation |
|---|---:|---:|---:|
| M7 GUI bookkeeping | 24,000 B | 23,904 B | 24,576 B |
| M7 static DTCM | 112,392 B | 112,392 B | 112,640 B |
| M7 image | 4,076,812 B | 4,090,592 B | 10 MiB application region |
| M4 image | 1,216,496 B | 1,216,496 B |  |
| Two 640×400 scene images and depth buffer | 1,536,000 B | 1,536,000 B | SDRAM |
| Two 1024×600 panel framebuffers | 2,457,600 B | 2,457,600 B | SDRAM |

The keyboard paints its entire grid with a single TouchGFX widget. The frontend keeps the existing 24 reusable page controls. The linker leaves 672 B in the GUI bookkeeping allowance and 248 B in static DTCM.

## GIGA display and startup

A synthetic camera rotated the 7,914-triangle interactive model with a requested 10 fps ceiling. It presented 122 images in 30.80 seconds, averaging **3.96 fps**. The scene refines to the 36,376-triangle model on returning to idle Home.

| Release measurement | Result |
|---|---:|
| Mean render time | 191.67 ms |
| LTDC underruns / DMA errors / render failures | 0 / 0 / 0 |
| Input overflow / command queue overflow | 0 / 0 |
| UI heap minimum–maximum | 201,112–201,472 B |
| Final minus initial UI heap | 336 B |
| Free stack at high-water mark, GUI / render / touch | 69.08% / 61.27% / 92.38% |

Each framebuffer slot passed the RGB565 diagnostic bars check and contained the same final Home image. USB status reported both cores Ready, ICC connected, motor enable off, no axis owners, and OPC UA running with remote permission off. Startup was observed after the programmer's coordinated reset. Physical panel appearance, direct touch and pinch, and a fresh power cycle remain unverified on this image.

[Image manifests, screen hashes and sampled counters](verification.json) · [Layout and interaction details](layout.md)

## Reproduction

```sh
cmake --build --preset debug-linux
ctest --test-dir build/debug-linux -R 'gui\.|simulation\.hmi|simulation\.display_clock' --output-on-failure
cmake --build --preset giga-release
python3 scripts/giga_program.py flash --build build/giga-release --backup /path/to/this-boards-factory-backup
python3 scripts/hmi_hardware_check.py --interactive --rates 10 --seconds 30 --observe --output build/hmi-refresh/device
python3 scripts/gui_hardware_inspect.py --capture-only --output build/hmi-refresh/framebuffers
```
