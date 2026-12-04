# Commissioned robot profile

The M7 reads `/flash/robot.toml` on startup, after the M4 reports its motion capabilities.
The installer owns this file. The touchscreen stores operator settings separately in
`/flash/motion.toml`.

## Preparing the machine profile

1. Copy the [commissioning template](profiles/commissioning-template.toml). Assign a machine ID
   using letters, digits, underscores or hyphens, and start the revision at 1. Copy the 16-digit
   hexadecimal capability fingerprint shown in **Settings → Robot** into `expected_hardware`.
   This identifies the M4 motion configuration. Use the profile ID to identify the assembly.
2. Enter the calibrated transmission, coordinate frames and travel for each named joint.
   Motor numbers are 1 through 3. Set `reversed` when increasing motor angle decreases the
   joint coordinate. `motor_reference_deg` and the joint reference describe the same switch
   datum. The shaft datum and `reference_forward` must match M4. A switch datum can lie just
   beyond the usable travel after release. For Z enter output screw **lead per revolution**.
3. Enter the measured arm lengths and tool offset, base and work transforms, workspace, joint
   limits and planner tolerances. The triples in the geometry and workspace tables use X, Y, Z
   order. Enter the neutral pose in joint coordinates and list all three axes once in homing order.
   Full Robot Home references all axes first, then returns each to neutral in that order.
4. Enter the reference, joint-dynamics and planner limits, then choose initial reference speeds,
   neutral-return speeds, feed and jog increments within those limits. Seek and latch use **motor-shaft
   RPM on every axis**, including Z. Return speeds use °/s on the rotary joints and mm/s on Z.
   The latch speed must be lower than seek, the timeout must be at most 90 seconds, and the three
   jog sizes must increase from small to large.
5. Replace all template placeholders, verify the values on the assembled machine, set `calibrated = true`
   and install the completed file at `/flash/robot.toml` on the board's FileX flash volume. Restart
   the controller and check the profile ID, revision and status in **Settings → Robot**. Increment the
   revision when recommissioning. A missing or invalid physical profile leaves coordinated motion unavailable.

On the STM32 console, stage the document at `/flash/robot.new`. Use the shell's
`echo 'schema_version = 1' > /flash/robot.new` for the first line and append
subsequent TOML lines with `>>`. Single-quoting each template line preserves its
double-quoted strings. Read the staged document with `cat /flash/robot.new` and
install it with `mv /flash/robot.new /flash/robot.toml` before restarting.

The [simulator example](profiles/simulator.toml) matches the default native plant's CAD geometry,
simulated switch contacts, and M4 motion capabilities. The simulator also derives its initial
profile directly from the selected plant on empty flash. The physical board requires measured
values from the installed mechanism. See the [geometry record](geometry.md).

Launch the native simulator with `--media-dir DIR` and reuse that directory
to retain touchscreen settings across sessions.

## Operator adjustments

Open **Settings → Robot → Motion configuration** to set reference, neutral-return, feed and jog
values. Save applies the complete draft to subsequent commands. The M7 stores it with the profile
ID, revision and fingerprint. Installing a different machine profile selects that profile's
commissioned defaults. A missing tuning file also selects those defaults. The status identifies
a recovered backup or an incompatible tuning file. Profile and tuning documents have size limits
of 16 KiB and 4 KiB respectively.
