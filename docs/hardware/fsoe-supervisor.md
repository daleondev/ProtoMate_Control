# LAN9255 SAM E53 Supervisor with FSoE (Future Work)

> **Status:** Future exploration — not yet implemented. This hobby project makes no certification or SIL/PL claims.

This note explores using the integrated SAM E53 on the EVB-LAN9255 as a dedicated supervisor and EtherCAT gateway, including an FSoE (FailSafe over EtherCAT) endpoint for a remote FSoE controller. This would replace the erased-SAM / direct-GIGA-to-ESC arrangement for this future variant:

```text
EtherCAT + FSoE -> LAN9255 ESC -> SAM E53 -> separate SPI -> GIGA M4
                                  |
                                  +-> independent motor shutdown hardware
```

## Architecture and design requirements

- **EtherCAT and FSoE ownership:** Restore SAM firmware and move EtherCAT slave application ownership there. Process FSoE locally; forward ordinary command/status data to M4 through a bounded SPI protocol. FSoE requires a corresponding remote FSoE main instance; an ordinary EtherCAT master alone does not supply that logic.
- **Dedicated SPI link:** Investigate the separate SPI exposed at mikroBUS J18 for the GIGA link. J3 taps the ESC bus and must not be driven by two independent masters. The current documented J3 wiring in [GIGA hardware bring-up](giga-bringup.md#motor-and-ethercat-wiring) stays unchanged until this variant is implemented.
- **Independent shutdown authority:** Give the supervisor physical authority to withdraw motion permission without GIGA cooperation. A GIGA enable request may only enable motion while the supervisor, watchdog and local protective inputs also permit it.
- **Fail-inhibited watchdog and latching:** Default to inhibited operation during reset, power loss or watchdog expiry; latch trips and require deliberate recovery. Include an external watchdog driven by completed supervision cycles, not an autonomous timer heartbeat.
- **Output topology:** Evaluate independent driver-enable inhibition and monitored switching of the motor-power branch while keeping controller power available. Select the output topology after checking failure behavior, stored energy and regeneration. DM542T/TMC2209 enable inputs are ordinary controls, not documented STO inputs; account for the existing interface polarity rather than simply disconnecting an enable wire. A stop message to M4 alone cannot provide this authority.
- **Axis 3 load retention:** Determine whether Axis 3 needs a brake or other load-retention mechanism before removing holding torque. Controlled deceleration through M4 is useful, but independent shutdown must still work if M4 fails.

## Verification plan

Verify with motors disconnected first:
1. GIGA/SAM stalls and resets
2. Lost or stale FSoE and SPI traffic
3. Broken supervision and shutdown-output faults
4. Prevention of unintended restart

Later validate actual stopping behavior and load retention on assembled mechanics.

FSoE protects communication integrity; it does not by itself make the SAM, outputs or mechanics fault tolerant. The intended outcome is a tested hobby supervisor with independent shutdown, without a certification program.

## References

- [EVB-LAN9255 schematic (page 22)](datasheets/ethercat/EVB-LAN9255-Evaluation-Board-Users-Guide-50003106.pdf)
- [ETG FSoE overview](https://www.ethercat.org/safety/)
