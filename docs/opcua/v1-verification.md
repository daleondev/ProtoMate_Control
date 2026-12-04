# OPC UA v1 qualification

On 2026-12-04 the Control Linux simulator and motor-disconnected Arduino GIGA R1 were tested against the Qt Remote client. The public contract is model `1.0` under `urn:protomate:control:v1`. Its canonical JSON SHA-256 is `451b76bfd0915456cb932a1309529f75dc67a53e201b44c3c731f819f450aedb`. Both repositories pin pneumo at `e93b95f530e9fa9a338d5e371496e38b2b5404b5`. [Canonical contract](interface.json)

## Linux and Qt

Both runs used the integrated Debug simulator, the Qt open62541 backend, default memory reservations and the same workstation. The v2.3.0 baseline ran before the changes. Each elapsed time represents one run.

| Measurement | v2.3.0 | v1.0 |
|---|---:|---:|
| Qt contract test with live initialization, read methods and monitoring | 23.557 s | 16.363 s |
| First SDK request to first application method call, instrumented | 22.323 s | 15.077 s |
| Read requests before first application method | 562 | 407 |
| Browse requests | 306 | 391 |
| BrowseNext requests | 0 | 0 |
| TranslateBrowsePathsToNodeIds requests | 554 | 432 |
| All service requests before first application method | 1,429 | 1,237 |
| Server arena, idle | 1,409,232 B | 1,409,872 B |
| Server arena, capacity-test peak | 1,470,784 B | 1,474,128 B |

Service counts include discovery and session creation. The instrumented run counted outgoing requests at the client SDK. The server arena is 2,097,152 bytes. Both capacity runs served two sessions, four subscriptions, 64 monitored items and two transient discovery channels. Both reported zero allocation failures and returned to zero bytes after shutdown.

The Control catalog tests cover native quantity conversion, record and method argument shapes, physical dimensions, bounds and enum identities. Thirteen invalid declarations are rejected during compilation. Six schema tests check the frozen files. The live comparison checks all 864 stable NodeSet entries, their attributes and normalized references. The 21 SDK-generated `CommonName` children are identified by their qualified name, parent and reference.

Remote checks all 102 process variables, 69 method signatures, 32 records and five enums against the Control artifact. Its paired CTest starts its own headless simulator, runs the real Qt backend, submits a brightness change under local permission and observes the applied value.

All five Remote CTests passed. The eight Control integration checks passed on the same host binary, including simulated axis and robot motion, interrupted homing, held-job release, lease expiry and rejection of the old control generation. The final simulated-motion check took 169.23 s.

## GIGA

The baseline Debug image pair was `99175f7519ffa35fcf7280040ef4e361c5d51ab75bf6e22e14f74ebea013b649`. The v1 Debug pair was `e21522a7775fd912e4179675ceeb88834de3ba908ad3cb00e587e52301ed5c9a`. The Release pair also built with ID `e9d0ad2ebca7a107ef8bc40dd018b57452ac48e865db753831a3702854da6d4c`. Hardware measurements below use Debug firmware and the standard 1,048,576-byte OPC UA arena.

| Same-board capacity test | v2.3.0 | v1.0 |
|---|---:|---:|
| Server startup following programming | 17,741 ms | 18,421 ms |
| Server startup after a local stop and start | 18,165 ms | 17,454 ms |
| Idle arena use, both before clients and after restart | 879,104 B | 879,352 B |
| Peak arena use during capacity test | 929,016 B | 929,240 B |
| Arena use after stopping the server | 0 B | 0 B |
| Allocation failures | 0 | 0 |
| OPC UA worker stack high-water at capacity, out of 14,332 B | 11,024 B | 9,284 B |
| NetX IP worker stack high-water, out of 3,068 B | 1,648 B | 1,648 B |

Both images delivered all 64 initial monitored values and continued serving the original clients after rejecting a third session and a 65th monitored item. The v1 test left 119,336 bytes of arena headroom and 5,048 bytes of OPC UA worker stack headroom. The registration visitor stores immutable descriptors in static storage and looks up previously registered types before entering the registration code. An intermediate v1 image used 12,504 bytes of worker stack in the same test.

The final Qt binary initialized its 15 application models, called structured read methods and received monitored data over Wi-Fi in 86.584 s, including the offline contract checks and shutdown. Another read-only client was inspecting metadata during this run. Unconfigured axes supplied process-quality errors, which Qt preserved while completing initialization.

The board passed the same exhaustive 864-node metadata check as the simulator. The hardware diagnostics, fragmented communication, and metadata checks passed together in 238.96 s.

The final firmware accepted 100 empty-job heartbeats sent 100 ms apart. After a one-second pause it rejected renewal of that expired generation. Disconnecting Wi-Fi revoked local remote permission. After a slow reader, network reassociation and a server restart, the diagnostic client measured the same 880,416-byte arena use on every connection. UI and IO reported Ready, ICC was connected, motors were disabled, remote permission was OFF, and the graphics counters recorded zero underruns, DMA errors or render failures. Worker stack high-water remained 9,284 bytes through these checks.

After a user-confirmed physical power cycle, the board restored its saved Wi-Fi connection and started the server automatically. The USB console reported 17,970 ms for OPC UA startup. A new OPC UA connection to the address reported by the board read model `1.0`, both cores Ready, ICC connected, motors disabled and remote permission OFF. The post-boot idle arena returned to 879,352 bytes with zero allocation failures.

This run qualifies short-duration supervision over this board's Wi-Fi connection. Powered motion and long-duration remote-motion endurance remain open. The earlier electrical fixture and endurance results record the separate motion qualification. [Motion qualification history](verification.md)

## Reproduction

The paired Remote tests take the Control sources and executable as CMake cache inputs. The example uses sibling checkouts.

```sh
cd ProtoMate_Remote
cmake --preset debug -DPROTOMATE_BUILD_TESTS=ON \
  -DPROTOMATE_CONTROL_SOURCE_DIR="$PWD/../ProtoMate_Control" \
  -DPROTOMATE_CONTROL_APPLICATION="$PWD/../ProtoMate_Control/build/debug-linux/Application"
cmake --build build/debug --target ProtoMate_ModelContract ProtoMate_CoreRuntime
ctest --test-dir build/debug -R '^opcua-' --output-on-failure
```

For board checks, set `OPCUA_ENDPOINT` to the address returned by the USB console's `network status`. Run the following in the Control checkout. The supervision check uses the USB console to grant permission, sends empty held-job lists, and revokes permission on exit. It was exercised with motor power physically disconnected.

```sh
build/opcua-venv/bin/python -m pytest -q scripts/tests/opcua/test_capacity.py \
  scripts/tests/opcua/test_metadata.py::test_hardware_metadata \
  scripts/tests/opcua/test_monitoring.py scripts/tests/opcua/test_transport.py
build/opcua-venv/bin/python scripts/opcua/hardware_recovery.py \
  --endpoint "$OPCUA_ENDPOINT" --check-supervision --output build/giga-recovery-v1
```
