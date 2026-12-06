# ProtoMate OPC UA node reference

Namespace: `urn:protomate:control:v1` · model `1.0`.

Generated from [interface.json](interface.json); [NodeSet2](ProtoMate.NodeSet2.xml) describes the same model.

Commands require local permission, a supervised control generation and increasing request IDs. Receipts acknowledge submission, not completed motion. All times without an explicit UTC label are monotonic.

EngineeringUnits use reflected pneumo UCUM identities, suffixes and descriptions. Numeric EUInformation.unitId is -1; HasDictionaryEntry points to the exact UCUM string NodeId in https://ucum.org. Ordinary descriptions and size limits use standard DataTypeDefinition/Argument metadata. Shared DataTypeRefinement objects describe only fields with additional semantics; HasArgumentDescription variables are emitted only for additional argument semantics. AllowedRange is a hard input-validation range, not the OPC UA EURange used for percent deadband.

## `ProtoMate/System`



## `ProtoMate/System/ActiveMotionFamily`

Current motion ownership family

Read: `Types/Enums/MotionFamily` · Unspecified.

## `ProtoMate/System/TelemetryFresh`

Latest IO telemetry is fresh

Read: `Boolean` · Unspecified.

## `ProtoMate/System/TelemetryFailed`

IO connection failed

Read: `Boolean` · Unspecified.

## `ProtoMate/System/MechanicsConfigured`

A mechanical axis configuration is available

Read: `Boolean` · Unspecified.

## `ProtoMate/System/Simulation`

True for the native simulated plant

Read: `Boolean` · Unspecified.

## `ProtoMate/System/UIState`

UI controller state

Read: `Types/Enums/ApplicationState` · Unspecified.

## `ProtoMate/System/IOState`

Last reported IO controller state

Read: `Types/Enums/ApplicationState` · Unspecified.

## `ProtoMate/System/CombinedState`

Combined application state

Read: `Types/Enums/ApplicationState` · Unspecified.

## `ProtoMate/System/Connected`

ICC connection available

Read: `Boolean` · Unspecified.

## `ProtoMate/System/Initialized`

Initialization never enables motors

Read: `Boolean` · Unspecified.

## `ProtoMate/System/Enabled`

Commanded shared motor enable, not proof of energization

Read: `Boolean` · Unspecified.

## `ProtoMate/System/Readiness`

Actionable application readiness condition

Read: `String (≤159 UTF-8 bytes)` · Unspecified.

## `ProtoMate/System/Boot`

IO boot identity

Read: `UInt64` · Identifier.

## `ProtoMate/System/Configuration`

Mechanical configuration identity

Read: `UInt64` · Identifier.

## `ProtoMate/System/SnapshotRevision`

Coherent telemetry revision

Read: `UInt64` · Identifier.

## `ProtoMate/System/Age`

Age of last telemetry receipt

Read: `UInt64` · ms.

## `ProtoMate/System/RemotePermission`

Local GUI/CLI permission; OFF after boot

Read: `Boolean` · Unspecified.

## `ProtoMate/System/UTCValid`

Whether source timestamps have trustworthy UTC

Read: `Boolean` · Unspecified.

## `ProtoMate/System/BeginControl`

Explicitly begin a new supervised control generation; local permission must be ON

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `UInt64` | Identifier | Control generation identity |

## `ProtoMate/System/Heartbeat`

Renew control every 100 ms; list held jobs, pad unused entries with zero

Access: **cleanup**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `held_jobs` | `UInt64[8]` | Identifier | Held job identities; zero entries are unused |
| `result` | `Boolean` | Unspecified | Operation result |

## `ProtoMate/System/GetOperation`

Read the correlated outcome for this session

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `operation` | `UInt64` | Identifier | Correlated operation identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/System/Initialize`

Initialize disabled drivers; never enables automatically

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/System/Enable`

Explicitly enable initialized drivers

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/System/Disable`

Abort and disable through the reserved urgent path

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/System/Stop`

Controlled axis/robot stop; raw motor stop keeps its existing abort semantics

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/System/Abort`

Immediate cessation; invalidate references as defined by the existing API

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes`



## `ProtoMate/Axes/Axis1`

First rotary axis

## `ProtoMate/Axes/Axis1/CommandedPosition`

Commanded joint position

Read: `Double` · °.

## `ProtoMate/Axes/Axis1/FeedbackPosition`

Estimated feedback; see provenance and validity

Read: `Double` · °.

## `ProtoMate/Axes/Axis1/Velocity`

Reported velocity

Read: `Double` · deg/s.

## `ProtoMate/Axes/Axis1/Minimum`

Configured lower soft limit

Read: `Double` · °.

## `ProtoMate/Axes/Axis1/Maximum`

Configured upper soft limit

Read: `Double` · °.

## `ProtoMate/Axes/Axis1/MaximumSpeed`

Configured velocity limit

Read: `Double` · deg/s.

## `ProtoMate/Axes/Axis1/Referenced`

Successful reference established

Read: `Boolean` · Unspecified.

## `ProtoMate/Axes/Axis1/FeedbackValid`

Feedback validity

Read: `Boolean` · Unspecified.

## `ProtoMate/Axes/Axis1/EncoderFeedback`

Encoder if true; driver-phase estimate otherwise

Read: `Boolean` · Unspecified.

## `ProtoMate/Axes/Axis1/Owner`

Existing execution job ID, zero when idle

Read: `UInt64` · Identifier.

## `ProtoMate/Axes/Axis1/MoveRelative`

Relative axis move; native axis units and configured defaults

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/RotaryMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis1/MoveAbsolute`

Absolute axis move; requires reference

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/RotaryMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis1/Jog`

Timed or supervised held axis jog

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/RotaryJog` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis1/Home`

Existing axis reference procedure

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis1/Stop`

Controlled stop of axis or owning coordinated group

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis2`

Second rotary axis

## `ProtoMate/Axes/Axis2/CommandedPosition`

Commanded joint position

Read: `Double` · °.

## `ProtoMate/Axes/Axis2/FeedbackPosition`

Estimated feedback; see provenance and validity

Read: `Double` · °.

## `ProtoMate/Axes/Axis2/Velocity`

Reported velocity

Read: `Double` · deg/s.

## `ProtoMate/Axes/Axis2/Minimum`

Configured lower soft limit

Read: `Double` · °.

## `ProtoMate/Axes/Axis2/Maximum`

Configured upper soft limit

Read: `Double` · °.

## `ProtoMate/Axes/Axis2/MaximumSpeed`

Configured velocity limit

Read: `Double` · deg/s.

## `ProtoMate/Axes/Axis2/Referenced`

Successful reference established

Read: `Boolean` · Unspecified.

## `ProtoMate/Axes/Axis2/FeedbackValid`

Feedback validity

Read: `Boolean` · Unspecified.

## `ProtoMate/Axes/Axis2/EncoderFeedback`

Encoder if true; driver-phase estimate otherwise

Read: `Boolean` · Unspecified.

## `ProtoMate/Axes/Axis2/Owner`

Existing execution job ID, zero when idle

Read: `UInt64` · Identifier.

## `ProtoMate/Axes/Axis2/MoveRelative`

Relative axis move; native axis units and configured defaults

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/RotaryMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis2/MoveAbsolute`

Absolute axis move; requires reference

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/RotaryMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis2/Jog`

Timed or supervised held axis jog

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/RotaryJog` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis2/Home`

Existing axis reference procedure

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis2/Stop`

Controlled stop of axis or owning coordinated group

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis3`

Linear axis

## `ProtoMate/Axes/Axis3/CommandedPosition`

Commanded joint position

Read: `Double` · mm.

## `ProtoMate/Axes/Axis3/FeedbackPosition`

Estimated feedback; see provenance and validity

Read: `Double` · mm.

## `ProtoMate/Axes/Axis3/Velocity`

Reported velocity

Read: `Double` · mm/s.

## `ProtoMate/Axes/Axis3/Minimum`

Configured lower soft limit

Read: `Double` · mm.

## `ProtoMate/Axes/Axis3/Maximum`

Configured upper soft limit

Read: `Double` · mm.

## `ProtoMate/Axes/Axis3/MaximumSpeed`

Configured velocity limit

Read: `Double` · mm/s.

## `ProtoMate/Axes/Axis3/Referenced`

Successful reference established

Read: `Boolean` · Unspecified.

## `ProtoMate/Axes/Axis3/FeedbackValid`

Feedback validity

Read: `Boolean` · Unspecified.

## `ProtoMate/Axes/Axis3/EncoderFeedback`

Encoder if true; driver-phase estimate otherwise

Read: `Boolean` · Unspecified.

## `ProtoMate/Axes/Axis3/Owner`

Existing execution job ID, zero when idle

Read: `UInt64` · Identifier.

## `ProtoMate/Axes/Axis3/MoveRelative`

Relative axis move; native axis units and configured defaults

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/LinearMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis3/MoveAbsolute`

Absolute axis move; requires reference

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/LinearMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis3/Jog`

Timed or supervised held axis jog

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/LinearJog` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis3/Home`

Existing axis reference procedure

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Axes/Axis3/Stop`

Controlled stop of axis or owning coordinated group

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Robot`



## `ProtoMate/Robot/CommandedJoints`

Referenced commanded joints

Read: `Types/JointPosition` · Unspecified.

## `ProtoMate/Robot/CommandedTCP`

Commanded work-frame TCP from forward kinematics

Read: `Double[3]` · mm.

## `ProtoMate/Robot/CommandedYaw`

Commanded work-frame yaw from forward kinematics

Read: `Double` · °.

## `ProtoMate/Robot/PoseValid`

A referenced commanded joint pose is available

Read: `Boolean` · Unspecified.

## `ProtoMate/Robot/CartesianPoseValid`

A referenced commanded Cartesian solution is available

Read: `Boolean` · Unspecified.

## `ProtoMate/Robot/CartesianFeedbackValid`

A valid estimated Cartesian feedback solution is available

Read: `Boolean` · Unspecified.

## `ProtoMate/Robot/Joints`

Estimated feedback joints: degrees, degrees, millimetres

Read: `Types/JointPosition` · Unspecified.

## `ProtoMate/Robot/EstimatedTCP`

Mixed encoder/driver-phase estimate; not fully measured TCP

Read: `Double[3]` · mm.

## `ProtoMate/Robot/DerivedYaw`

Derived yaw, not an independent axis

Read: `Double` · °.

## `ProtoMate/Robot/FeedbackValid`

Configuration, reference and feedback are valid

Read: `Boolean` · Unspecified.

## `ProtoMate/Robot/Configured`

Geometry/workspace configuration is present

Read: `Boolean` · Unspecified.

## `ProtoMate/Robot/Jog`

Existing Cartesian velocity jog; timed or supervised held motion

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/CartesianJog` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Robot/Home`

Reference all axes in the configured sequence

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Robot/Stop`

Stop the owning robot job

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Robot/MoveJointsRelative`

Existing application JointRelative operation; no automatic preemption

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/JointMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Robot/MoveJointsAbsolute`

Existing application JointAbsolute operation; no automatic preemption

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/JointMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Robot/MovePointRelative`

Existing application PointRelative operation; no automatic preemption

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/CartesianMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Robot/MovePointAbsolute`

Existing application PointAbsolute operation; no automatic preemption

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/CartesianMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors`



## `ProtoMate/Motors/M1`



## `ProtoMate/Motors/M1/CommandedPosition`

Shaft degrees

Read: `Double` · °.

## `ProtoMate/Motors/M1/FeedbackPosition`

Shaft feedback degrees; validity published separately

Read: `Double` · °.

## `ProtoMate/Motors/M1/Velocity`

Shaft speed

Read: `Double` · rpm.

## `ProtoMate/Motors/M1/Driver`

Configured driver type

Read: `String (≤31 UTF-8 bytes)` · Unspecified.

## `ProtoMate/Motors/M1/Ready`

Reported driver readiness

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M1/Fault`

Active or latched driver fault

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M1/FaultCode`

Typed driver fault code

Read: `UInt32` · Index.

## `ProtoMate/Motors/M1/Warning`

Reported driver warning

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M1/ReferenceSwitch`

Reference/hard-limit input

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M1/FeedbackValid`

Feedback is valid

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M1/EncoderFeedback`

Encoder if true; driver-phase estimate otherwise

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M1/Owner`

Existing job ID

Read: `UInt64` · Identifier.

## `ProtoMate/Motors/M1/ReadDefaults`

Cached raw motor dynamics; no IO request

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/MotorDefaults` | Unspecified | Operation result |

## `ProtoMate/Motors/M1/MoveRelative`

Existing raw motor MotorRelative semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M1/MoveAbsolute`

Existing raw motor MotorAbsolute semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M1/Home`

Existing raw motor MotorHome semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorHome` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M1/SetSpeed`

Existing raw motor MotorSpeed semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorSpeed` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M1/SetDefaults`

Existing raw motor MotorDefaults semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorDynamics` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M1/Abort`

Immediate raw motor abort and existing reference invalidation

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M2`



## `ProtoMate/Motors/M2/CommandedPosition`

Shaft degrees

Read: `Double` · °.

## `ProtoMate/Motors/M2/FeedbackPosition`

Shaft feedback degrees; validity published separately

Read: `Double` · °.

## `ProtoMate/Motors/M2/Velocity`

Shaft speed

Read: `Double` · rpm.

## `ProtoMate/Motors/M2/Driver`

Configured driver type

Read: `String (≤31 UTF-8 bytes)` · Unspecified.

## `ProtoMate/Motors/M2/Ready`

Reported driver readiness

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M2/Fault`

Active or latched driver fault

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M2/FaultCode`

Typed driver fault code

Read: `UInt32` · Index.

## `ProtoMate/Motors/M2/Warning`

Reported driver warning

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M2/ReferenceSwitch`

Reference/hard-limit input

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M2/FeedbackValid`

Feedback is valid

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M2/EncoderFeedback`

Encoder if true; driver-phase estimate otherwise

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M2/Owner`

Existing job ID

Read: `UInt64` · Identifier.

## `ProtoMate/Motors/M2/ReadDefaults`

Cached raw motor dynamics; no IO request

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/MotorDefaults` | Unspecified | Operation result |

## `ProtoMate/Motors/M2/MoveRelative`

Existing raw motor MotorRelative semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M2/MoveAbsolute`

Existing raw motor MotorAbsolute semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M2/Home`

Existing raw motor MotorHome semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorHome` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M2/SetSpeed`

Existing raw motor MotorSpeed semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorSpeed` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M2/SetDefaults`

Existing raw motor MotorDefaults semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorDynamics` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M2/Abort`

Immediate raw motor abort and existing reference invalidation

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M3`



## `ProtoMate/Motors/M3/CommandedPosition`

Shaft degrees

Read: `Double` · °.

## `ProtoMate/Motors/M3/FeedbackPosition`

Shaft feedback degrees; validity published separately

Read: `Double` · °.

## `ProtoMate/Motors/M3/Velocity`

Shaft speed

Read: `Double` · rpm.

## `ProtoMate/Motors/M3/Driver`

Configured driver type

Read: `String (≤31 UTF-8 bytes)` · Unspecified.

## `ProtoMate/Motors/M3/Ready`

Reported driver readiness

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M3/Fault`

Active or latched driver fault

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M3/FaultCode`

Typed driver fault code

Read: `UInt32` · Index.

## `ProtoMate/Motors/M3/Warning`

Reported driver warning

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M3/ReferenceSwitch`

Reference/hard-limit input

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M3/FeedbackValid`

Feedback is valid

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M3/EncoderFeedback`

Encoder if true; driver-phase estimate otherwise

Read: `Boolean` · Unspecified.

## `ProtoMate/Motors/M3/Owner`

Existing job ID

Read: `UInt64` · Identifier.

## `ProtoMate/Motors/M3/ReadDefaults`

Cached raw motor dynamics; no IO request

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/MotorDefaults` | Unspecified | Operation result |

## `ProtoMate/Motors/M3/MoveRelative`

Existing raw motor MotorRelative semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M3/MoveAbsolute`

Existing raw motor MotorAbsolute semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M3/Home`

Existing raw motor MotorHome semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorHome` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M3/SetSpeed`

Existing raw motor MotorSpeed semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorSpeed` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M3/SetDefaults`

Existing raw motor MotorDefaults semantics; shaft units

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/MotorDynamics` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Motors/M3/Abort`

Immediate raw motor abort and existing reference invalidation

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Planning`



## `ProtoMate/Planning/PreviewJoints`

Existing application PreviewJoint operation; no automatic preemption

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/JointMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Planning/PreviewPoint`

Existing application PreviewPoint operation; no automatic preemption

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/CartesianMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Planning/PreviewLine`

Existing application PreviewLine operation; no automatic preemption

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `motion` | `Types/CartesianMove` | Unspecified | Validated command parameters |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Planning/ReadPage`

At most eight preview records; previews are not execution jobs

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `offset` | `UInt32` | Index [0, 32] | Zero-based page offset |
| `result` | `Types/JobPage` | Unspecified | Operation result |

## `ProtoMate/Planning/ReadResult`

Preview endpoints and certified bounds; never executable, motor peaks in pulse units

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `job` | `UInt64` | Identifier | Existing job identity |
| `result` | `Types/PreviewResult` | Unspecified | Operation result |

## `ProtoMate/Planning/Cancel`

Cancel an existing preview

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `job` | `UInt64` | Identifier | Existing job identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Jobs`



## `ProtoMate/Jobs/ReadPage`

At most eight existing execution jobs per page

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `offset` | `UInt32` | Index [0, 32] | Zero-based page offset |
| `result` | `Types/JobPage` | Unspecified | Operation result |

## `ProtoMate/Jobs/Cancel`

Cancel preparation or request the owning job's existing stop behavior

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `job` | `UInt64` | Identifier | Existing job identity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/IO`



## `ProtoMate/IO/ReferenceSwitches`

Active reference/hard-limit inputs, ordered M1–M3

Read: `Boolean[3]` · Unspecified.

## `ProtoMate/IO/DriverFaults`

Reported/latched driver faults, ordered M1–M3

Read: `Boolean[3]` · Unspecified.

## `ProtoMate/IO/DriverWarnings`

Reported driver warnings, ordered M1–M3

Read: `Boolean[3]` · Unspecified.

## `ProtoMate/IO/DriverReady`

Reported readiness, not proof of energization

Read: `Boolean[3]` · Unspecified.

## `ProtoMate/IO/EnableCommand`

Commanded shared enable; not independent power feedback

Read: `Boolean` · Unspecified.

## `ProtoMate/Messages`



## `ProtoMate/Messages/Revision`

Shared message history revision

Read: `UInt64` · Identifier.

## `ProtoMate/Messages/ReadPage`

Latest eight shared application messages, newest first; times are monotonic

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `offset` | `UInt32` | Index [0, 8] | Zero-based page offset |
| `result` | `Types/MessagePage` | Unspecified | Operation result |

## `ProtoMate/Messages/Acknowledge`

Acknowledge history through sequence; never clears underlying hardware faults

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `through_sequence` | `UInt64` | Identifier | Message sequence to acknowledge through |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Settings`



## `ProtoMate/Settings/Brightness`

Applied backlight percentage

Read: `UInt32` · %.

## `ProtoMate/Settings/ReadConfiguration`

Cached mechanical configuration and calibration; unavailable when unconfigured

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/MechanicalConfiguration` | Unspecified | Operation result |

## `ProtoMate/Settings/ReadMotionSettings`

Read active commissioning identity, operator tuning and effective editing limits

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/MotionSettings` | Unspecified | Operation result |

## `ProtoMate/Settings/SaveMotionSettings`

Queue validated changes to motion.toml for this revision; GetOperation reports the durable result

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `revision` | `UInt64` | Identifier | Revision returned by ReadMotionSettings |
| `tuning` | `Types/MotionTuning` | Unspecified | Complete operator tuning draft |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Settings/SetBrightness`

Enqueue display brightness 0–100 percent; readback reports applied value

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `percent` | `UInt32` | % [0, 100] | Backlight brightness |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Diagnostics`



## `ProtoMate/Diagnostics/OpcUaClients`

Active application OPC UA sessions

Read: `UInt32` · Count.

## `ProtoMate/Diagnostics/SceneLastRender`

Duration of the last rendered 3D scene

Read: `UInt64` · µs.

## `ProtoMate/Diagnostics/SceneMaximumRender`

Peak duration of one 3D scene render

Read: `UInt64` · µs.

## `ProtoMate/Diagnostics/SceneReplaced`

3D render requests superseded before completion

Read: `UInt64` · Count.

## `ProtoMate/Diagnostics/OpcUaCapacity`

Reserved OPC UA arena capacity

Read: `UInt64` · bytes.

## `ProtoMate/Diagnostics/OpcUaUsed`

Current arena allocation including allocator overhead

Read: `UInt64` · bytes.

## `ProtoMate/Diagnostics/OpcUaPeak`

Peak arena allocation

Read: `UInt64` · bytes.

## `ProtoMate/Diagnostics/OpcUaAllocationFailures`

Failed arena allocation requests

Read: `UInt64` · Count.

## `ProtoMate/Diagnostics/ReadReportStatus`

Read report archive and crash recorder status

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/ReportStatus` | Unspecified | Operation result |

## `ProtoMate/Diagnostics/SetReportLevel`

Persist the ordinary report cutoff; follow GetOperation for the storage result

Access: **command**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `generation` | `UInt64` | Identifier | Supervised control generation |
| `request` | `UInt64` | Identifier | Monotonically increasing request identity |
| `level` | `Types/Enums/ReportLevel` | Unspecified | Minimum ordinary report severity |
| `result` | `Types/Receipt` | Unspecified | Operation result |

## `ProtoMate/Diagnostics/ReadQueues`

Bounded ordinary/urgent application admission; full queues return explicit rejection

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/FrontendQueues` | Unspecified | Operation result |

## `ProtoMate/Diagnostics/ReadNetwork`

Cached network state and bounded allocator/packet-pool diagnostics; excludes credentials

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/NetworkDiagnostics` | Unspecified | Operation result |

## `ProtoMate/Diagnostics/RefreshMemory`

Queue an asynchronous UI/IO heap or stack snapshot; false means another query is pending

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `io` | `Boolean` | Unspecified | IO controller when true; UI otherwise |
| `stacks` | `Boolean` | Unspecified | Stack diagnostics when true; heap otherwise |
| `result` | `Boolean` | Unspecified | Operation result |

## `ProtoMate/Diagnostics/ReadGraphics`

Read cached GUI and renderer counters; no rendering work

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/Graphics` | Unspecified | Operation result |

## `ProtoMate/Diagnostics/ReadHeap`

Cached typed heap snapshot; no implicit IO query

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `result` | `Types/HeapSnapshot` | Unspecified | Operation result |

## `ProtoMate/Diagnostics/ReadStacks`

Cached typed stack records; at most six per page

Access: **read**.

| Argument | Type | Units / bounds | Description |
|---|---|---|---|
| `offset` | `UInt32` | Index [0, 64] | Zero-based page offset |
| `result` | `Types/StackPage` | Unspecified | Operation result |

## `ProtoMate/Capabilities`



## `ProtoMate/Capabilities/ModelVersion`

Version of the frozen node-ID manifest

Read: `String (≤31 UTF-8 bytes)` · Unspecified.

## `ProtoMate/Capabilities/Programs`

Program execution is unavailable

Read: `Boolean` · Unspecified.

## `ProtoMate/Capabilities/Presets`

Saved-position management is unavailable

Read: `Boolean` · Unspecified.

## `ProtoMate/Capabilities/MinimumSamplingInterval`

Minimum supported sampling interval

Read: `UInt32` · ms.

## `ProtoMate/Capabilities/MaximumSessions`

Active session capacity

Read: `UInt32` · Count.

## `ProtoMate/Capabilities/ResourceLimits`

Named resource capacities and supervision intervals

Read: `Types/ResourceLimits` · Unspecified.

## `Types/Enums/MotionFamily`

| Enumerator | Value |
|---|---:|
| None | 0 |
| Motor | 1 |
| Axis | 2 |
| Robot | 3 |

## `Types/Enums/ApplicationState`

| Enumerator | Value |
|---|---:|
| Starting | 0 |
| Ready | 1 |
| Stopping | 2 |
| Stopped | 3 |
| Fault | 4 |

## `Types/Enums/ReceiptPhase`

| Enumerator | Value |
|---|---:|
| Submitted | 0 |
| Completed | 1 |
| Rejected | 2 |
| Unknown | 3 |

## `Types/Receipt`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `operation` | `UInt64` | Identifier | Operation |
| `job` | `UInt64` | Identifier | Job |
| `submitted` | `Boolean` | Unspecified | Submitted |
| `phase` | `Types/Enums/ReceiptPhase` | Unspecified | Phase |
| `reason` | `String (≤159 UTF-8 bytes)` | Unspecified | Reason |

## `Types/RotaryMove`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `position` | `Double` | ° [-1000000, 1000000] | Target or displacement |
| `speed` | `Double` | deg/s [0, 1000000] | Zero selects configured default |
| `acceleration` | `Double` | deg/s² [0, 1000000000000] | Zero selects configured acceleration default |
| `deceleration` | `Double` | deg/s² [0, 1000000000000] | Zero selects configured acceleration default |
| `jerk` | `Double` | deg/s3 [0, 1000000000000000] | Zero selects configured jerk default |
| `timeout` | `Double` | s [0, 3600] | Zero selects configured timeout |

## `Types/RotaryJog`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `speed` | `Double` | deg/s [-1000000, 1000000] | Signed joint velocity |
| `duration` | `Double` | s [0, 3600] | Time before deceleration is requested |
| `held` | `Boolean` | Unspecified | Requires explicit held-job heartbeat supervision |
| `acceleration` | `Double` | deg/s² [0, 1000000000000] | Zero selects configured acceleration default |
| `deceleration` | `Double` | deg/s² [0, 1000000000000] | Zero selects configured acceleration default |
| `jerk` | `Double` | deg/s3 [0, 1000000000000000] | Zero selects configured jerk default |
| `timeout` | `Double` | s [0, 3600] | Zero selects configured timeout |

## `Types/LinearMove`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `position` | `Double` | mm [-1000000, 1000000] | Target or displacement |
| `speed` | `Double` | mm/s [0, 1000000] | Zero selects configured default |
| `acceleration` | `Double` | mm/s² [0, 1000000000000] | Zero selects configured acceleration default |
| `deceleration` | `Double` | mm/s² [0, 1000000000000] | Zero selects configured acceleration default |
| `jerk` | `Double` | mm/s3 [0, 1000000000000000] | Zero selects configured jerk default |
| `timeout` | `Double` | s [0, 3600] | Zero selects configured timeout |

## `Types/LinearJog`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `speed` | `Double` | mm/s [-1000000, 1000000] | Signed joint velocity |
| `duration` | `Double` | s [0, 3600] | Time before deceleration is requested |
| `held` | `Boolean` | Unspecified | Requires explicit held-job heartbeat supervision |
| `acceleration` | `Double` | mm/s² [0, 1000000000000] | Zero selects configured acceleration default |
| `deceleration` | `Double` | mm/s² [0, 1000000000000] | Zero selects configured acceleration default |
| `jerk` | `Double` | mm/s3 [0, 1000000000000000] | Zero selects configured jerk default |
| `timeout` | `Double` | s [0, 3600] | Zero selects configured timeout |

## `Types/JointPosition`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `axis1` | `Double` | ° [-1000000, 1000000] | Axis 1 rotary coordinate |
| `axis2` | `Double` | ° [-1000000, 1000000] | Axis 2 rotary coordinate |
| `axis3` | `Double` | mm [-1000000, 1000000] | Axis 3 linear coordinate |

## `Types/CartesianJog`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `direction` | `Double[3]` | Quantity [-1, 1] | Cartesian direction, normalized by the existing planner |
| `speed` | `Double` | Quantity [0, 1] | Configured velocity factor |
| `duration` | `Double` | s [0, 3600] | Time before deceleration is requested |
| `held` | `Boolean` | Unspecified | Requires held-job heartbeat supervision |
| `acceleration` | `Double` | Quantity [0, 1] | Configured dynamics factors; zero selects default |
| `deceleration` | `Double` | Quantity [0, 1] | Configured dynamics factors; zero selects default |
| `jerk` | `Double` | Quantity [0, 1] | Configured dynamics factors; zero selects default |
| `timeout` | `Double` | s [0, 3600] | Zero selects configured timeout |

## `Types/JointMove`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `position` | `Types/JointPosition` | Unspecified | Requested destination or displacement |
| `speed` | `Double` | Quantity [0, 1] | Configured velocity factor; zero selects default |
| `acceleration` | `Double` | Quantity [0, 1] | Configured acceleration factor; zero selects default |
| `deceleration` | `Double` | Quantity [0, 1] | Configured deceleration factor; zero selects default |
| `jerk` | `Double` | Quantity [0, 1] | Configured jerk factor; zero selects default |
| `timeout` | `Double` | s [0, 3600] | Zero selects configured timeout |

## `Types/CartesianPosition`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `x` | `Double` | mm [-1000000, 1000000] | Work-frame X coordinate |
| `y` | `Double` | mm [-1000000, 1000000] | Work-frame Y coordinate |
| `z` | `Double` | mm [-1000000, 1000000] | Work-frame Z coordinate |

## `Types/CartesianMove`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `position` | `Types/CartesianPosition` | Unspecified | Requested destination or displacement |
| `speed` | `Double` | Quantity [0, 1] | Configured velocity factor; zero selects default |
| `acceleration` | `Double` | Quantity [0, 1] | Configured acceleration factor; zero selects default |
| `deceleration` | `Double` | Quantity [0, 1] | Configured deceleration factor; zero selects default |
| `jerk` | `Double` | Quantity [0, 1] | Configured jerk factor; zero selects default |
| `timeout` | `Double` | s [0, 3600] | Zero selects configured timeout |

## `Types/MotorDefaults`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `available` | `Boolean` | Unspecified | Available |
| `acceleration` | `Double` | rpm/s | Shaft acceleration |
| `deceleration` | `Double` | rpm/s | Shaft acceleration |
| `jerk` | `Double` | rpm/s² | Shaft jerk |

## `Types/Enums/MotorBuffer`

| Enumerator | Value |
|---|---:|
| Aborting | 0 |
| Buffered | 1 |
| BlendingLow | 2 |
| BlendingPrevious | 3 |
| BlendingNext | 4 |
| BlendingHigh | 5 |

## `Types/MotorMove`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `position` | `Double` | ° [-1000000000, 1000000000] | Shaft target or displacement |
| `speed` | `Double` | rpm [-1000000, 1000000] | Shaft velocity |
| `acceleration` | `Double` | rpm/s [0, 1000000000000] | Zero selects configured acceleration |
| `deceleration` | `Double` | rpm/s [0, 1000000000000] | Zero selects configured acceleration |
| `jerk` | `Double` | rpm/s² [0, 1000000000000000] | Zero selects configured jerk |
| `timeout` | `Double` | s [0, 3600] | Zero selects configured timeout |
| `buffer` | `Types/Enums/MotorBuffer` | Unspecified | Raw queue buffering mode |
| `confirm_replacement` | `Boolean` | Unspecified | Explicitly confirm replacement; cannot replace another source's queue |

## `Types/MotorHome`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `speed` | `Double` | rpm [-1000000, 1000000] | Signed seek velocity |
| `latch` | `Double` | rpm [0, 1000000] | Slow latch speed |
| `acceleration` | `Double` | rpm/s [0, 1000000000000] | Zero selects configured acceleration |
| `deceleration` | `Double` | rpm/s [0, 1000000000000] | Zero selects configured acceleration |
| `jerk` | `Double` | rpm/s² [0, 1000000000000000] | Zero selects configured jerk |
| `timeout` | `Double` | s [0, 3600] | Zero selects configured timeout |
| `confirm_replacement` | `Boolean` | Unspecified | Confirm replacement of own active raw queue |

## `Types/MotorSpeed`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `speed` | `Double` | rpm [-1000000, 1000000] | Requested shaft velocity |

## `Types/MotorDynamics`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `acceleration` | `Double` | rpm/s [0, 1000000000000] | Shaft acceleration |
| `deceleration` | `Double` | rpm/s [0, 1000000000000] | Shaft acceleration |
| `jerk` | `Double` | rpm/s² [0, 1000000000000000] | Shaft jerk |

## `Types/Enums/CoordinateKind`

| Enumerator | Value |
|---|---:|
| None | 0 |
| Motor | 1 |
| Joints | 2 |
| Cartesian | 3 |
| Reference | 4 |
| JointJog | 5 |
| CartesianJog | 6 |

## `Types/JointVelocity`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `axis1` | `Double` | deg/s | Axis 1 dynamics |
| `axis2` | `Double` | deg/s | Axis 2 dynamics |
| `axis3` | `Double` | mm/s | Axis 3 dynamics |

## `Types/JobTarget`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `kind` | `Types/Enums/CoordinateKind` | Unspecified | Only the selected coordinate payload is valid |
| `motor` | `Double[3]` | ° | Raw motor shaft target |
| `joints` | `Types/JointPosition` | Unspecified | Joint target |
| `cartesian` | `Types/CartesianPosition` | Unspecified | Cartesian target |
| `velocity` | `Types/JointVelocity` | Unspecified | Joint jog speed |
| `direction` | `Double[3]` | Quantity | Cartesian jog direction |
| `duration` | `Double` | s | Jog duration before stopping is requested |
| `held` | `Boolean` | Unspecified | Jog requires held-input supervision |

## `Types/Job`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `id` | `UInt64` | Identifier | Id |
| `source` | `UInt64` | Identifier | Source |
| `state` | `UInt32` | Index | State |
| `family` | `UInt32` | Index | Family |
| `axes` | `UInt32` | Flags | Axes |
| `terminal` | `Boolean` | Unspecified | Terminal |
| `preview` | `Boolean` | Unspecified | Preview |
| `busy_owner` | `UInt64` | Identifier | Busy owner |
| `duration` | `Double` | s | Execution duration |
| `endpoint_steps` | `Double[3]` | Count | Quantized M1/M2/M3 pulse positions |
| `requested` | `Types/JobTarget` | Unspecified | Requested target with explicit coordinate space |
| `relative` | `Boolean` | Unspecified | Relative |
| `detail` | `String (≤95 UTF-8 bytes)` | Unspecified | Detail |

## `Types/JobPage`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `offset` | `UInt32` | Index | Offset |
| `records` | `Types/Job[≤8]` | Unspecified | Records |

## `Types/PreviewResult`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `available` | `Boolean` | Unspecified | Available |
| `state` | `UInt32` | Index | Preview lifecycle state |
| `error` | `UInt32` | Index | Planning error code |
| `segments` | `UInt32` | Count | Certified segment count |
| `id` | `UInt64` | Identifier | Id |
| `source` | `UInt64` | Identifier | Source |
| `duration` | `Double` | s | Duration |
| `approximation_mm` | `Double` | mm | Separate approximation and step-quantization bounds |
| `quantization_mm` | `Double` | mm | Separate approximation and step-quantization bounds |
| `endpoint_joints` | `Types/JointPosition` | Unspecified | Joint endpoint |
| `endpoint_tcp` | `Double[3]` | mm | Work-frame TCP |
| `peak_velocity` | `Double[3]` | Hz | M1/M2/M3 STEP event frequency |
| `peak_acceleration` | `Double[3]` | Hz/s | Rate of change of STEP event frequency |
| `peak_jerk` | `Double[3]` | Hz/s² | Second derivative of STEP event frequency |

## `Types/Enums/Severity`

| Enumerator | Value |
|---|---:|
| Info | 0 |
| Warning | 1 |
| Error | 2 |

## `Types/ApplicationMessage`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `sequence` | `UInt64` | Identifier | Message sequence |
| `time_ms` | `UInt64` | ms | Monotonic timestamp |
| `operation` | `UInt64` | Identifier | Related operation |
| `severity` | `Types/Enums/Severity` | Unspecified | Severity |
| `acknowledged` | `Boolean` | Unspecified | Acknowledged |
| `text` | `String (≤159 UTF-8 bytes)` | Unspecified | Text |

## `Types/MessagePage`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `revision` | `UInt64` | Identifier | Revision |
| `records` | `Types/ApplicationMessage[≤8]` | Unspecified | Records |

## `Types/JointAcceleration`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `axis1` | `Double` | deg/s² | Axis 1 dynamics |
| `axis2` | `Double` | deg/s² | Axis 2 dynamics |
| `axis3` | `Double` | mm/s² | Axis 3 dynamics |

## `Types/JointJerk`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `axis1` | `Double` | deg/s3 | Axis 1 dynamics |
| `axis2` | `Double` | deg/s3 | Axis 2 dynamics |
| `axis3` | `Double` | mm/s3 | Axis 3 dynamics |

## `Types/MechanicalConfiguration`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `available` | `Boolean` | Unspecified | Available |
| `calibrated` | `Boolean` | Unspecified | Calibrated |
| `simulation` | `Boolean` | Unspecified | Simulation |
| `kinematics` | `Boolean` | Unspecified | Kinematics |
| `neutral_available` | `Boolean` | Unspecified | Neutral available |
| `identity` | `UInt64` | Identifier | Identity |
| `hardware` | `UInt64` | Identifier | Hardware |
| `motor_for_axis` | `UInt32[3]` | Index | One-based axis/motor indices |
| `home_order` | `UInt32[3]` | Index | One-based axis/motor indices |
| `opposite` | `Boolean[3]` | Unspecified | Axis polarity and homing configuration |
| `home_configured` | `Boolean[3]` | Unspecified | Axis polarity and homing configuration |
| `home_positive` | `Boolean[3]` | Unspecified | Axis polarity and homing configuration |
| `reduction` | `Double[3]` | Quantity | Motor revolutions per output revolution |
| `reference` | `Types/JointPosition` | Unspecified | Joint coordinates |
| `minimum` | `Types/JointPosition` | Unspecified | Joint coordinates |
| `maximum` | `Types/JointPosition` | Unspecified | Joint coordinates |
| `neutral` | `Types/JointPosition` | Unspecified | Joint coordinates |
| `velocity` | `Types/JointVelocity` | Unspecified | Joint velocity limits |
| `acceleration` | `Types/JointAcceleration` | Unspecified | Joint acceleration limits |
| `deceleration` | `Types/JointAcceleration` | Unspecified | Joint acceleration limits |
| `jerk` | `Types/JointJerk` | Unspecified | Joint jerk limits |
| `motor_step_degrees` | `Double[3]` | ° | M1/M2/M3 electrical step angles |
| `base_mm` | `Double[3]` | mm | Millimetres |
| `tool_mm` | `Double[3]` | mm | Millimetres |
| `work_mm` | `Double[3]` | mm | Millimetres |
| `workspace_min_mm` | `Double[3]` | mm | Millimetres |
| `workspace_max_mm` | `Double[3]` | mm | Millimetres |
| `home_seek_rpm` | `Double[3]` | rpm | Shaft rpm |
| `home_latch_rpm` | `Double[3]` | rpm | Shaft rpm |
| `home_timeout_s` | `Double[3]` | s | Duration |
| `links_mm` | `Double[2]` | mm | Arm lengths |
| `screw_lead_mm` | `Double` | mm/rev | Linear travel per screw revolution |
| `base_yaw_deg` | `Double` | ° | Degrees |
| `tool_yaw_deg` | `Double` | ° | Degrees |
| `work_yaw_deg` | `Double` | ° | Degrees |
| `approximation_mm` | `Double` | mm | Numerical approximation budget; excludes quantization and mechanics |

## `Types/MotionTuning`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `seek` | `Double[3]` | rpm [0, 1000000] | Positive reference approach shaft speeds by shoulder, elbow, Z |
| `latch` | `Double[3]` | rpm [0, 1000000] | Positive re-latch shaft speeds below each seek speed |
| `timeout` | `Double[3]` | s [0, 90] | Reference timeouts by shoulder, elbow, Z |
| `rotary_return` | `Double[2]` | deg/s [0, 1000000] | Return-to-neutral speeds for shoulder and elbow |
| `linear_return` | `Double` | mm/s [0, 1000000] | Return-to-neutral speed for Z |
| `feed` | `Double` | mm/s [0, 1000000] | Default Cartesian feed |
| `rotary_steps` | `Double[3]` | ° [0, 1000000] | Increasing positive rotary jog increments |
| `linear_steps` | `Double[3]` | mm [0, 1000000] | Increasing positive linear jog increments |

## `Types/MotionSettings`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `available` | `Boolean` | Unspecified | An active profile provides editable tuning |
| `revision` | `UInt64` | Identifier | Active settings revision for optimistic concurrency |
| `hardware` | `UInt64` | Identifier | Hardware fingerprint |
| `profile` | `String (≤95 UTF-8 bytes)` | Unspecified | Commissioned profile identifier |
| `profile_revision` | `UInt32` | Identifier | Commissioned profile revision |
| `status` | `String (≤191 UTF-8 bytes)` | Unspecified | Current tuning source or commissioning issue |
| `tuning` | `Types/MotionTuning` | Unspecified | Active operator settings |
| `maximum_seek` | `Double[3]` | rpm | Maximum reference approach shaft speeds by shoulder, elbow, Z |
| `maximum_return` | `Types/JointVelocity` | Unspecified | Maximum return-to-neutral joint speeds |
| `maximum_feed` | `Double` | mm/s | Maximum Cartesian feed |
| `maximum_rotary_step` | `Double` | ° | Maximum rotary jog increment |
| `maximum_linear_step` | `Double` | mm | Maximum linear jog increment |

## `Types/Enums/ReportLevel`

| Enumerator | Value |
|---|---:|
| Off | 0 |
| Trace | 1 |
| Debug | 2 |
| Info | 3 |
| Warn | 4 |
| Error | 5 |
| Critical | 6 |

## `Types/ReportStatus`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `available` | `Boolean` | Unspecified | Report archive is present |
| `level` | `Types/Enums/ReportLevel` | Unspecified | Applied ordinary log cutoff; crash capture is independent |
| `utc_valid` | `Boolean` | Unspecified | Report timestamps have trustworthy UTC |
| `saving` | `Boolean` | Unspecified | A cutoff save is in progress |
| `pending` | `UInt32` | Count | Events waiting to be written |
| `dropped` | `UInt64` | Count | Dropped report events |
| `last_id` | `UInt64` | Identifier | Most recent persisted report identity |
| `error` | `Int32` | Index | Last archive error code; zero on success |
| `crash_io_unavailable` | `Boolean` | Unspecified | IO crash recorder reported an arming failure |
| `crash_ui_unavailable` | `Boolean` | Unspecified | UI crash recorder reported an arming failure |

## `Types/FrontendQueues`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `pending` | `UInt32` | Count | Pending |
| `urgent` | `UInt32` | Count | Urgent |
| `capacity` | `UInt32` | Count | Capacity |
| `urgent_capacity` | `UInt32` | Count | Urgent capacity |
| `peak` | `UInt32` | Count | Peak |
| `rejected` | `UInt64` | Count | Rejected |

## `Types/NetworkDiagnostics`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `wifi` | `Boolean` | Unspecified | Wifi |
| `connected` | `Boolean` | Unspecified | Connected |
| `busy` | `Boolean` | Unspecified | Busy |
| `saved` | `Boolean` | Unspecified | Saved |
| `state` | `UInt32` | Index | Network manager state |
| `address` | `UInt32` | Identifier | IPv4, most significant octet first |
| `error` | `Int32` | Index | Driver result code |
| `capacity` | `UInt64` | bytes | Dedicated network allocator bytes |
| `used` | `UInt64` | bytes | Dedicated network allocator bytes |
| `peak` | `UInt64` | bytes | Dedicated network allocator bytes |
| `failures` | `UInt64` | Count | Failures |
| `packets` | `UInt64` | Count | Packets |
| `available_packets` | `UInt64` | Count | Available packets |
| `empty_packet_requests` | `UInt64` | Count | Empty packet requests |
| `packet_suspensions` | `UInt64` | Count | Packet suspensions |
| `invalid_packet_releases` | `UInt64` | Count | Invalid packet releases |
| `receive_packets` | `UInt64` | Count | Receive packets |
| `receive_available` | `UInt64` | Count | Receive available |
| `receive_empty_requests` | `UInt64` | Count | Receive empty requests |

## `Types/Graphics`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `available` | `Boolean` | Unspecified | Available |
| `brightness` | `UInt32` | % | Applied brightness |
| `frames` | `UInt64` | Count | Frames |
| `presented` | `UInt64` | Count | Presented |
| `underruns` | `UInt64` | Count | Underruns |
| `dma_errors` | `UInt64` | Count | Dma errors |
| `render_failures` | `UInt64` | Count | Render failures |
| `queue_overflow` | `UInt64` | Count | Queue overflow |
| `scene_presented` | `UInt64` | Count | Scene presented |
| `maximum_render_us` | `UInt64` | µs | Maximum render duration |
| `scene_latency_us` | `UInt64` | µs | Scene presentation latency |

## `Types/HeapSnapshot`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `available` | `Boolean` | Unspecified | Snapshot available |
| `busy` | `Boolean` | Unspecified | Query pending |
| `io` | `Boolean` | Unspecified | IO controller when true |
| `shared` | `Boolean` | Unspecified | Linux shared runtime |
| `allocator` | `UInt32` | Index | Allocator identity |
| `age` | `UInt64` | ms | Snapshot age |
| `capacity` | `UInt64` | bytes | Allocator byte accounting |
| `reserved` | `UInt64` | bytes | Allocator byte accounting |
| `used` | `UInt64` | bytes | Allocator byte accounting |
| `available_bytes` | `UInt64` | bytes | Allocator byte accounting |
| `releasable` | `UInt64` | bytes | Allocator byte accounting |
| `mapped_bytes` | `UInt64` | bytes | Allocator byte accounting |
| `free_blocks` | `UInt64` | Count | Free block count |
| `mapped_regions` | `UInt64` | Count | Mapped region count |
| `usage` | `Double` | % | Used capacity |
| `error` | `String (≤47 UTF-8 bytes)` | Unspecified | Query error |

## `Types/StackRow`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `name` | `String (≤31 UTF-8 bytes)` | Unspecified | Thread name |
| `priority` | `UInt32` | Index | Thread priority; lower number is higher priority |
| `capacity` | `UInt64` | bytes | Stack byte accounting |
| `current` | `UInt64` | bytes | Stack byte accounting |
| `peak` | `UInt64` | bytes | Stack byte accounting |

## `Types/StackPage`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `available` | `Boolean` | Unspecified | Snapshot available |
| `busy` | `Boolean` | Unspecified | Query pending |
| `io` | `Boolean` | Unspecified | IO controller when true |
| `shared` | `Boolean` | Unspecified | Linux shared runtime |
| `age` | `UInt64` | ms | Snapshot age |
| `offset` | `UInt32` | Index | First thread index |
| `total` | `UInt32` | Count | Available thread count |
| `omitted` | `UInt32` | Count | Rows omitted by the underlying snapshot |
| `records` | `Types/StackRow[≤6]` | Unspecified | At most six thread records |
| `error` | `String (≤47 UTF-8 bytes)` | Unspecified | Query error |

## `Types/ResourceLimits`

| Field | Type | Units / bounds | Description |
|---|---|---|---|
| `max_nodes_per_read` | `UInt32` | Count | Maximum nodes in one Read request |
| `channels` | `UInt32` | Count | TCP channels including discovery |
| `subscriptions` | `UInt32` | Count | Subscriptions |
| `monitored_items` | `UInt32` | Count | Monitored items |
| `pending_commands` | `UInt32` | Count | Pending frontend commands |
| `job_history` | `UInt32` | Count | Retained execution jobs |
| `page_rows` | `UInt32` | Count | Maximum history response rows |
| `chunk_bytes` | `UInt32` | bytes | TCP chunk capacity |
| `message_bytes` | `UInt32` | bytes | UA message capacity |
| `heartbeat` | `UInt32` | ms | Client renewal interval |
| `expiry` | `UInt32` | ms | Application control lease |

## Reachable engineering units

Only units used by exported values, arguments or nested fields are included in the firmware table.

| pneumo unit | UCUM ID | Symbol | Description |
|---|---|---|---|
| `ms` | `ms` | ms | Time in ms |
| `deg` | `deg` | ° | Angle in deg |
| `deg_s` | `deg/s` | deg/s | AngularVelocity in deg_s |
| `deg_s2` | `deg/s2` | deg/s² | AngularAcceleration in deg_s2 |
| `deg_s3` | `deg/s3` | deg/s3 | AngularJerk in deg_s3 |
| `s` | `s` | s | Time in s |
| `mm` | `mm` | mm | Distance in mm |
| `mm_s` | `mm/s` | mm/s | Velocity in mm_s |
| `mm_s2` | `mm/s2` | mm/s² | Acceleration in mm_s2 |
| `mm_s3` | `mm/s3` | mm/s3 | Jerk in mm_s3 |
| `fraction` | `1` |  | Ratio in fraction |
| `rpm` | `circ/min` | rpm | AngularVelocity in rpm |
| `rpm_s` | `circ/(min.s)` | rpm/s | AngularAcceleration in rpm_s |
| `rpm_s2` | `circ/(min.s2)` | rpm/s² | AngularJerk in rpm_s2 |
| `Hz` | `Hz` | Hz | Frequency in Hz |
| `Hz_s` | `Hz/s` | Hz/s | FrequencyRate in Hz_s |
| `Hz_s2` | `Hz/s2` | Hz/s² | FrequencyAcceleration in Hz_s2 |
| `percent` | `%` | % | Ratio in percent |
| `mm_rev` | `mm/circ` | mm/rev | TransmissionLead in mm_rev |
| `us` | `us` | µs | Time in us |
| `bytes` | `By` | bytes | ByteSize in bytes |
