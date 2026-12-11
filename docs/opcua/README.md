# Integrated OPC UA frontend

The development catalog uses `urn:protomate:control:v1` and model version `1.0`. The project owner decides when to change that version. Clients resolve that namespace URI when they connect. It serves anonymous clients using SecurityPolicy None over the controller hotspot or simulator loopback. Remote command permission starts OFF.

The application publishes 206 catalog entries (17 objects, 116 read-only process variables and 73 methods), with stable string NodeIds and bounded typed records. Default subscriptions publish at 100 ms (50 ms minimum), and no network read requests fresh IO work. The Linux and STM32 servers use the same reflected catalog. The capacity test exercises two sessions, four subscriptions and 64 monitored items; on the motor-disconnected GIGA, the v1 Qt client completed initialization, structured reads, monitoring, and 100 heartbeats at 100 ms intervals while rejecting renewal after expiry. Earlier endurance tests observed network delays exceeding the 500 ms control deadline, so long-duration remote-motion qualification remains open. [v1 measurements and qualification results](v1-verification.md)

The GUI, CLI and OPC UA use one motion client, planner and execution-job history. The server neither implements a second motion engine nor executes CLI text. The standalone [sample](../../examples/opcua_sample/README.md) remains separate and buildable.

- [Generated node and record reference](nodes.md)
- [Frozen machine-readable interface](interface.json)
- [Generated NodeSet2](ProtoMate.NodeSet2.xml)
- [Architecture, ownership and memory](architecture.md)
- [Current qualification results](v1-verification.md)
- [Earlier electrical motion and cold-start results](verification.md)
- [Python client](../../scripts/opcua/client.py)

## Engineering units

One reflected type graph drives codecs, recursive validation, runtime metadata, the manifest, node reference and NodeSet2. A module declares each physical quantity with its native `pnm::units` type and names the wire unit in the `Variable` annotation. For example, motors and rotary axes both store velocity as `pnm::units::AngularVelocity`. Motors publish `Units::rpm` and rotary axes publish `Units::deg_s`. Reflection checks that the annotated unit agrees with the C++ dimension, and the serializer writes the value in that unit as an OPC UA Double. Structured inputs and results can use the dimension's default wire unit or specify one in their `Field` annotation. Integer diagnostics specify their integer wire type and unit explicitly to preserve their range and exact representation. Every numeric leaf carries a physical unit or an identifier, count, index or flags role. Command inputs retain their bounds in the declared wire unit.

At the application boundary, `from_wire<Unit>` constructs a quantity from a numeric snapshot and `to_wire<Unit>` converts a typed request to the units expected by the existing application service. For example, 180 degrees per second becomes 30 rpm for a raw motor command. The wire unit choices, array shapes and UCUM dictionary references are part of the stable model.

Axis 1 and Axis 2 share `AxisTelemetry<AxisKind::Rotary>`. Axis 3 uses `AxisTelemetry<AxisKind::Linear>`. Each object binds a joint number that selects its snapshot, feedback validity and command destination.

The compile-time [generator](../../src/ui/opcua/catalog/EngineeringUnits.hpp) reflects over `pnm::units::Units` and `UnitTraits`; there is no hand-maintained unit table or description list. **Only units reached by the public catalog are retained in the application table.** The string identity comes from `ucumCode()`, the display symbol from the quantity's `suffix()`, and the description from reflected names: `DistanceUnits::mm` produces **`Distance in mm`**. This works for every current and future pneumo unit without a server-side mapping change.

Unit identities are case-sensitive UCUM expressions under `https://ucum.org`, including `mm`, `mm/s3`, `circ/(min.s2)`, `By`, `KiBy` and `kBy/s`. Memory diagnostics report bytes. Decimal and binary byte units have distinct identities.

`EUInformation.unitId` is constrained by OPC UA to Int32, so it is **-1** (no numeric ID). It never contains a hash or truncated UCUM expression. Each `EngineeringUnits` property has a standard **HasDictionaryEntry** reference to `nsu=https://ucum.org;s=<UCUM code>`, an instance of **SyntaxReferenceEntryType**. Clients resolve that namespace dynamically and read the string NodeId. The existing human-readable symbol and generated description remain in `EUInformation`.

The 21 used UCUM expressions share 21 dictionary objects. The current catalog exports **938 nodes**, including 206 public catalog entries and 177 engineering-unit properties. Unused units and redundant per-field code properties are not instantiated. Identical UCUM expressions share an identity even if different quantities use them (for example Unitless and Ratio both use `1`).

This follows [EUInformation's integer-ID contract](https://reference.opcfoundation.org/specs/OPC-10000-8/5.6.4.3), [UCUM string syntax-reference identities](https://reference.opcfoundation.org/specs/OPC-10000-8/6.3.2) and [HasDictionaryEntry on arbitrary source nodes](https://reference.opcfoundation.org/specs/OPC-10000-19/6.1). Ordinary clients can still display the EngineeringUnits value; clients doing unit conversion should follow the dictionary reference.

Nested record types have one shared `DataTypeRefinement` with `HasFieldDescription` variables. Method input/output descriptions and record-valued variables use `UsesDataTypeRefinement`; arrays link to their element refinement. Numeric quantities expose readonly `EngineeringUnits`; hard input limits use `AllowedRange`, not the percent-deadband semantics of `EURange`. String/array capacities and exact fixed dimensions are published. Descriptions carry metadata, not live field values.

Clients using the development namespace must switch to `urn:protomate:control:v1`. The public enums under `Types/Enums/` include `ApplicationState`, `ReceiptPhase`, `CoordinateKind`, `MotorBuffer`, `Severity`, `MotionFamily` and `ReportLevel`. The process models use the following conventions.


- Joint coordinates are named `axis1`/`axis2` in degrees and `axis3` in millimetres; Cartesian records name `x/y/z`, all millimetres.
- Separate `MotorMove`, `MotorHome`, `MotorSpeed` and `MotorDynamics` records avoid fields whose meaning changes by operation. Motor acceleration/jerk use rpm/s and rpm/s².
- Requested job targets declare their coordinate kind and typed branches. Heap and stack diagnostics use named byte/count/percentage fields.
- History pages return only populated records in bounded sequences; use `len(page.records)`, not a separate count or padded entries.
- Diagnostics expose `ReadHeap` and `ReadStacks` instead of the former formatted page.

`engineering_unit()` returns borrowed static strings; pass it to copying UA APIs and do not free the borrowed value. No native C++ object layout is sent over the network.

## Build and run

Use the existing project toolchain/container and SDK setup:

```sh
cmake --preset debug-linux
cmake --build --preset debug-linux
build/debug-linux/Application

cmake --preset giga-release
cmake --build --preset giga-release
python3 scripts/giga_program.py flash --build build/giga-release
```

The corresponding `release-linux` and `giga-debug` presets are supported. M4 does not link networking or open62541. `giga-motion-api-release` is an explicit motor-disconnected electrical fixture, not production firmware.

## Local network setup

The GIGA creates its own WPA2-Personal network on first boot.

1. Open **Settings → Network → Show key** on the controller. Join the displayed Wi-Fi network using that key.
2. Leave IPv4 on **Automatic (DHCP)**. The controller leases addresses from `192.168.4.2` through `192.168.4.11`. If a phone reports no internet, choose to stay connected.
3. Open `opc.tcp://192.168.4.1:4840`. Monitoring is available immediately. Commands require local permission and a control lease.

For manual IPv4, choose a distinct unused address outside the DHCP pool for each device, for example `192.168.4.20/24` or `192.168.4.21/24` (subnet mask `255.255.255.0`). Leave gateway and DNS blank when the client allows it. If it requires a router address, use `192.168.4.1`.

The board reserves 32 DHCP option entries per client. In the GIGA test, NetworkManager requested 17 options and obtained a lease on two consecutive joins. NetX also uses entries for options carried directly in the DHCP message. With the ten-client table, 32 entries save 320 bytes of network SDRAM compared with 64.

The hotspot name, passphrase and enabled state survive cold starts in two checked flash records. The flash stores the passphrase in cleartext and requires physical protection. The GUI hides the key again after 15 seconds or on leaving the page. Rotate the key to remove access for devices that know the previous one. The controller disconnects all sessions on a key or name change. Turning the hotspot back on restores monitoring availability.

USB commands are `network status|enable|disable|rotate|setup`. Setup prompts for the new hotspot name and passphrase. The USB provisioning helper is `python3 scripts/opcua_provision.py`. Use `opcua status|start|stop|restart` for the listener and `opcua remote on|off` for local command permission. Linux simulates hotspot settings in its own flash and listens at `opc.tcp://127.0.0.1:4840`.

## Client contract

Install the test/client dependencies into an isolated environment:

```sh
python3 -m venv build/opcua-venv
build/opcua-venv/bin/pip install -r examples/opcua_sample/requirements.txt
build/opcua-venv/bin/python scripts/opcua/client.py opc.tcp://192.168.4.1:4840
```

Use the address reported by your board. The example only reads by default. With calibrated/referenced hardware, locally granted permission and the usual commissioning precautions, `--axis 1 --distance 1` explicitly requests a one-degree relative move. It does not initialize, enable or reference implicitly.

The project [asyncua adapter](../../scripts/opcua/sdk_client.py) reads DataTypeDefinition attributes individually. Bulk SDK discovery exceeds the unchanged 16 KiB message limit; ordinary attribute reads are batched to the 32-node limit. This adapter does not retry commands.

1. Resolve the stable application namespace by URI. Stable NodeIds are strings, such as `ProtoMate/Axes/Axis1/MoveRelative`.
2. Read readiness, configuration identity, quality and freshness. A successful variable read is not proof of valid physical feedback. Check its OPC UA quality and the accompanying validity/provenance fields.
3. Obtain local permission, then call `System/BeginControl` to get a control generation.
4. Send `System/Heartbeat(generation, held_jobs)` every 100 ms. Send periodically without waiting indefinitely for each reply; the example bounds outstanding replies to eight and fails closed if they stall. This does not overcome a real network outage. The eight-entry array contains supervised held-jog job IDs and zero padding. Expiry is 500 ms, checked by the motion-client worker independently of the server and GUI.
5. Submit monotonically increasing request IDs within that generation. Repeating a retained ID returns its original receipt; an expired/unknown old ID is rejected. Do not use a new ID to blindly retry an uncertain command.
6. A `Receipt.submitted` result means local submission, **not IO acceptance or completion**. Follow `System/GetOperation` and the existing job ID through `Jobs/ReadPage` (eight rows maximum).
7. Serialize held-jog submission with heartbeat generation: add the returned job ID before sending the next heartbeat. An omitted held job requests stopping. A terminal job still named by an in-flight heartbeat is harmless and cannot be revived.
8. Release/cancel, session closure, permission revocation or heartbeat expiry cleans up that source's work. Axis/robot work uses controlled stopping; raw motor work retains abort semantics. No reconnect/replay/resume occurs automatically.

Independent local and remote jobs may coexist subject to existing family/axis admission. An active raw-motor queue belongs to one source; another session or local frontend cannot append to it. Explicit Stop/Abort/Disable remain shared system controls, whereas automatic session cleanup affects only that source.

Axis 1/2 coordinates are degrees, Axis 3 is millimetres, raw motors use shaft degrees/rpm, Cartesian destinations use millimetres. Robot dynamics are factors of configured limits. Zero dynamics select existing defaults where documented. Straight-line planning is preview-only; a rejected preview preserves the planner's reason.

Programs, presets, remote filesystem/shell, firmware updates and credential access are not exposed. GUI navigation, camera and numeric-entry widgets remain local. Message acknowledgement does not clear hardware faults.

## Remote GUI operations

`Settings/ReadMotionSettings` returns the active profile and revision, the current tuning values, and the effective limits for the editor. Keep the revision with the draft. Pass it and the complete typed draft to `Settings/SaveMotionSettings`. A successful submission returns an operation ID. Poll `System/GetOperation` for the durable result. If another editor changed the revision, reload the settings before applying edits. The commissioned mechanical profile is read-only over OPC UA.

`Diagnostics/ReadReportStatus` returns the applied cutoff, storage status, and crash-recorder availability warnings. `Diagnostics/SetReportLevel` saves the cutoff for ordinary log events. Follow its operation ID to distinguish a queued save from a completed write. Both settings writes require local remote permission and a live control generation.

`System` exposes the active motion family, telemetry freshness and failure, and mechanical configuration state. `Robot` exposes commanded joints, TCP and yaw alongside the existing estimates, with separate validity flags. Speed nodes report driver-specific quality. Diagnostics also exposes the number of active OPC UA sessions and the last and maximum 3D render durations and superseded requests.

## Extending the reflected interface

Add or edit an annotated member in the corresponding catalog module, such as `modules/Motors.hpp`. The top-level `Model` groups these modules into the public object tree. Input records live in `Requests.hpp` and output records in `Records.hpp`. A controlled method receives a `CommandCall&` and its domain arguments. Reflection adds the generation and request prefix to the wire signature. Methods delegate to the existing services through the call context.

The generator derives each public member name from its C++ spelling. Supply an explicit annotation ID for acronyms, legacy names or a source rename that must preserve the stable wire identity. Enums use independent wire names. The compile-time graph drives type and node registration, method argument metadata, validation, codecs and export. Only open62541's wire structures take part in binary serialization.

Review the generated JSON, NodeSet and readable reference together.

```sh
cmake --build build/debug-linux --target opcua-interface
cp build/debug-linux/opcua/interface/{interface.json,nodes.md,ProtoMate.NodeSet2.xml} docs/opcua/
build/opcua-venv/bin/python -m pytest -q scripts/tests/opcua/test_schema.py
```

Breaking identity/type changes require a model-version decision. Compile-time checks reject duplicate identities, unsupported types, missing descriptions/units/bounds and argument names colliding with generated nodes. Only explicitly annotated members become public nodes. The NodeSet2 is schema-validated and its field/argument metadata is compared with the running server.

## Reproducing verification

The current model uses the default 1 MiB GIGA and 2 MiB Linux arenas. In the Linux capacity test with the GUI operations, two sessions and four subscriptions received all 64 initial monitored values. The test read the new tuning and report records under load. Arena usage peaked at 1,583,472 of 2,097,152 bytes. The paired M4/M7 Release firmware also cross-built. The published on-board memory measurements predate these GUI additions. [GIGA verification report](v1-verification.md)

```sh
ctest --test-dir build/debug-linux --output-on-failure
build/opcua-venv/bin/python -m pytest -q scripts/tests/opcua/test_schema.py \
  scripts/tests/opcua/test_metadata.py scripts/tests/opcua/test_coexistence.py scripts/tests/opcua/test_motion.py
OPCUA_ENDPOINT=opc.tcp://192.168.4.1:4840 build/opcua-venv/bin/python -m pytest -q -s \
  scripts/tests/opcua/test_transport.py scripts/tests/opcua/test_capacity.py \
  scripts/tests/opcua/test_monitoring.py
```

The motion workflow starts its own native simulator. Do not run another Linux server on port 4840 concurrently. Run GUI latency/screenshot tests without concurrent compiler load.

Electrical tests require the explicit fixture, motor power disconnected, analyzer D0→A7, D1→D3, D2→D2, D3→D15 and common GND:

```sh
build/opcua-venv/bin/python scripts/opcua/hardware_motion.py \
  --endpoint opc.tcp://192.168.4.1:4840 --case coordinated --output build/my-opcua-capture
```

Cases are `raw`, `coordinated`, `stop`, `loss` and `session --seconds 600`. They retain unfiltered raw captures, hashes, pulse analysis, heartbeat timestamps and CLI diagnostics. They refuse firmware without the electrical-fixture driver marker and restore disabled motors/remote permission OFF in cleanup. Restore normal `giga-release` firmware after fixture testing.
