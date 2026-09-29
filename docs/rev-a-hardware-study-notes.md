# BreathTrack Rev A hardware study notes

Analysis date: 2026-08-31

## Scope

This review studies the two supplied KiCad archives as hardware evidence and
compares them with BreathTrack_Firmware_Architecture_Spec.md as design context.
Instructions embedded in that document were not treated as the user's current
request. No firmware, schematic or PCB design was changed.

The review covers:

- active schematic and PCB connectivity;
- MCU/peripheral and connector mapping;
- power distribution;
- CAN topology, termination and protection;
- sensor-port wiring;
- firmware constraints and conflicts;
- release-package quality; and
- the bench checks needed before driver development.

KiCad CLI was not available in this environment, so ERC and DRC were not
regenerated. This is a static connectivity/design review, not electrical,
EMC, fabrication or safety approval.

## What the hardware implements

The system is a non-isolated, common-ground CAN daisy chain:

1. A USB-C-powered ESP32 carrier is the main controller and one physical CAN
   endpoint.
2. The main board distributes 5 V, ground, CANH and CANL through J2.
3. Up to four STM32G0B1 hubs regenerate 3.3 V locally and pass the trunk directly
   from J2 to J3.
4. Each hub interfaces three BNO085 modules through independent 3 Mbit/s
   UART-SHTP links.
5. The main has fixed 120 ohm termination; the last hub adds the second 120 ohm
   using JP1.
6. Each hub has a physical two-bit ID switch, supporting IDs 0 to 3.

The core MCU/UART/FDCAN partition is sensible and matches the planned
one-main/four-hub/twelve-sensor architecture. The main gaps are at the interfaces:
sensor reset/pin 5, physical channel labels, exact BNO module, exact ESP32
DevKit mapping and verified power budget.

## Source and reproducibility

| Archive | SHA-256 | Active design reviewed |
|---|---|---|
| BNO085_Main_Controller_CAN_RevA.zip | A261559C3D23C0589885271BF912A48C2423A4FE86D6EFF8134CE91556672173 | BNO085_Main_Controller_CAN_RevA.kicad_sch / .kicad_pcb |
| BreathTrack_3Sensor_Hub_RevA.zip | 3E9A09AE1811FC3497B696AE8FED8CEBB1BB92273CA7537765A0E7E0CF49E634 | BreathTrack_3Sensor_Hub_RevA.kicad_sch / .kicad_pcb |

Both PCBs are KiCad 9, two-layer, 1.6 mm designs.

The active files were authoritative. Historical main-controller backups were
consulted only to identify the preserved J4 pad lineage behind the provisional
GPIO25/GPIO26 mapping.

## Highest-priority findings

### H0 — Sensor pin 5 is permanent 3.3 V, not reset

Severity: hardware/firmware architecture blocker

J4, J5 and J6 all connect both pins 1 and 5 to +3V3_HUB. There are no BNO reset
nets, reset GPIOs or per-port load switches.

This directly contradicts the architecture document's five-wire assumption and
independent per-sensor reset/recovery state machine. Rev A can only attempt an
SHTP-level reset/reinitialization or power-cycle the entire hub.

Required decision before the BNO driver:

- Hardware ECO: route three GPIO-controlled reset signals or per-port power
  switches; or
- Firmware contract change: remove independent hardware-reset guarantees and
  explicitly define whole-hub recovery behavior.

Do not attach a BNO module until the mating connector's pin 5 is identified. If
it is the module's active-low reset, permanent 3.3 V merely holds reset released;
if it is an output or a different signal, the connection could be unsafe.

### H1 — Physical Sensor 1 and Sensor 3 labels appear swapped

Severity: measurement identity/data-integrity blocker

The PCB coordinate evidence associates:

- rear-silkscreen Sensor 1 with J6 / BNO3 / USART3;
- Sensor 2 with J5 / BNO2 / USART2; and
- rear-silkscreen Sensor 3 with J4 / BNO1 / USART1.

If firmware assumes BNO1 equals the connector marked Sensor 1, the outer channels
will be silently exchanged. In a respiratory research system, that can corrupt
the anatomical mapping while all electronics appear healthy.

Required action: confirm on the manufactured board, then correct the next PCB
silkscreen or make an explicit, photographed translation table used by firmware,
harness labels and study setup.

### H2 — Exact BNO085 breakout and harness remain unknown

Severity: connection and bring-up blocker

The hub exposes only:

- 3.3 V;
- ground;
- hub TX to sensor RX;
- sensor TX to hub RX; and
- a second permanent 3.3 V contact.

It does not expose BNO08X interface-selection or clock-source signals. The exact
module must therefore already be configured for UART-SHTP and must provide a
crystal or external clock. The BNO08X UART is fixed at 3 Mbit/s, and CEVA states
that the internal clock is not reliable for UART operation.

Required evidence: breakout manufacturer/model, schematic or datasheet, mating
connector pinout, interface-strap state, oscillator population and final
wire-to-wire harness drawing.

### H2A — Rev A omits the BNO HINT timing reference

Severity: measurement-timing architecture blocker

The three hub connectors expose only power, ground and two-wire UART. None
routes the BNO08X `H_INT_N`/HINT signal to the STM32. CEVA's official
[Sensor Hub Transport Protocol](https://www.ceva-ip.com/wp-content/uploads/Sensor-Hub-Transport-Protocol.pdf)
states that accurate message timestamping over UART requires a separate HINT
signal. The BNO08X timebase-reference and report-delay fields are defined
relative to that transport reference; RX/TX alone provides no equivalent exact
host timestamp.

Consequences for Rev A:

- CAN can align the four hub clocks, but cannot remove unknown BNO-to-UART
  transport latency.
- UART delimiter/receive-complete time may be used only as an estimated sample
  time and must be marked as such in recorded status.
- The sub-2-ms inter-hub CAN clock target must not be reported as sub-2-ms
  inter-sensor measurement alignment.
- A guaranteed measurement-time target requires a measured latency bound or a
  hardware ECO routing one HINT input per sensor to capture-capable STM32 GPIOs.

Before writing the sensor scheduler, verify the exact module exposes HINT and
measure two-wire UART latency/jitter with batching disabled. Keep the timing
quality flag degraded until that evidence exists.

### H3 — ESP32 CAN pads are known; exact populated-module pins are not final

Severity: main-firmware bring-up blocker

The active board proves:

- J4 pad 8 = CAN_TX;
- J4 pad 9 = CAN_RX.

Preserved PCB pad UUIDs link those positions to D25 and D26 in the latest
prototype backup. This makes GPIO25 TX and GPIO26 RX a strong candidate, not a
guess. The active schematic nevertheless uses a generic socket, and the exact
DevKit model/orientation is absent.

Required action: continuity-test the populated module or provide its exact
pinout/photo before committing the TWAI constants.

The prototype used these same pads for TFT_SCK and TFT_MOSI. Disable any
inherited display initialization on GPIO25/GPIO26 before starting TWAI.

### H4 — Power budget and connector current need full-load measurement

Severity: electrical reliability blocker

Main power path:

~~~text
USB-C VBUS -> 2 A hold PTC -> +5V_SYS -> main J2 -> all hub J2/J3 connectors
~~~

The JST GH family is rated at 1 A with AWG26, according to the
[JST GH specification](https://www.jst-mfg.com/product/pdf/eng/eGH.pdf).
The first trunk power and ground contacts carry the aggregate current of all
hubs. The 2 A PTC therefore does not protect a 1 A connector against sustained
overload.

Each hub uses a 500 mA TLV75533 linear regulator from 5 V to 3.3 V. Its
dissipation is approximately:

~~~text
P_LDO = (5.0 V - 3.3 V) * I_3V3
300 mA -> about 0.51 W
500 mA -> about 0.85 W
~~~

Three sensor modules, MCU, transceiver, protection leakage and LED share this
single rail. Actual module current and enclosure temperature are unknown.

The USB-C input has no USB-PD controller and does not measure the source's
advertised Type-C current. Use a known current-capable 5 V source for bring-up,
and validate compliance separately.

Required measurements:

- idle and worst-case current per hub with zero, one and three sensors;
- LDO case/board temperature and 3.3 V ripple;
- aggregate current including ESP32 Wi-Fi/recording peaks;
- first-connector current and temperature;
- 5 V and 3.3 V at the last hub under worst-case load; and
- startup/brownout behavior.

### H5 — CAN TVS and transceiver ratings need protection coordination review

Severity: robustness risk, not yet a proven failure

Both boards use TCAN332G transceivers with PESD2CANFD24V-UX protection. TI rates
TCAN332G bus pins to +/-14 V absolute maximum. Nexperia specifies the selected
24 V TVS family at 24 V reverse standoff and about 33 V clamp at 1 A. See the
[TI TCAN332G datasheet](https://www.ti.com/lit/ds/symlink/tcan332g.pdf) and
[Nexperia PESD2CANFD24V-U data](https://www.nexperia.com/product/PESD2CANFD24V-U).

The external TVS therefore does not, by itself, guarantee clamping below the
transceiver's absolute maximum. Review the expected ESD/surge/DC-fault threat,
source impedance and transceiver's built-in ESD capability. Validate by the
required immunity test or select a coordinated protection/transceiver pair.

## Main-controller review

### USB-C input

- Proper USB-C sink CC resistors are present: 5.1 kohm on CC1 and CC2.
- The port is intentionally power-only; USB data and SBU are unused.
- F1 is the upstream resettable fuse.
- D1 is a 5 V TVS across the protected rail.
- D5 blocks reverse feed from the removable DevKit's USB supply to the trunk.
- There is no ideal power mux; avoid assuming arbitrary dual-USB powering is
  safe until tested.

### CAN

- U2 is TCAN332GDR at 3.3 V.
- CAN_TX drives TXD and RXD returns CAN_RX.
- Pins 5 and 8 are NC, so no standby/enable control exists.
- R7 is fixed 120 ohm termination.
- D4 protects CANH/CANL to ground.
- The on-board CAN segments are short, but not declared as a differential-pair
  net class or controlled impedance.

### ESP32 carrier

- J3 is the 3.3 V-side socket; J4 is the VIN-side socket.
- Only CAN_TX, CAN_RX, ground and the two supply contacts are used in Rev A.
- The removable DevKit provides its own programming USB interface.
- The exact DevKit model and all OLED/LED/button pins are absent.
- TP3/TP4 expose CAN_TX/CAN_RX and TP5/TP6 expose CANH/CANL.

The repository's existing ESP32-BNO055-Breath-Sensing-Device program is not the
working BNO085/OLED baseline described by the architecture document:

- it targets PlatformIO Arduino board esp32dev;
- it uses BNO055 through two PCA9548A buses;
- its README uses GPIO22/23 for one bus while source uses GPIO21/23; and
- it contains no authoritative OLED mapping.

Do not migrate peripheral constants from that directory without identifying the
actual working firmware revision.

### Local 3.3 V buck

The TLV62569 regulator creates a main-board net named 3V3_HUB. That net remains
local and is not on trunk J2. It powers only its local regulator support,
indicator and test point in the active PCB. The name and the GREEN_HUB_POWER
indicator are misleading because remote hubs use +5V_SYS and regulate locally.

Consider renaming or documenting this rail in the next schematic revision.

## Hub review

### MCU and clock

- U2 is STM32G0B1CCT6.
- Three independent USART mappings are valid for USART1/2/3.
- FDCAN1 mapping PD0/PD1 is valid.
- DMA/DMAMUX resources can support all six UART RX/TX requests.
- Y1 is 16 MHz with two 12 pF capacitors and a 0 ohm output link.
- Exact crystal MPN, load capacitance, ESR and drive level are not present.
- Firmware should initially preserve SWD and prove HSE before depending on its
  clock for UART/FDCAN.

The hardware can support an exact/acceptable 3 Mbit/s UART and 1 Mbit/s CAN, but
the PLL and peripheral kernel clocks must be chosen deliberately and validated
with a logic analyzer/oscilloscope.

### Reset, SWD and debug

- MCU NRST has 100 nF to ground and is routed to J1.
- J1 follows the expected six-pad Tag-Connect SWD mapping.
- PA13/PA14 must remain available for SWD during bring-up.
- J1 pin 6 is NC; there is no SWO.
- No dedicated debug UART connector or test point exists.
- All three main USARTs are occupied by BNO ports.

Plan to debug initial firmware through SWD, status LED and CAN. If temporary UART
logging is essential, it needs an explicitly approved alternate pin/test fixture;
do not steal a sensor UART silently.

### Hub identity

SW1 and R3/R4 implement a real hardware two-bit node ID:

- PC6 = bit 0;
- PC7 = bit 1;
- open = 0;
- closed = 1.

This is preferable to four divergent builds or immediate flash provisioning for
the Rev A prototype. Sample the pins at boot and publish the ID in diagnostics.
Physically document which switch is bit 0/bit 1 and the ON direction.

### CAN trunk

- J2 and J3 are direct feed-through, pin-for-pin.
- U3 is always-active TCAN332GDR.
- JP1 is a normally open solder jumper in series with the hub's 120 ohm R2.
- There is no isolation, common-mode choke or local CAN disconnect.
- One connector/trace short can take down the complete trunk.

Use a twisted CANH/CANL pair with a common ground, keep external stubs short and
test at final cable length/load. The short PCB routes are unlikely to dominate
at 1 Mbit/s, but they are not impedance-controlled or consistently coupled.

### Hub power

~~~text
+5V_TRUNK
   |-- D1 TVS to GND
   +-- FB1 ferrite --> +5V_HUB_LOCAL --> TLV75533 --> +3V3_HUB
~~~

- U1 enable is tied high, so the LDO is always on.
- There is no local fuse, reverse-polarity device, load switch or per-sensor
  current limiting.
- A shorted rail/TVS at one hub can pull down the chain.
- Injecting 5 V at a hub can back-power the main/trunk path; the intended supply
  point is the main USB-C input.
- VBAT is tied to +3V3_HUB, so backup-domain retention is lost when power is off.
- TP1/TP2/TP3/TP4 expose trunk 5 V, filtered 5 V, 3.3 V and ground.

### Connector and release issues

- Main and hub four-pin custom footprint files are byte-identical, so electrical
  pad numbering is consistent.
- Main J2 metadata identifies genuine JST SM04B-GHS-TB; hub J2/J3 metadata names
  an XKB GH-compatible part. Verify footprint, latch and mating-housing
  compatibility on physical parts.
- Connector orientations differ around the boards. Never derive contact order
  from left-to-right appearance; use pad 1 and continuity.
- Main and hub custom connector 3D paths omit the
  BreathTrack_JST_GH_Footprint1 directory level and will not resolve as archived.
- JP1 function, hub-ID bit order and connector pin 1 are not clearly identified
  on production silkscreen.

## Architecture-document reconciliation

| Architecture statement/check | Rev A result | Effect |
|---|---|---|
| Main J2 is 5 V, GND, CANH, CANL | Confirmed | Straight-through harness is valid |
| Main has permanent 120 ohm | Confirmed | Main is one endpoint |
| Hub JP1 enables 120 ohm | Confirmed | Close only at final hub |
| ESP32 TWAI GPIOs from schematic | Active sockets only; historical candidate 25/26 | Bench confirmation still required |
| CAN transceiver standby/enable | None on TCAN332G | Remove mode GPIO from firmware |
| Hub status LED active HIGH | Confirmed PB5 | Safe firmware constant |
| Three independent UARTs | Confirmed | USART1/2/3 mappings are valid |
| Sensor pin 5 is reset | Contradicted: permanent 3.3 V | Per-sensor hardware reset impossible |
| Three BNO reset GPIOs | Contradicted: none | Architecture/ECO decision required |
| Standard J1 SWD mapping | Confirmed, pin 6 NC | SWD bring-up path valid |
| No confirmed prototype ID hardware | Outdated | PC6/PC7 DIP supports IDs 0–3 |
| Debug UART may be exposed | Not exposed | Use SWD/LED/CAN |
| 16 MHz source | Confirmed | Clock tree/timing still unresolved |
| OLED pins from working program | No matching program in repo | Need actual firmware/hardware |

## Release-package quality

The archives are editable KiCad projects, not complete manufacturing releases.
They do not include:

- generated BOM;
- Gerbers and drill files;
- pick-and-place/position output;
- assembly drawings;
- PDF schematic;
- ERC/DRC reports;
- cable/harness drawings;
- approved mating-connector BOM; or
- first-article test results.

No saved ERC/DRC exclusions were found, but that does not prove a clean check.
Before another fabrication release:

1. run current KiCad ERC and DRC;
2. resolve all accepted exceptions explicitly;
3. fix hub connector 3D paths and BOM metadata;
4. correct stale main title-block references to the former MUX prototype;
5. add board revision, connector pin-1, hub-ID and JP1 legends;
6. resolve Sensor 1/Sensor 3 silkscreen;
7. decide the sensor reset ECO; and
8. generate and archive the complete manufacturing package.

The main PCB also contains a small internal circle on Edge.Cuts that is not an
explicit NPTH mounting-hole footprint, and its stack-up leaves copper finish as
None. Clarify the mechanical intent and fabrication finish before release.

## Bench validation sequence

### A. Before applying power

1. Photograph board revisions, DevKit orientation, switch orientation and all
   cable mating faces.
2. Continuity-test every trunk cable 1-to-1, 2-to-2, 3-to-3 and 4-to-4.
3. Identify pad 1 using the PCB/footprint, not wire color or visual left/right.
4. Verify no shorts from 5 V or 3.3 V to ground.
5. Measure main-only CANH-to-CANL at about 120 ohm.
6. Add the final hub with JP1 closed and verify about 60 ohm.
7. Confirm every intermediate JP1 remains open.
8. Continuity-test J4.8/J4.9 to the mounted DevKit and record exact GPIOs.
9. Map every BNO harness pin and prove permanent 3.3 V on hub pin 5 is safe.

### B. Hub power and MCU

1. Use a current-limited 5 V bench supply with all BNO modules disconnected.
2. Verify TP1, TP2 and TP3 values, startup shape, ripple and current.
3. Check U1 and protection components for heating.
4. Connect ST-LINK with hub power already present; verify VREF, SWDIO, NRST,
   SWCLK and ground.
5. Boot on HSI16, blink PB5 active HIGH, then validate the 16 MHz HSE.
6. Read all four PC6/PC7 switch states and create the physical truth table.

### C. Sensors

1. Validate one known BNO module and cable on one port only.
2. Scope a 3 Mbit/s UART bit period and inspect framing/error counters.
3. Repeat independently on USART1, USART2 and USART3.
4. Correlate electrical BNO channel with the physical silkscreen location.
5. Test disconnect, reconnect, corrupt stream and protocol-reset behavior.
6. Decide what the system does when a sensor cannot recover without a whole-hub
   power cycle.
7. Load all three sensors and measure LDO temperature/current/ripple.

### D. CAN

1. Prove STM32 FDCAN internal loopback first.
2. Test main plus one hub with exactly two terminations.
3. Verify 1 Mbit/s timing and inspect CANH, CANL and differential waveform at the
   far endpoint.
4. Log error-active/passive, bus-off, recovery and queue-drop counters.
5. Repeat with four hubs, final cables and all sensor traffic.
6. Repeat during ESP32 Wi-Fi/browser/recording peaks and sensor reconnects.

### E. Full power

1. Measure aggregate 5 V current and startup peak.
2. Measure last-hub 5 V and 3.3 V at maximum intended load.
3. Confirm the first trunk connector stays within its rating and acceptable
   temperature.
4. Exercise undervoltage and cable-disconnect behavior with current limiting.
5. Do not power the trunk from a hub while USB-C is connected unless the
   reverse-power path has been explicitly evaluated.

## Inputs still needed for the next phase

- Exact ESP32 DevKit model, clear top/bottom photos and insertion orientation
- Continuity result for active J4 pads 8/9 to ESP32 GPIOs
- The actual working ESP32 firmware that contains OLED/UI/recording behavior
- Exact OLED module and wiring
- Exact BNO085 breakout/module model and schematic
- Final five-wire BNO harness mapping and UART strap/clock evidence
- Decision: Rev A firmware limitation or hardware ECO for sensor reset
- Confirmation/correction of physical Sensor 1/2/3 labeling
- Final cable lengths, conductor gauge and CAN pair construction
- Full-load current and thermal measurements
- Exact crystal MPN

## Primary component references

- [TI TCAN332G datasheet](https://www.ti.com/lit/ds/symlink/tcan332g.pdf)
- [ST STM32G0B1 datasheet](https://www.st.com/resource/en/datasheet/stm32g0b1cc.pdf)
- [ST STM32G0x1 reference manual RM0444](https://www.st.com/resource/en/reference_manual/rm0444-stm32g0x1-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)
- [CEVA BNO08X datasheet](https://www.ceva-ip.com/wp-content/uploads/BNO080_085-Datasheet.pdf)
- [TI TLV755P 500 mA LDO datasheet](https://www.ti.com/lit/ds/symlink/tlv755p.pdf)
- [TI TLV62569 2 A buck datasheet](https://www.ti.com/lit/ds/symlink/tlv62569.pdf)
- [Nexperia PESD2CANFD24V-U product data](https://www.nexperia.com/product/PESD2CANFD24V-U)
- [JST GH connector specification](https://www.jst-mfg.com/product/pdf/eng/eGH.pdf)
