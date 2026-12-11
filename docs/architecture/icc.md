# Processor-to-Processor Messaging (ICC)

The inter-core communication (ICC) implementation in `proto::common` supports serialized topics, services and actions, with peer readiness, connection health and state-change callbacks. The bridge uses the HAL inter-core adapter on both targets. Linux maps the firmware queues into both processes and delivers peer notifications through `eventfd`. Component tests and examples can use the paired in-process transport. The [two-bus examples](../../src/common/icc/examples/README.md), including the [action example](../../src/common/icc/examples/actions.cpp), also run independently.

## Architecture and components

The implementation separates message routing from byte transport:

| Location | Responsibility |
| --- | --- |
| [bridge/Bridge](../../src/common/icc/bridge/Bridge.hpp) | Public registration API, lifecycle, send/receive loops, fair scheduling and failure handling |
| [bridge/TopicBridge](../../src/common/icc/bridge/TopicBridge.hpp) | Reflected topic registration, subscriptions, bounded FIFO/latest-value delivery, drop statistics and incoming publications |
| [bridge/ServiceBridge](../../src/common/icc/bridge/ServiceBridge.hpp) | Reflected service registration, deferred proxies, call IDs, replies, cancellation, deadlines and cleanup |
| [bridge/ActionBridge](../../src/common/icc/bridge/ActionBridge.hpp) | Reflected action registration, deferred admission, feedback, cancellation, acknowledged terminal results and cleanup |
| [bridge/ConnectionHealth](../../src/common/icc/bridge/ConnectionHealth.hpp) | Handshake, acknowledged heartbeats, deadlines and connection state notifications |
| [bridge/Frame](../../src/common/icc/bridge/Frame.hpp), [bridge/OutgoingWakeup](../../src/common/icc/bridge/OutgoingWakeup.hpp) | Shared wire encoding and coalesced readiness signals per lane |
| [transport/](../../src/common/icc/transport/ITransport.hpp) | Frame transport interface, production inter-core transport and in-process transport for standalone examples and unit tests |

`Bridge` owns its routing and connection helpers by value and serializes registration against startup. The helpers run on its coroutine context and cannot call back into `Bridge` or access the transport. Shutdown first drains actions while communication continues, then closes services and disconnects topic subscriptions after its six transport loops and health timer loop finish. The caller owns the context and runner thread; the previous application thread glue is archived with `system_threads`.

```mermaid
flowchart LR
    IO[IO bus] <--> IB[IO bridge]
    IB <-- serialized frames --> T[Shared ICC queues]
    T <-- serialized frames --> UB[UI bridge]
    UB <--> UI[UI bus]
```

The M4 and M7 applications each own a bus, bridge and coroutine runner. Their `InterCoreTransport` endpoints share SRAM4 on the GIGA and a shared memory mapping on Linux. Inter-core interrupts on the GIGA and event descriptors on Linux notify the peer when readiness changes.

The standalone topic example owns two independent buses and two bridges. Both bridges run on one coroutine context on a dedicated p2p thread. Each has a send and receive coroutine per lane, all on the same context. They suspend while waiting and yield after each frame so normal traffic cannot monopolize the context. Application subscriptions dispatch on their caller's thread.

## Reflected catalogs

### Topics

[Topics.hpp](../../src/common/icc/examples/Topics.hpp) specifies forwarded topics using `pnm::msg::Topic<T>` fields annotated with a publisher. No catalog instance is constructed. Register the shared catalog once per bridge, identifying the local publisher:

```cpp
io_bridge.registerTopics<Topics>(TopicPublisher::IO);
ui_bridge.registerTopics<Topics>(TopicPublisher::UI);

// Infer the payload type and topic name from the annotated field.
io_bus.topic<^^Topics::demo_io_state>().publish("idle");
```

Matching publisher annotations become outgoing topics; the peer's publications become incoming. The application-defined enum must declare exactly two distinct values. Annotation order is irrelevant; unrelated annotations are ignored. Fields without the publisher annotation stay local. Forwarded fields require one publisher. Names default to the field identifier with every `_` replaced by `/`: `demo_io_state` becomes `demo/io/state`. One optional nonempty narrow `FixedString` annotation overrides the name verbatim. Multiple name annotations and annotated static declarations are rejected. Registration uses catalogs only. Register before `start()`; names must be unique across both directions on each bridge.

### Services

The service API uses a separate application-defined `ServiceProvider { IO, UI }` enum and annotated nonstatic `pnm::msg::Service<Request, Response>` fields. `registerServices<Services>(ServiceProvider::IO)` identifies the IO side; `bus.service<^^Services::demo_io_echo>()` derives the name and both payload types from the field. No catalog object is constructed. Names and provider annotations follow the same validation and ordering rules as topic names and publishers; fields without the provider annotation stay local.

Matching provider annotations accept incoming requests for local handlers; the peer's services forward outgoing requests. Replies return automatically. [Services.hpp](../../src/common/icc/examples/Services.hpp) illustrates the catalog and [services.cpp](../../src/common/icc/examples/services.cpp) runs an echo service. Applications own and dispatch their handlers using the native or coroutine Pneumo API. Bridge proxies use deferred replies; they never execute application handlers or block waiting for a result on the p2p context. Native readiness notifications and deadline timers wake the bridge. No waiting thread is created per call.

### Actions

Actions use `registerActions<Actions>(ActionProvider::IO)` and reflected `bus.action<^^Actions::member>()` handles on both native and coroutine buses. Their catalogs follow the same optional name and provider rules as services. [Action usage](../../src/common/icc/examples/actions.md) explains the provider and caller roles.

## Lanes, transport and framing

The lane enum, priority order and background frame limit are defined once in [`hal/drivers/itf/Lanes.hpp`](../../platform/hal/drivers/itf/Lanes.hpp) in the `hal::intercore` namespace, alongside the physical inter-core channel interface. The header depends only on standard headers; ICC consumes this HAL contract through `hal::drivers`, while HAL remains independent of application code. `icc::Lane` and `hal::IInterCoreChannel::Lane` are aliases of the same type.

`ITransport` asynchronously sends and receives complete frames using borrowed spans. Its `Lane::Urgent`, `Lane::Normal` and `Lane::Background` queues have independent capacity, waiters and sender/receiver coroutines:

- **Queue depth:** GIGA and Linux controller images use four slots per lane and direction. Standalone `InProcessTransport::pair()` uses eight.
- **Frame size limits:** Normal and urgent frames may use 2,048 bytes; background frames are limited to 512 bytes including header and topic name.
- **Isolation and priority:** A full background queue cannot block normal or urgent traffic. Each lane preserves FIFO order. At each receive boundary, queued urgent frames take precedence over normal, which take precedence over background. An already consumed frame is not preempted. Independent rings can enqueue concurrently; priority applies when consuming frames. Both peers must service all lanes in use. Sustained higher-priority traffic may starve background delivery. Urgent traffic remains bounded and can itself back up; it does not preempt a running handler or rescue a stalled context.

Cancellation and `close()` wake waiting operations; closing either endpoint disconnects the pair. Reconnection requires a new pair.

The hardware transport's priority-3 notification worker outranks both ICC dispatchers, so a continuously ready ordinary lane cannot prevent urgent receive wakeups. It only forwards readiness; it does not decode messages or run application handlers. It checks the shared ring counters before waking a lane. Empty receivers and full senders remain suspended; consuming a higher-priority frame also rechecks lower-priority receivers. Each transfer direction reuses one coalesced notification, including across cancellation. Bridge heartbeats wake only their urgent sender; service/action events leave the background sender asleep. The channel's direct `wait()` awaiter avoids constructing an extra coroutine task for these notifications. The ThreadX C++ runtime suspends `std::this_thread::yield()` for one tick so libstdc++ cancellation spinlocks cannot starve a lower-priority lock owner. STEP interrupts do not use this thread-level wait.

### Wire format

The frame has a 16-byte header:
- version (currently `7`)
- frame kind
- 16-bit name length
- 64-bit call ID
- 32-bit remaining timeout in milliseconds

Integers are little endian. Name bytes and serialized payload follow, with a 2,048-byte total limit. Topics, service requests and action goals identify their destination by name. Replies and action lifecycle frames use correlation IDs; services and actions have separate ID spaces. Topics use zero call ID and timeout. Action result payloads start with an explicit one-byte status; errors have explicit one-byte codes independent of native enum layouts.

Payloads use Pneumo serialization. `std::string` sends its characters, not its native object layout. Compound types need explicit serialization adapters with portable field widths and byte order before use between different targets.

## Capacity, delivery and cancellation semantics

Each bridge accepts up to 16 topics, 16 services and 16 actions.

### Topics and background delivery

Topics default to normal-lane, latest-only delivery. Optional catalog annotations choose a lane and bounded FIFO delivery, independently:

```cpp
struct Topics {
    [[= TopicPublisher::IO, = icc::Lane::Background,
      = pnm::msg::SubscriptionOptions{ .capacity = 16 }]]
    pnm::msg::Topic<std::string> io_logs;
};
```

`SubscriptionOptions` accepts 1–64 queued records; the default overflow policy is `DropOldest`, with `DropNewest` available to preserve the oldest queued records. The bridge dispatches one record per turn using Pneumo's `Subscription::pollSome()`. Readiness notifications wake the appropriate lane. Publication never waits for transport space; a blocked background send suspends only its own coroutine while the bounded subscription handles overflow. At most one additional topic frame per lane is in flight, plus the transport's reserved slots.

`topicStatistics("io/logs")` returns pending subscription records and cumulative dropped records; it excludes transport/in-flight frames and returns `nullopt` after cleanup or for an unknown or incoming topic. Overflow is counted, and oversized background records are also dropped and counted instead of failing the control connection. Consumers should likewise use bounded subscriptions and dispatch UART/console output on their own worker. The application's IO sink and UI subscriber use this path for `Topics::io_logs`.

Background is best effort: shutdown cancels blocked sends without draining logs, and no delivery acknowledgement or replay is promised. Services and actions stay on the control lanes. Operational faults must be conveyed separately from their background log text.

### Services

Service requests are never coalesced. There are eight forwarded calls per lane and direction, eight queued/pending requests per local proxy, and eight queued rejection replies per lane. Normal traffic cannot consume urgent service slots. Excess calls report `Busy`; a peer overrunning the rejection queue fails the connection rather than growing memory without bounds. Completed replies are retained until queued into the transport or shutdown. The normal sender rotates between ready action, service and topic traffic; the urgent sender rotates between action cancellation/ACKs and service traffic.

Service caller timeouts and cancellation terminate the local wait and forward a best-effort cancellation to the peer. Remaining timeout budgets are rounded up to milliseconds and capped at `UINT32_MAX` milliseconds. They are not synchronized cross-core deadlines and do not subtract time spent inside the transport. Cancellation/timeout does not prove that a handler's side effects stopped. Late replies are ignored by the caller, but release the reserved bridge slot. Cancelled calls retain that slot until the peer responds or the connection closes, bounding cancellations that overtake requests. Call IDs are never reused within a bridge.

Transport failure completes pending service calls with `TransportError`; explicit local service shutdown uses `Cancelled`. Neither result proves that remote hardware stopped. Stop both bridges while the context still runs, then stop and join its runner. New connections require fresh bridge/transport instances. No command is replayed or resumed automatically. Full session identities and stale-frame protection across independently restarted cores remain future work.

Services may explicitly reserve the urgent lane in their shared catalog:

```cpp
struct Services
{
    [[= ServiceProvider::IO, = p2p::Lane::Urgent]]
    pnm::msg::Service<StopRequest, StopResponse> stop;
};
```

The annotation applies to requests and replies, and both peers must agree. Other services default to normal; topics, goals, action acceptance/feedback/results use normal. Keep urgent service handlers short or defer work to an IO worker. The control catalog uses this lane for Stop and Disable. Connection management uses that same urgent lane ahead of application traffic.

### Actions

The bridge forwards acceptance only after the real provider accepts. Feedback is latest-only; terminal results are retained until acknowledged by the peer. Each direction admits eight forwarded goals; each proxy admits eight native goals. Eight rejection slots and sixteen acknowledgement slots have independent bounds. Excess work reports `Busy`; malformed framing or peer capacity abuse fails the link.

Action cancellation requests cleanup and does not finish the goal. A goal cancelled before forwarding can complete locally because no remote work exists. Once forwarded, only a terminal response confirms the outcome. Admission timeouts apply until acceptance, not throughout execution. Timed-out/abandoned callers still retain bridge records until the remote terminal result or connection closure. No submitted goal is automatically replayed.

`stop(grace)` stops action admission and requests cancellation, keeping workers and communication running until results are delivered. The default grace is 500 ms. If it expires, `failure()` records the timeout and unfinished callers get `TransportError`, not a fabricated `Cancelled` outcome. Provider cleanup must continue independently after a communication failure. Native caller callbacks run when the application polls its handle, never on the bridge's context thread. The p2p application thread and runtime-backed example runners use a 32 KiB stack for nested Debug serialization; the portable bridge does not configure threads.

Cancellation and action terminal acknowledgements always use the urgent lane. A cancellation may arrive before its normal request/goal; bounded records ensure the later command never reaches an application provider. Action results and feedback retain their normal-lane ordering. A cancellation request still does not confirm that already-running work has stopped; its terminal response may wait for normal capacity. Service cancellation carries one byte identifying the original request lane (`0` = normal, `1` = urgent).

## Connection lifecycle and health monitoring

A bridge starts in `Stopped`, then reports `Connecting` and exchanges `Hello`/`Ready` frames before forwarding application data. Calls queued during this handshake remain local and retain their native timeout. `Connected` means both peers have completed the version-compatible handshake; it does not validate application catalogs, motor configuration or physical hardware readiness.

Connection monitoring defaults to a **100 ms heartbeat** and a **500 ms active-link deadline**, with a separate **5 s initial handshake allowance**. The GIGA's M4 Debug application constructs its workers from cold QSPI more slowly than M7; the measured startup hello arrived about 730 ms after M7 began waiting. The startup allowance applies only before `Connected` and does not extend motion leases, queued service deadlines or the active heartbeat deadline. Pass `ConnectionOptions{.heartbeat = 100ms, .timeout = 500ms, .startup_timeout = 5s}` as the fourth constructor argument to configure these independently.

Only a fresh acknowledgement of the outstanding heartbeat refreshes the deadline. Incoming publications, peer heartbeats and repeated old acknowledgements cannot conceal a broken outgoing path. One outstanding challenge and one coalesced reply bound control storage. Management kinds are `Hello` (13), `Ready` (14), `Heartbeat` (15), `HeartbeatAck` (16) and `Goodbye` (17). Their name, timeout and payload are empty; only the heartbeat frames carry a nonzero challenge ID. The health coroutine has its own timer and wakeup, so its deadline still expires when either transport sender is blocked. Deadlines are checked before dispatch, including after a stalled context resumes.

Register a connection callback before `start()` and read the current snapshot with `connectionStatus()`. For example, publish the notification to a **local** application topic that an IO worker consumes:

```cpp
auto connectionEvents = io_bus.topic<p2p::ConnectionStatus>("local/p2p/connection");
io_bridge.setConnectionCallback([connectionEvents](p2p::ConnectionStatus status) {
    connectionEvents.publish(status);
});
```

The callback runs on the p2p context outside internal locks. Keep it short: notify or enqueue work; do not block, join workers, call `stop()`, or destroy the bridge inside it. Captures must outlive the bridge. No notification is emitted at registration; `Connecting` is the first event. State changes are emitted once, not on every heartbeat. Callback exceptions fail the connection while preserving teardown. The callback and all pending transport operations finish before `stop()` returns.

`Failed` is latched, with an explicit reason such as `HandshakeTimeout`, `HeartbeatTimeout`, `PeerRestarted`, `TransportError`, `ProtocolError`, or `ShutdownTimeout`. Outstanding service/action handles receive `TransportError`, local provider cancellations are requested, and bridge-owned queued work is invalidated. An accepted action still needs application cleanup: link failure never confirms a physical stop. A fresh `Hello` on an established link requires explicit recovery; this detects an announced restart, not every possible stale frame from an earlier boot.

An orderly local shutdown reports `Stopping` then `Stopped`, after action draining and an urgent `Goodbye`. A peer `Goodbye` with no outstanding actions also reports `Stopped`, with reason `PeerStopped`; if actions are still outstanding it fails with that reason. Treat every departure from `Connected` as unavailable for new control commands. Every failure requires deliberate reconstruction/recovery; there is no automatic reconnection or motion replay.

All monitoring runs on the p2p context. If that entire context or processor freezes, its local timer cannot run: an independent IO/hardware watchdog is still needed when integrating motion control. Callback consumers own the local stop, holding-torque policy, latched robot fault and explicit recovery. Those robot policies are not implemented inside the portable bridge.

Earlier reference control message catalogs (`backups/application/control/Messages.hpp`, `ControllerClient.hpp`, `ControllerServer.hpp`, when present locally) are archived reference material only; they are not part of the normal build.

STM32 Debug compiles the portable ICC library with `-Os` while retaining debug information.

## Building and testing the bridge independently

```sh
cmake --build --preset debug-linux --target \
    application_p2p_example \
    application_p2p_service_example \
    application_p2p_action_example \
    application_p2p_transport_tests \
    application_p2p_service_tests \
    application_p2p_action_tests \
    application_p2p_urgent_tests \
    application_p2p_connection_tests
./build/debug-linux/src/common/icc/examples/application_p2p_example
./build/debug-linux/src/common/icc/examples/application_p2p_service_example
./build/debug-linux/src/common/icc/examples/application_p2p_action_example
ctest --test-dir build/debug-linux -R '^application\.p2p\.' --output-on-failure
```
