# Ownership and memory

```mermaid
flowchart TB
  subgraph M7["M7 / UI application"]
    GUI[TouchGFX widgets] --> GB[Thin GUI backend]
    GB --> S["ui::Services<br/>bounded operations, snapshots and messages"]
    UA["OPC UA owner<br/>reflected catalog and sessions"] --> S
    CLI[CLI] --> C["Single motion::Client + Robot<br/>jobs, source ownership, supervision"]
    S --> C
    C --> P[Existing planning worker]
    C <--> B[ICC bridge]
    NET["Wi-Fi/SDIO → NetX<br/>network worker and packet pools"] <--> UA
  end
  B <--> IO["M4 ICC + motion::Controller<br/>authoritative admission, STEP/DMA, stop branches"]
  IO --> H[Physical IO]
```

`src/ui/opcua` owns the server, reflection catalog, transport adapters, allocation and compatibility adaptations. `platform/network` owns radio/SDIO/NetX and byte-safe external-memory access. Hardware networking has no motion/catalog dependency. The standalone sample links the same reusable components without application services.

The UA owner is the only thread touching UA server objects. Notifications and cached snapshots bridge application workers; network callbacks never execute robot methods. Shared services provide 16 ordinary and four urgent operation slots. Notifications are bounded weak subscriptions; outcomes are correlated instead of sharing one replaceable GUI result. Motion jobs retain the existing single 32-entry execution history.

```mermaid
sequenceDiagram
  participant R as Remote client
  participant U as OPC UA worker
  participant S as UI services
  participant C as Motion client / planner
  participant I as M4 controller
  R->>U: BeginControl (local permission already ON)
  U->>C: Open supervised source generation
  C-->>R: Generation
  loop Every 100 ms
    R->>U: Heartbeat + held-job IDs
    U->>C: Renew source/input deadlines
  end
  R->>U: Method(generation, increasing request ID, bounded record)
  U->>U: Types/bounds/permission/dedup validation
  U->>S: Nonblocking submit
  S->>C: Existing application operation
  S-->>R: Submission receipt + operation/job ID
  C->>I: Reserve/admit through existing ICC
  I-->>C: Accepted or rejected
  C->>I: Prepared motion, if valid
  I-->>C: Telemetry and terminal result
  C-->>S: Correlated outcome / shared history
  S-->>U: Cached state + notification
  U-->>R: Reads/subscriptions/job pages
  Note over C,I: Expiry/disconnect selects existing stop/abort path.<br/>No fresh remote planning is needed to stop.
```

## SDRAM reservations

Both RGB565 images are packed into one contiguous non-cacheable area. One contiguous cacheable UI area follows them. These are **external AS4C4M16SA SDRAM**, not M4 internal SRAM or ICC SRAM4.

```mermaid
block-beta
  columns 1
  A["0xC0000000–0xC012BFFF · framebuffer 0 · 1,228,800 B"]
  B["0xC012C000–0xC0257FFF · framebuffer 1 · 1,228,800 B"]
  C["0xC0258000–0xC027FFFF · MPU alignment padding · 160 KiB"]
  D["0xC0280000–0xC031FFFF · OPC UA arena · 640 KiB · capacity gate FAIL"]
  E["0xC0320000–0xC035FFFF · networking · 256 KiB"]
  F["0xC0360000–0xC037FFFF · snapshots / USB rings · 128 KiB"]
  G["0xC0380000–0xC03FFFFF · unallocated · 512 KiB"]
  H["0xC0400000–0xC047FFFF · profiling · 512 KiB"]
  I["0xC0480000–0xC05FFFFF · M4 ordinary code · 1536 KiB"]
  J["0xC0600000–0xC07FFFFF · renderer / planning storage · 2 MiB"]
```

`platform/boot/giga/SdramLayout.h` is the shared source for boot code, linker reservations, image packing and framebuffer inspection. Boot format **2** rejects old-layout manifests. Both bootstraps and the paired applications must be updated together when changing this map.

Linker assertions enforce size/overlap limits. The cacheable UI span uses aligned 512 KiB and 1 MiB MPU regions; both are normal, cacheable, execute-never. Framebuffers remain normal, non-cacheable, execute-never. Graphics cache maintenance now distinguishes the packed framebuffers from the adjacent networking arenas. Scoped byte-safe routines and `-mno-unaligned-access` remain necessary for FMC access; cacheability alone is insufficient. The full 8 MiB pattern check passed on GIGA.

| Internal M7 storage retained | Reason |
|---|---|
| ICC/client/planner/GUI stacks and ISR state | Existing latency and lifecycle requirements |
| SDIO DMA bounce storage | DMA accessibility and explicit cache ownership |
| OPC UA owner stack, 14 KiB | Measured complete-catalog call depth; increased from the initial 12 KiB proposal |
| Network management stack, 8 KiB | Bounded application-owned network worker |
| USB callback state, packet staging, worker | Interrupt-facing lifetime and DMA constraints |

Only USB's 20 KiB byte rings moved out of DTCM. The M4 heap/data, SRAM4 ICC rings, profiling reservations and renderer buffers are unchanged. Internal DTCM is nearly full; new large state must not be added there casually. The configured UA cap is 640 KiB on GIGA and 1280 KiB on 64-bit Linux. Neither fits the full v2 catalog. A 4 MiB host-only arena is used solely to inspect the complete model; it is not enabled by default or allowed on hardware. No UA/vendor allocation falls back to the general UI heap.

Initial priorities: ICC/client/GUI keep their existing precedence; WHD 9, IP 10, DHCP 11, OPC UA 12, WCM 13, network management 14. The server bounds work per pass. The motion client checks 500 ms remote expiry independently of those workers, preserving GUI's 200 ms held-input supervision and M4's existing leases.

## Port maintenance

- `external/open62541` and `external/netxduo` remain upstream sources. Project-owned build-tree adaptations provide the native NetX event loop, selected default-config changes and a 1.5.10 string method-argument NodeId leak fix.
- NetX `nx_tcp_server_socket_accept(..., NX_NO_WAIT)` arms a passive open. The adapter calls it once and watches completion under the IP mutex; it must not poll it after peer state has been cleared by an abandoned handshake. Host fake-NetX regressions and real interrupted-TCP tests cover this.
- `NX_IP_PERIODIC_RATE` equals `TX_TIMER_TICKS_PER_SECOND` (1 kHz here), rather than the Cortex-M port's 100 Hz default. This changes network timer scaling only.
- TX and RX packet pools are separate and both are reported. RX starvation must not be inferred from a healthy TX pool.
- The allocator uses bounded best-fit blocks with adjacent coalescing; server shutdown returns its arena to zero. No global heap fallback hides exhaustion.
- Server/network failure revokes remote permission and cleans up owned work without shutting down unrelated GUI/CLI/local motion. ICC failure keeps the server available with stale quality and Unknown outcomes.

## Canonical schema and compatibility adaptations

```mermaid
flowchart LR
  A["Explicit catalog annotations + pneumo units"] --> G["Compile-time reachable type graph"]
  G --> V["Recursive input validation / separate UA wire layouts"]
  G --> T["DataType definitions / refinements / argument descriptions"]
  G --> X["Manifest / reference / NodeSet2"]
  V --> R["open62541 encoding and method dispatch"]
  T --> R
```

Standard refinement nodes are generated from the pinned OPC Foundation NodeSet. The open62541 1.5.10 build-tree attribute adaptation preserves exact reflected field descriptions, fixed dimensions and string bounds in DataTypeDefinition reads. It is restricted to our v2 DataTypes with registered contexts; other nodes follow upstream behavior. An upstream version/anchor mismatch fails the adaptation instead of silently patching arbitrary sources. Upstream submodules remain unchanged.

Runtime registration retains only used engineering units. Record refinements are shared across all uses, including array elements. A local type alias is resolved before inspecting record annotations. Metadata strings with borrowed UA lifetimes use static storage until the copying API completes. Tests browse actual fields and method arguments, rather than validating only generated JSON.
