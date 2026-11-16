# OPC UA v2 and packed SDRAM — implementation and memory gate

Recorded 2026-11-17. **The full server does not fit the approved 640 KiB GIGA arena. Hardware qualification stopped at this gate. This is not a completed production release.**

## Implemented

- Namespace `urn:protomate:control:v2`, model 2.0.0: 188 public nodes (69 methods, 102 variables, 17 objects), 37 reachable record/enum types and 21 used engineering units.
- One canonical reflection graph for typed wire codecs, recursive validation, registration, shared field refinements, argument descriptions, JSON/reference and schema-valid NodeSet2 export.
- Explicit semantics on numeric leaves; typed joint/Cartesian/motor inputs, targets and diagnostics; bounded history arrays; exact fixed-array/string metadata. No opaque payloads or mixed-unit numeric arrays for joint coordinates.
- Pneumo common codes and suffixes; generic derivative/lead units added to pneumo. Only the used unit table is linked on M7: `MODEL_ENGINEERING_UNITS`, 672 bytes; the full table has no linked symbol.
- Packed framebuffers at `0xC0000000` and `0xC012C000`, contiguous cacheable UI storage after `0xC0280000`, canonical layout header, linker assertions, version-2 boot manifest and corrected graphics cache classification.
- Correlated requested-axis metadata now retains the logical axis independently of a motor remapping. Execution timing and admission rules are unchanged.
- Explicit startup allocation diagnostics. An unrecoverable fixed-arena startup failure no longer retries automatically every five seconds; start/restart remains explicit.

## Hardware evidence

Both cores were programmed through Atmel-ICE with motors disconnected. The logic analyzer was not needed for these memory checks. Evidence is under [evidence/v2](evidence/v2/).

| Check | Measured result |
|---|---|
| Full SDRAM pattern test | 8,388,608 bytes, pass, 1,633 ms |
| Packed layout / graphics startup | GUI running, graphics self-check passed |
| Core/application state | UI Ready, IO Ready, ICC Connected |
| Display faults in captured diagnostic window | 0 LTDC underruns, 0 DMA errors, 0 render failures |
| Full catalog at 640 KiB | **BadOutOfMemory during objects/methods registration** |
| Arena use at failure | 651,912 / 655,360 bytes |
| Recorded peak | 654,648 bytes |
| Failed allocation / largest free block | 1,920 / 1,784 bytes |
| Cleanup after stop | Arena used 0; remote permission OFF |

The failed 1,920-byte request is the allocation that first failed, **not** the total remaining catalog requirement. Registration had not finished, and clients/subscriptions need additional working memory. Reclaiming that small amount alone would not establish a working server.

The flashed pair ID and image hashes are in [hardware-images.json](evidence/v2/hardware-images.json). It is a v2 **Debug** pair and predates subsequent metadata fixes found by exhaustive host browsing. The board was left running GUI/CLI/ICC with OPC UA stopped and permission OFF. It is not the previous qualified Release image. No motion capture, remote endurance or cold-start qualification of final v2 sources is claimed.

The Debug link before the final host corrections used 112,440 / 112,640 bytes of M7 DTCM. Network reservation use was 186,880 / 262,144 bytes, UI buffers 86,336 / 131,072, renderer/planning storage 1,798,144 / 2,097,152. Internal memory is also tight; none of this work moved M4, ICC or profiling allocations.

## Host verification and characterization

The default host arena scales the hardware cap by two for 64-bit bookkeeping: 1,310,720 bytes. It also fails registration. To inspect the complete model without changing hardware allocations, one local build used:

```sh
cmake -S . -B build/opcua-units-debug -DPROTOMATE_OPCUA_HOST_MEASURE_BYTES=4194304
cmake --build build/opcua-units-debug --target Application opcua-interface opcua_catalog_tests
```

This option is rejected for hardware builds, defaults to empty, and supplies no fallback allocation. It was used only for diagnostic host tests, then reset to empty. The measured host startup peak was 1,733,984 bytes; read/subscribe/diagnostic/restart tests reached 1,754,816 bytes. Stop returned arena use to zero and restart returned to the same baseline. **These are 64-bit host measurements, not an estimate of exact 32-bit GIGA needs.**

The exhaustive browse exposed and fixed two issues: temporary annotation strings losing their lifetime before UA copied them, and local array-element type aliases hiding record annotations. Regression checks compare descriptions and refinement references, not only successful startup.

Final validation:

| Test/build | Result |
|---|---|
| Pneumo quantity tests | 118 / 118 pass |
| C++ wire/metadata/unit catalog tests | 16 / 16 pass |
| Manifest, XSD, negative compilation, image format and MPU tests | 35 pass + 2 subtests |
| Live host coexistence, metadata and simulated-motion workflows | 6 pass, 188.61 s; diagnostic 4 MiB host arena |
| Default host budget failure handling | One startup OOM; no automatic retry over 12 s; GUI/ICC responsive; clean shutdown |
| Final Linux Debug application | Build passes, diagnostic arena override cleared |
| Final GIGA M4/M7 Debug | Both build; these final builds were not flashed |
| M4 internal-RAM call-path audit | 62 roots, 187 functions, 7 vtables, 18 ICC entries; 0 outside RAM |

The simulator workflow verifies homing → stop → homing, axes, coordinated joints, Cartesian destinations/jog, previews, family exclusion, held-input release and session-loss cleanup against plant state. The exhaustive live metadata test compares each field and method argument with the frozen schema. It includes array refinement links and descriptions. No clang-tidy or sanitizers were run. Release and full hardware qualification remain pending.

[Final build/source hashes](evidence/v2/final-builds.json) distinguish the later source fixes from the earlier [flashed pair](evidence/v2/hardware-images.json). [Test and build logs](evidence/v2/) retain both failure and success evidence. Host characterization peaks above were read from the live test console log before pytest removed that temporary directory; the aggregate test result is retained. The exported interface/reference/NodeSet2 match the final generator.

## What remains

The complete catalog must fit with session/subscription/transient headroom before hardware qualification can resume. The reserved adjacent 512 KiB remains unallocated; it has not been silently consumed. A next decision can authorize a larger arena for measurement, or a focused reduction of nodestore overhead while retaining the complete metadata. Reducing the field metadata, weakening motion deadlines, or inferring GIGA capacity from half the host peak would not satisfy this gate.

The earlier Wi-Fi remote-heartbeat expiry and DHCP endpoint/reachability problems remain separate. Successful host commands do not close those defects. Hardware Release, cold start, resource headroom and combined-load checks remain pending after the memory decision.
