# OPC UA model 2.1 and contiguous SDRAM — verification

## Current implementation (2026-11-17)

The original 640 KiB startup failure is resolved. The complete model now starts on GIGA with a **contiguous 1 MiB arena**, and its default Linux arena is 2 MiB. The report below retains the original failure measurements separately; they are not the current firmware status.

| Region | Start | Size |
|---|---|---:|
| OPC UA arena | `0xC0280000` | 1 MiB |
| Networking | `0xC0380000` | 256 KiB |
| Shared UI snapshots / USB byte rings | `0xC03C0000` | 128 KiB |
| Unallocated integration headroom | `0xC03E0000` | 128 KiB |

These adjacent regions remain inside the established cacheable, execute-never UI SDRAM mapping. Packed framebuffer addresses, M4 memory, ICC SRAM4, profiling and renderer/planner reservations are unchanged. Layout version 3 rejects both earlier manifest layouts. Both bootstraps and both application images must be updated together.

### Address-space reduction

All **188 public entries**, 37 reachable DataTypes and 21 used units remain. The exported application NodeSet contains **843 nodes instead of 1,129**: 286 fewer (25.3%). This excludes the SDK standard namespace. All **161 EngineeringUnits properties**, including nested quantities, remain.

The generator emits extra field/argument nodes only where they convey semantics unavailable in the standard type/signature: units, validation bounds, length bounds absent from Argument, or a link to a meaningful nested refinement. Plain identifiers, flags and enum fields use their existing DataTypeDefinition metadata. Empty refinements are omitted. Reflection makes this decision once for both live registration and export. Metadata is retained, not merely removed to fit a memory cap.

The remaining nodes have these roles:

| Role | Nodes |
|---|---:|
| Public catalog entries | 188 |
| Root object | 1 |
| DataTypes | 37 |
| Binary encodings | 32 |
| Shared record refinements | 30 |
| Additional field descriptions | 143 |
| Standard method signatures | 129 |
| Additional argument descriptions | 49 |
| EngineeringUnits properties | 161 |
| AllowedRange properties | 68 |
| MaxStringLength properties | 5 |

Additional corrections:

- StructureField.ArrayDimensions now records bounded-array maxima. Exact fixed-array validation and bounded runtime counts remain enforced.
- Each shared DataTypeRefinement has a unique BrowseName.
- The live ModelVersion and exported manifest use one constant (`2.1.0`).
- Per-field registration and telemetry publication use separate call frames, reducing peak Debug stack demand without new allocations.
- NetX IP stack reservation increased from 2 to 3 KiB after measuring 80% use; its storage remains in the networking reservation. No upstream submodule is edited.

### Final verification and measured budgets

The final integrated **Debug** pair is `09e81d1e4dc64f9e…`; both cores and both bootstraps were programmed and verified. The factory areas and stored Wi-Fi profile were preserved. Motors remained disconnected and remote permission OFF. Evidence and exact hashes are under [evidence/v2.1](evidence/v2.1/).

| Check | Result |
|---|---|
| Full SDRAM pattern test during programming | 8 MiB pass |
| Linux Debug; GIGA M4/M7 Debug | Build passes |
| C++ wire, metadata and engineering-unit checks | 18 / 18 pass |
| Frozen manifest, XML schema, negative compilation, boot layouts and MPU | 36 pass + 2 subtests |
| Final Linux metadata/coexistence/capacity checks | 6 pass, 28.38 s |
| Linux fragmented transport | 1 pass, 7.42 s |
| Earlier reduced-model host workflow including simulated motion | 7 pass, 195.65 s; before final stack/version housekeeping |
| Final GIGA metadata, full capacity, diagnostics and fragmented transport | **5 pass, 79.98 s** |
| Capacity exercised | 2 sessions, 4 subscriptions, 64 monitored items, 2 transient discovery channels |
| Expected limit handling | Third session and 65th monitored item explicitly rejected; existing clients continue |
| Default Linux arena | 2,097,152 bytes; capacity-test peak 1,388,144 bytes; no measurement override |
| GIGA arena at idle | 828,104 / 1,048,576 bytes |
| GIGA capacity-test peak | **878,016 bytes**; 170,560 bytes (16.3%) remaining |
| GIGA allocation failures | 0 |
| Stop/restart cleanup | Arena returns to 0; restart returns to the same 828,104-byte idle baseline |
| OPC UA worker stack | 10,736 bytes during client checks; 10,880 / 14,332 after restart; **24.1% final measured headroom** |
| NetX IP worker stack | 1,448 / 3,068 usable bytes; **52.8% measured headroom** |
| UI general heap, sampled through OPC UA | 32,680 bytes available |
| Cold startup | UI Ready, IO Ready, ICC Connected, full server starts automatically |
| Graphics during the check | 0 LTDC underruns, DMA errors, render failures or queue overflows |

The current M7 link reserves 112,440 / 112,640 bytes of DTCM (200 bytes unassigned); it remains tight. Network storage is 188,928 / 262,144 bytes and shared UI buffers are 86,336 / 131,072. The OPC UA section reads 100% in the linker report because it reserves the complete fixed arena; measured allocator use is shown separately above. These are measured exercised-path peaks, not a worst-case proof for every future workload.

### Network obstacle and recovery

The final board reported `192.168.2.143` while the PC cached `b4:55:75:40:ee:87` for that address. NetX's radio MAC was `34:90:ea:72:0e:96`. TCP timed out until the user removed that **one temporary host neighbor-cache entry**. Linux then learned the radio MAC and connected in 79 ms. All five final hardware tests subsequently passed, without changing firmware or network configuration. The failed stale-address/cache attempts are retained as evidence; they are not memory-test passes.

A debugger diagnostic attachment disturbed the running application: the LED became yellow and the USB console stopped responding. Both cores were in the ThreadX scheduler wait loop, with zero captured configurable/hard-fault status registers. A fresh user power cycle restored green/Ready. The successful final checks use only USB/Wi-Fi after that power cycle; no SWD session remained attached. Yellow in the current application means Starting, Stopping or Stopped, not a network warning.

### Scope and remaining qualification

The catalog/memory gate is passed on the final firmware. All units, bounds, structure definitions, argument refinements and model version were checked through the running GIGA server. These tests are read-only apart from diagnostic refresh and local server lifecycle operations. They do not qualify powered motion, sustained remote-motion heartbeat behavior, every DHCP renewal scenario or graphics/motion endurance. The older remote-heartbeat defect remains separate; this task neither changes its deadlines nor claims to resolve it. Release performance was not rerun. No clang-tidy or sanitizer campaign was run.

The final installed image is the integrated Debug application with the full server, GUI and ICC running, motors disabled and remote permission OFF. The generated interface, reference and NodeSet2 exactly match the final build.

---

# Historical 2.0.0 investigation — superseded memory gate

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

## Remaining work at the original 640 KiB gate

The complete catalog must fit with session/subscription/transient headroom before hardware qualification can resume. The reserved adjacent 512 KiB remains unallocated; it has not been silently consumed. A next decision can authorize a larger arena for measurement, or a focused reduction of nodestore overhead while retaining the complete metadata. Reducing the field metadata, weakening motion deadlines, or inferring GIGA capacity from half the host peak would not satisfy this gate.

The earlier Wi-Fi remote-heartbeat expiry and DHCP endpoint/reachability problems remain separate. Successful host commands do not close those defects. Hardware Release, cold start, resource headroom and combined-load checks remain pending after the memory decision.
