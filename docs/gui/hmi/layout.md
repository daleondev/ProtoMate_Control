# HMI layout and component contract

Both targets use one 1024×600 frontend. Axis 1/2 are rotary; Axis 3 is linear.
Cartesian coordinates remain X/Y/Z. Internal CAD filenames retain their source
names; those names are not presented as axis labels.

| Region | Geometry |
|---|---|
| Navigation rail | x8 y8, 88×584; six 80×92 buttons, y12 + 96×index |
| Title/status | x104 y8, 912×64 |
| Page area | x104 y80, 912×444 |
| Page interior | x112 y88, 896×428, with an 8-pixel gutter on all four sides |
| Tabbed page body | x112 y152, 896×364, with 8 pixels between tabs and cards |
| Persistent Jobs / notice / Stop | x104 y532, 912×60 |
| Native Home viewport | x112 y100, 640×400 |
| Home status card | x760 y88, 248×428 |
| Axis illustration card | x112 y152, 328×364 |
| Axis controls | x448 y152, 560×364 |
| Cartesian estimated TCP | x112 y152, 328×364 |
| Cartesian Jog / Move To / Settings | x448 y152, 560×364 |

`View` owns the shell, keypad and one reusable collection of controls. Home,
movement and maintenance page builders compose this storage; navigation does
not allocate another widget tree. `Model` has separate page/tab state. `Presenter`
maps intent to the existing backend and owns no motion implementation.

Graphite surfaces separate the navigation rail, content, and footer. Selected tabs
use a muted blue edge, primary actions use a stronger blue fill, and the persistent
Stop control uses red. Status lamps and severity labels carry their own text meaning.
Descriptions align left, numeric values align right, and navigation icons and their
captions center as one group. Typography, kerning and wrapping come from compiled
Noto Sans glyphs.

The footer centers the rendered notice within the bar, including two-line
messages. Jobs and Stop have an 8-pixel visible inset and a 56-pixel touch
height. Alarm summaries align vertically with their Read buttons, and the
filter and paging actions share a separate row below the list.

The view applies the final label color and typography together on each update.
Custom table and badge drawing uses temporary paint-only labels so glyph drawing
cannot enqueue damage while TouchGFX walks its invalidation list.

## Operator pages

- **Home and Move.** Each joint value requires fresh telemetry and a valid,
  referenced axis. The Cartesian readout requires a valid forward-kinematics
  estimate. Missing values appear as dashes. Home separates motion readiness,
  joint feedback and TCP feedback. Axis pages identify the selected axis, units
  and current reference state beside its CAD illustration.
- **I/O.** Digital inputs and commanded enable display their known states. Stale
  or disconnected telemetry shows unknown values. The driver table and selected
  motor detail distinguish a reported fault, an invalid estimate and unavailable
  telemetry.
- **Jobs.** Execution and preview histories show four entries per page. The
  service returns the number of available entries with the page. Previous and
  Next disable at their boundaries. Only a nonterminal record can expose Cancel,
  and live telemetry is required to send it.
- **Alarms.** The current condition is separate from the eight retained messages.
  Up to four unacknowledged entries appear at a time, newest first. Show/Hide info
  filters before paging. Read opens the complete stored message, and Details
  opens the current condition. Acknowledge all clears the message history from
  this view while the current condition continues to reflect the controller.
- **Settings.** General holds local brightness. Robot shows the configuration
  identity and axis limits from available telemetry. Diagnostics switches between
  UI and IO heap/stack snapshots, or live UI graphics counters. Network groups
  connectivity, OPC UA server state and remote permission. The hotspot panel shows the network name, key controls and Wi-Fi device count. The SSID/password editor uses an ASCII QWERTZ keyboard
  with shift and symbols. The password stays masked and the edit buffer is wiped
  on dismissal or navigation.
- **Programs and position presets.** These pages identify their unavailable
  firmware features and expose no execution controls.

## Scene and input

The TGX renderer projects three CAD joint anchors with the exact camera/world
matrices used for that image. Completed-image metadata includes the projected
anchors, values, revision and timestamp. The viewport places badges from this
metadata. Home and Reset view frame the entire arm in both its extended and
referenced positions. Operators can orbit and zoom from either pose. Single-line
markers retain their larger touch targets. Invalid or off-screen anchors
disappear. Placement respects the scene controls, keeps the markers inside
the viewport and avoids overlap. The scene identifies nominal, frozen and estimated
poses. The status card may show newer feedback while the renderer completes a frame.

```mermaid
flowchart LR
    T[Touch: five contacts] --> C[Cached bounded input]
    S[SDL: pointer and precise wheel] --> C
    C --> G[GUI gesture recognizer]
    G --> P[Single pointer to widgets]
    G --> V[Orbit / pinch / wheel camera]
    V --> R[Latest renderer request]
    R --> I[Image + matching anchors and values]
    I --> W[Viewport and badges]
```

Pinch begins only with two contacts starting inside the scene, outside its
buttons. A 12-pixel minimum separation and 2-pixel jitter threshold avoid unstable
ratios. Spreading zooms in. Pinch cancellation requires all contacts to release
before orbit/taps resume. Distance stays within 0.4–2.0 m. Wheel zoom is
logarithmic (12% per step); fractional deltas and flipped direction are retained.
Eight bounded queued wheel events preserve position and timestamp, expire at
100 ms and are consumed once. Overflow/focus loss/navigation cancel input.
No camera gesture submits motion. An extra touch cancels held jog directly in
acquisition, independently of GUI rendering.

## Assets and diagnostics

Noto Sans uses 16/18/24/36-pixel fonts. Source SVG navigation icons and three
304×190 CAD illustrations pass through the existing incremental asset pipeline.
The illustration generator uses the detailed TGX model and registered joint
origins. It isolates the links connected by the selected axis, highlights the
moving link, adds positive-motion guides and records hashes in
`src/ui/gui/assets/axis-illustrations.json`. To inspect its options, run

```sh
python3 scripts/prepare_axis_illustrations.py --help
```

Compiled illustrations occupy 346,560 bytes in the M7 QSPI image. No runtime
rendering or additional framebuffer is needed for the axis illustrations.

Application services cache the typed memory snapshot and the frontend requests six
rows at a time. Tables show source, snapshot age, visible range and omitted thread
count when the service reports one. Full names uses the entire row width for the
retained device thread name. Stack metrics returns to the same page. Refresh
requests a new memory snapshot on the application workers. Graphics counters
update from the local UI and have no refresh action.

See [verification](verification.md) for exact images, test coverage and measured
hardware limits. Physical touch/pinch behavior remains a separate panel check.
