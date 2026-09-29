# BreathTrack AMS — New Firmware Architecture and Codex Handoff

**Status:** Firmware design basis for the manufactured RevA main and sensor-hub PCBs
**Architecture:** 1 ESP32 main controller + 4 STM32 sensor hubs + 12 BNO085 sensors
**Purpose:** Replace the old ESP32 + TCA9548A/MUX acquisition layer while preserving the useful ESP32 web, display, recording and application logic.

---

## 1. Instruction to Codex

Use this document as the firmware architecture contract. Before writing hardware-dependent code, inspect:

1. The latest main-controller KiCad project.
2. The latest STM32 sensor-hub KiCad project.
3. The existing ESP32/MUX firmware.
4. The exact ESP32 DevKit pin labels or module documentation.

Do not guess any GPIO or connector pin. First generate a verified `Hardware Pin Map` from the schematic and compare it with the constants marked **CONFIRM FROM SCHEMATIC** in this document. Stop and report any conflict before compiling or flashing.

Create the new firmware in a new repository or branch. Do not destroy the working ESP32/MUX program. Reuse its proven Wi-Fi, web application, OLED, settings, recording, calibration and export code where practical, but remove the old direct BNO085/MUX acquisition path from the new build.

The final repository must contain two independently buildable firmware applications plus shared protocol definitions:

```text
breathtrack-firmware/
├── README.md
├── docs/
│   ├── architecture.md
│   ├── hardware-pin-map.md
│   ├── can-protocol.md
│   ├── bring-up-checklist.md
│   └── validation-plan.md
├── shared/
│   └── protocol/
│       ├── breathtrack_can.h
│       ├── breathtrack_types.h
│       └── protocol_tests/
├── hub-stm32g0/
│   ├── Core/
│   ├── Drivers/BNO085_UART/
│   ├── App/
│   └── README.md
├── main-esp32/
│   ├── src/
│   ├── include/
│   ├── web/
│   └── README.md
└── tools/
    ├── can_decoder.py
    ├── session_converter.py
    └── packet_loss_report.py
```

The shared protocol header must be usable from both C and C++ and must not depend on either STM32 HAL or ESP32 libraries.

---

## 2. System purpose

BreathTrack measures chest-wall movement while the subject is lying supine with minimal major-body motion. Twelve BNO085 IMUs are distributed across four stretchable chest belts. The resulting motion data will be displayed in a web application and later used to estimate respiratory/lung-volume behaviour. The motion-derived estimate will be compared and aligned with separately recorded spirometer data.

Required sensor data currently defined:

- Accelerometer: 100 Hz per sensor.
- Gyroscope: 100 Hz per sensor.
- Magnetometer: 50 Hz per sensor.
- Sensor timestamp/sample sequence.
- BNO085 accuracy/calibration state.
- Sensor/hub health and fault counters.

Optional reports such as rotation vector/quaternion must remain disabled in the initial build unless the research pipeline confirms that they are required. They may be enabled later after CAN-load testing.

---

## 3. Old and new architecture

### 3.1 Old architecture being retired

```text
ESP32
├── I²C bus A → TCA9548A MUX A → BNO085 sensors
└── I²C bus B → TCA9548A MUX B → BNO085 sensors
```

The old program directly selected MUX channels, initialized the BNO085 devices and read sensor reports on the ESP32. The old sensor I²C buses were GPIO18/19 and GPIO32/33. Those old MUX GPIO assignments are not automatically valid for the new CAN interface.

### 3.2 New manufactured architecture

```mermaid
flowchart TD
    M["ESP32 main — pocket"] -->|"5 V + CANH/CANL"| H1["Hub 1 — STM32G0B1"]
    H1 --> H2["Hub 2 — STM32G0B1"]
    H2 --> H3["Hub 3 — STM32G0B1"]
    H3 --> H4["Hub 4 — STM32G0B1"]
    H1 --> S1["BNO 1–3"]
    H2 --> S2["BNO 4–6"]
    H3 --> S3["BNO 7–9"]
    H4 --> S4["BNO 10–12"]
```

Each hub is an independent acquisition node:

- STM32G0B1CCT6 MCU.
- Three BNO085 sensors over three independent full UART-SHTP links.
- One 3.3 V CAN transceiver.
- 5 V received from the trunk and regulated locally to 3.3 V.
- CAN forwarding through two four-pin trunk connectors.
- Optional 120 Ω termination enabled only on the last hub.
- SWD programming through a TC2030 no-legs footprint.

The ESP32 is no longer responsible for BNO085 electrical interfaces. It becomes the coordinator, time master, CAN receiver, session manager, UI/web server and data gateway.

---

## 4. Confirmed hardware details

### 4.1 Main controller

- Existing 30-pin ESP32 DevKit mounted in two 1×15 female sockets.
- Header row-to-row centre distance: 25.4 mm.
- Header pitch along each row: 2.54 mm.
- Existing ESP32/OLED program and board are retained.
- Main USB-C connector is a 5 V power-only input; it is not the ESP32 programming connector.
- ESP32 is programmed using the USB connector on the removable ESP32 DevKit.
- Main J2 trunk pinout:

```text
J2 pin 1 = +5V_SYS
J2 pin 2 = GND
J2 pin 3 = CANH
J2 pin 4 = CANL
```

- Main CAN transceiver is powered by `ESP_3V3`.
- Main contains a permanent 120 Ω CAN termination resistor.
- ESP32 CAN/TWAI TX and RX GPIO numbers are **CONFIRM FROM SCHEMATIC**.
- Main uses a TCAN332G transceiver with no standby, enable, silent or shutdown
  control pin. It operates normally whenever powered; firmware must not invent
  a transceiver-enable GPIO.
- Exact OLED interface GPIOs must be taken from the existing working program and checked against the exact DevKit. Do not reassign them merely to simplify the CAN code.

### 4.2 Sensor hub

- MCU: STM32G0B1CCT6.
- Local regulator: TLV75533PDBVR, 5 V to 3.3 V.
- CAN transceiver U3: TCAN332GDR, 3.3 V.
- CAN protection D2: PESD2CANFD24V-UX.
- 5 V input protection D1: SMF5.0A connected from `+5V_TRUNK` to GND.
- J2 and J3 are four-pin GH-compatible CAN/power IN/OUT connectors.
- J4, J5 and J6 are five-pin JST-GH sensor connectors using PCB part `SM05B-GHS-TB(LF)(SN)`.
- Cable housing: `GHR-05V-S`; contacts: `SSHL-002T-P0.2`.
- JP1 enables the hub's 120 Ω CAN termination.
- J1 programming footprint: `Tag-Connect_TC2030-IDC-NL_2x03_P1.27mm_Vertical`.
- Status LED D3 is PB5 and is wired GPIO → R5 → LED anode, LED cathode → GND. It is therefore active HIGH.
- Hub ID inputs are PC6 (bit 0) and PC7 (bit 1), each with an external 10 kΩ
  pulldown. Open = 0 and closed = 1; firmware latches both once at boot as
  defined in section 13.

Confirmed STM32 peripheral mapping:

| Function | STM32 pins | Package pins | Direction from STM32 |
|---|---|---:|---|
| BNO1 USART1 | PB6 / PB7 | 45 / 46 | PB6 TX, PB7 RX |
| BNO2 USART2 | PA2 / PA3 | 13 / 14 | PA2 TX, PA3 RX |
| BNO3 USART3 | PB10 / PB11 | 22 / 23 | PB10 TX, PB11 RX |
| FDCAN1 | PD0 / PD1 | 38 / 39 | PD0 RX, PD1 TX |
| SWD | PA13 / PA14 | 35 / 36 | SWDIO / SWCLK |
| Reset | PF2 | 10 | NRST |

Sensor naming on the physical PCB:

```text
J4 = BNO1 / firmware port 0
J5 = BNO2 / firmware port 1
J6 = BNO3 / firmware port 2
```

The confirmed J4/J5/J6 pin order is:

| Pin | J4 / BNO1 | J5 / BNO2 | J6 / BNO3 |
|---:|---|---|---|
| 1 | +3V3_HUB | +3V3_HUB | +3V3_HUB |
| 2 | GND | GND | GND |
| 3 | STM32 TX / BNO cable RX | STM32 TX / BNO cable RX | STM32 TX / BNO cable RX |
| 4 | STM32 RX / BNO cable TX | STM32 RX / BNO cable TX | STM32 RX / BNO cable TX |
| 5 | +3V3_HUB | +3V3_HUB | +3V3_HUB |

RevA has no per-sensor reset, power-control, or HINT conductor. Pin 5 is
permanently 3.3 V and must be proven safe against the exact BNO module pinout
before connecting a harness. Recovery is limited to SHTP/SH-2 software
reinitialization or power-cycling the whole hub.

### 4.3 Programming interface

Expected standard TC2030 ARM-SWD mapping, to be checked against J1 schematic nets:

```text
TC2030 pin 1 = Target VREF / +3V3_HUB
TC2030 pin 2 = SWDIO
TC2030 pin 3 = NRST
TC2030 pin 4 = SWCLK
TC2030 pin 5 = GND
TC2030 pin 6 = SWO or NC
```

The user already has an ST-LINK/V2. An official 20-pin ST-LINK/V2 connects using:

```text
Hub TC2030 pads
→ TC2030-IDC-NL cable
→ ARM20-CTX adapter
→ ST-LINK/V2
→ computer
```

The hub must normally be powered from its 5 V connector while programming. ST-LINK VREF senses the target 3.3 V level; do not inject 5 V through the SWD connection.

---

## 5. Physical network and termination

Network topology:

```text
Main J2 → Hub 1 → Hub 2 → Hub 3 → Hub 4
```

Every interconnect is straight through:

```text
1 → 1 (+5 V)
2 → 2 (GND)
3 → 3 (CANH)
4 → 4 (CANL)
```

Termination configuration:

```text
Main fixed 120 Ω = fitted
Hub 1 JP1         = open
Hub 2 JP1         = open
Hub 3 JP1         = open
Hub 4 JP1         = closed
```

With the complete system powered off, resistance between CANH and CANL should be approximately 60 Ω. When testing only the main and one hub, close that hub's JP1 so the test network still has two 120 Ω terminations.

---

## 6. Firmware ownership

### 6.1 STM32 hub firmware owns

- Power-on self-test and reset-cause logging.
- Initialization of three independent BNO085 UART-SHTP links.
- Per-sensor parser and state; no shared/global BNO parser state.
- BNO report configuration.
- Sensor report timestamping and sequence assignment.
- Unit conversion and fixed-point packing.
- CAN transmission at 1 Mbps Classical CAN.
- CAN control/configuration reception.
- Hub health, sensor health, errors and recovery.
- Independent per-sensor parser and SH-2/software reinitialization; RevA cannot
  independently hardware-reset or power-cycle a port.
- Watchdog servicing only when critical tasks are healthy.
- Boot-latched PC6/PC7 hub identity; other persistent configuration only when
  separately defined and CRC-protected.

### 6.2 ESP32 main firmware owns

- 1 Mbps TWAI/Classical-CAN operation.
- Network discovery and verification of four hubs.
- System/session time master.
- Recording start/stop control.
- Reconstruction of timestamps from hub anchors and sample counters.
- Global mapping of 12 sensors.
- Packet-loss and sequence-gap detection.
- Data buffering and forwarding to the web application.
- Existing Wi-Fi/BLE behaviour where still required.
- Existing OLED/UI behaviour.
- Recording/session file format.
- User-visible health/fault information.
- Configuration commands sent to hubs.
- Future hub firmware-update transport, but not in the first bring-up milestone.

---

## 7. Existing ESP32 program: preserve versus replace

### Preserve after inspection

- Project/build framework and known-good ESP32 board definition.
- OLED initialization and UI layout.
- Wi-Fi access-point/client configuration.
- Web server, WebSocket and browser application.
- Recording controls and session state.
- Existing sensor naming/body-position model if already correct.
- Calibration settings and user configuration storage.
- Data export and spirometer comparison code that is independent of the MUX.
- Error display, status pages and logging utilities.

### Replace or disable

- TCA9548A drivers.
- MUX address/channel selection.
- Direct BNO085 initialization from ESP32.
- Direct I²C sensor polling.
- I²C-bus recovery used only for the MUX architecture.
- Assumptions that all sensor readings are generated in one ESP32 loop.

### Compatibility boundary

Create a common application-level structure so the rest of the old application does not care whether data originally came from MUX/I²C or CAN:

```c
typedef struct {
    uint8_t  global_sensor_id;   // 0..11
    uint8_t  hub_id;             // 0..3
    uint8_t  port_id;            // 0..2
    uint8_t  accuracy;
    uint16_t sample_counter;
    uint64_t timestamp_us;
    int16_t  accel_mg[3];
    int16_t  gyro_cdeg_s[3];
    int16_t  mag_dut[3];
    uint32_t validity_flags;
} BreathTrackSample;
```

The CAN receiver/aggregator should produce this structure. The web, display, recording and analysis layers should consume it.

---

## 8. BNO085 hub driver design

### 8.1 Electrical/transport mode

- Mode: full bidirectional UART-SHTP.
- Baud rate: 3,000,000 baud on each of the three independent UARTs.
- BNO085 interface-selection pin P1 is pulled to the hardware state selected for full UART operation.
- STM32 TX connects to BNO085 SCL/RX.
- STM32 RX connects from BNO085 SDA/TX.
- Connector pin 5 is permanent +3.3 V, not reset. No HINT signal is routed.

### 8.2 Do not use a single-instance library unchanged

Many Arduino/Adafruit BNO08x implementations assume one device or use global parser/transport state. The hub must operate three devices simultaneously. Codex must confirm that every parser, channel sequence, RX buffer, TX buffer, advertisement state, report state and error counter is stored inside a per-sensor context.

Use one instance per port:

```c
typedef struct {
    UART_HandleTypeDef *uart;
    DMA_HandleTypeDef  *rx_dma;

    uint8_t             rx_dma_buffer[1024];
    uint8_t             frame_buffer[512];
    volatile uint16_t   dma_last_position;

    BnoShtpParser       parser;
    BnoReportState      reports;
    uint32_t            last_packet_us;
    uint32_t            packet_count;
    uint32_t            parse_error_count;
    uint32_t            reinit_count;
    uint8_t             online;
    uint8_t             accuracy;
} BnoPortContext;
```

Do not allocate memory dynamically after startup.

### 8.3 UART reception

- Use DMA circular reception or HAL receive-to-idle DMA.
- Do not poll the UART byte by byte at 3 Mbps.
- Each UART has its own DMA buffer and parser state.
- Parsing must tolerate partial frames, multiple frames per DMA block, escaped/framed UART data, malformed lengths and sequence discontinuities.
- A malformed packet on one BNO port must not disturb the other two ports.

### 8.4 Initialization sequence per sensor

1. Clear only that sensor's parser and counters required for initialization.
2. After hub power-up, wait for boot/advertisement with a bounded timeout.
3. Complete SHTP/SH-2 initialization.
4. Enable accelerometer report at 10,000 µs.
5. Enable calibrated gyroscope report at 10,000 µs.
6. Enable calibrated magnetic-field report at 20,000 µs.
7. Record report-enable acknowledgement/status.
8. Mark sensor online only after valid reports arrive.

Initialize sensors sequentially during the first bring-up to simplify debugging and reduce simultaneous startup traffic. Parallel initialization can be considered later.

### 8.5 Per-sensor recovery

- No valid packet for 200 ms: mark stale and raise a health flag.
- Attempt a per-port soft reconfiguration once.
- If still stale and transport communication remains possible, attempt the
  documented SH-2/SHTP software reset and rebuild only that port's parser state.
- Retry with bounded backoff, for example 100 ms, 500 ms and 2 s.
- Keep the other two sensors and CAN operational.
- Every recovery attempt and result must increment counters and be reported to the ESP32.
- If software recovery fails, keep that port offline; RevA cannot independently
  hardware-reset or power-cycle it. Do not reset the whole hub automatically for
  one failed sensor.
- Never hide a reinitialization by restarting the acquisition counter; report
  the event and preserve the hub-wide session timeline.

---

## 9. Hub scheduling model

Initial implementation should use STM32 HAL with DMA and a deterministic cooperative scheduler. FreeRTOS is not required for the first bring-up.

Suggested execution model:

```text
Interrupt/DMA context:
- Capture UART DMA/IDLE events.
- Capture FDCAN RX events.
- Update monotonic timer sources.
- Push only small descriptors/flags; do not parse large packets in ISR.

Main loop:
- Drain UART1/2/3 DMA data into three independent parsers.
- Update sensor state.
- Process received CAN commands.
- Pack and queue CAN data frames.
- Send scheduled health/time-anchor frames.
- Run per-sensor timeout/recovery state machines.
- Service watchdog only after required subsystems report healthy progress.
```

Suggested priorities if an RTOS is added later:

1. UART/DMA processing.
2. CAN RX/control and time sync.
3. CAN TX sensor frames.
4. Sensor recovery/health.
5. LED/status and noncritical logging.

---

## 10. CAN physical and controller configuration

- Protocol: Classical CAN 2.0, standard 11-bit identifiers.
- Nominal bit rate: 1,000,000 bit/s.
- Data field: maximum 8 bytes.
- STM32 peripheral: FDCAN1 operated in Classical CAN mode.
- ESP32 peripheral: TWAI operated in Classical CAN mode.
- Normal operating mode, not loopback or silent mode.
- Automatic retransmission enabled for normal operation.
- Bus-off detection and logged recovery required.
- Acceptance filters should reject irrelevant identifiers but allow discovery/configuration during commissioning.
- Exact FDCAN timing values must be calculated from the configured STM32 kernel clock. Do not copy timing constants from another clock configuration.
- Exact ESP32 TWAI TX/RX GPIOs must come from the main schematic.

CAN itself already contains frame CRC, acknowledgement, arbitration and error handling. The application layer still needs sequence numbers and health counters so missing data is detectable.

---

## 11. CAN application protocol v1 — superseded section

This section is superseded **in full** by the normative
[`docs/can-protocol.md`](docs/can-protocol.md). Every identifier, payload,
flag, state transition, timestamp rule, counter rule, and validation rule must be
taken from that document and the matching tested shared codec.

The protocol tables that appeared in earlier revisions of this section are
historical design notes. They are incomplete and are forbidden as implementation
or test inputs. The normative document does not merely add to or refine those
tables; it replaces them. If the architecture narrative and the normative
protocol disagree, firmware work must stop until the documents and codec agree.

---

## 12. CAN bandwidth justification

Initial required traffic per sensor:

```text
100 accelerometer frames/s
100 gyroscope frames/s
 50 magnetometer frames/s
= 250 frames/s per sensor
```

For 12 sensors:

```text
12 × 250 = 3000 data frames/s
```

Each vector uses one 8-byte Classical-CAN frame. At roughly 120–135 transmitted bits per standard 8-byte frame after framing and typical bit stuffing, sensor traffic is approximately 360–405 kbit/s. Health, anchors, sync and commands add only a small amount. The required profile therefore fits a 1 Mbps bus with useful margin.

Do not send three-axis values as float32 or JSON over CAN. Do not add a separate timestamp CAN frame for every vector. Use fixed-point vectors, sample counters and periodic time anchors as defined above.

Before enabling quaternions or additional reports, measure real bus utilization and error counters with all 12 sensors, Wi-Fi active and recording enabled.

---

## 13. Hub identity and commissioning

RevA has a confirmed two-bit hardware ID switch. The STM32 reads PC6 as bit 0
and PC7 as bit 1. Both nets have external 10 kΩ pulldowns, so an open switch is
0 and a closed switch is 1:

```text
hub_id = (PC6 ? 1 : 0) | (PC7 ? 2 : 0)

PC7 PC6   Hub ID
 0   0       0
 0   1       1
 1   0       2
 1   1       3
```

Firmware configures PC6 and PC7 as inputs with no internal pull, samples them
after the 3.3 V rail and GPIO input path are stable, and latches the resulting
ID once during boot. All CAN identifiers for that boot epoch use the latched
value. Runtime switch changes must never change the active CAN ID; apply a
switch change by resetting or power-cycling the hub.

The firmware may retain a live diagnostic read of PC6/PC7. If it differs from
the boot-latched value, keep using the latched ID, clear heartbeat
`configuration valid`, and issue one invalid-configuration event. The ESP32 must
also reject a network with duplicate hub IDs. Set the four physical hubs to IDs
0, 1, 2, and 3 and label them; use one common firmware image, not four source
trees or four build-time IDs.

Persistent flash and UID-based assignment are not part of RevA protocol v1 hub
identity. They may be designed later for hardware without the switch, but must
not override the boot-latched RevA pins or be introduced as an undocumented v1
configuration command.

---

## 14. Time synchronization and spirometer alignment

### 14.1 Clock model

The complete and normative clock, activation-sync, acquisition-slot, anchor, and
BNO timestamp rules are in
[`docs/can-protocol.md`](docs/can-protocol.md), especially sections 4.1, 4.7,
and 5. This section is only the system-level summary:

- The ESP32 owns session time and sends a sync beacon every 100 ms.
- Start acknowledgements arm the hubs. Slot 0 begins only on the common flagged
  activation sync sent after all required hubs ACK.
- Each hub atomically timestamps sync reception and disciplines a 100 Hz local
  slot scheduler without moving already assigned timestamps backward.
- Every later sync corresponds to exactly ten acquisition slots. Anchors report
  that sync's expected slot and the scheduler timestamp of that exact slot edge,
  not an arbitrary current counter/time snapshot.
- `synced` is false when absolute hub-slot phase error exceeds 2 ms. This is a
  CAN/main-to-hub clock-alignment statement, not a BNO measurement-time claim.
- Sensor reports are mapped to the nearest slot from their BNO measurement
  timestamp, never from loop, dequeue, CAN-arrival, or browser time.

RevA BNO085 links expose UART RX/TX but no separate HINT conductor. CEVA's SHTP
specification requires HINT for accurate message timestamping over UART.
Consequently RevA BNO per-sample times are transport-arrival estimates unless an
undocumented signal path is discovered and validated. Firmware must set
`TIMING_ESTIMATED` and heartbeat `timing degraded`; CAN synchronization alone
cannot justify a sub-2 ms inter-sensor measurement-time claim. The UART arrival
reference and its measured error bounds must be specified before implementing
the sensor phase. A separate HINT conductor is the recommended hardware ECO for
a guaranteed measurement-time target; see the CEVA references in the normative
protocol document.

### 14.2 Recording session

The ESP32 must not silently begin recording when only some hubs are online. It should show:

```text
Hub count expected: 4
Hub count online:   0..4
Sensor count expected: 12
Sensor count online:   0..12
Clock-sync state per hub
```

Allow the user to start with a missing sensor only through an explicit degraded-mode confirmation, and record that condition in session metadata.

### 14.3 Spirometer data

The spirometer remains a separate data source/file. Each BreathTrack export must contain:

- Session ID.
- Session start date/time if available.
- Monotonic timestamp in microseconds.
- Hub ID, port ID and global sensor ID.
- Sample counter.
- Measurement type and units.
- Accuracy/validity flags.
- Gap, reset and recovery events.

Software alignment can then use:

1. An explicit common start marker if the spirometer system can record one.
2. A deliberate synchronization breath/event visible in both signals.
3. Cross-correlation between spirometer flow/volume features and chest-motion features.

Do not align solely using CAN arrival time or browser receipt time.

---

## 15. ESP32 software design

Keep the existing ESP32 build framework unless a concrete limitation requires migration. If it is an Arduino/PlatformIO project, the ESP32 TWAI driver may still be used directly.

Suggested modules:

```text
board_pins.*          Verified hardware constants only
can_driver.*          TWAI initialization, RX/TX, bus-off recovery
can_protocol.*        Encode/decode shared protocol
hub_registry.*        Four-hub discovery, versions and health
time_master.*         Sync beacons and timestamp reconstruction
sample_aggregator.*   Build BreathTrackSample objects
recording.*           Session lifecycle and data persistence/streaming
web_gateway.*         Binary/WebSocket transport and API
display.*             Existing OLED UI adapted to new health model
settings.*            Existing settings plus hub/sensor mappings
diagnostics.*         Counters, gaps, faults and downloadable report
```

Recommended ESP32 task model:

| Task | Role | Priority concept |
|---|---|---|
| CAN RX | Drain TWAI quickly into bounded queues | Highest application priority |
| Aggregator | Decode, map counters/timestamps, detect gaps | High |
| Sync/control | Send sync and session commands | High |
| Recording gateway | Buffer/stream full-rate records | Medium-high |
| Web/Wi-Fi | Serve UI and clients | Medium |
| OLED/UI | Human-readable status | Low |
| Diagnostics | Periodic statistics | Low |

Do not perform JSON generation, web transmission or display drawing inside the CAN receive path.

### Browser/data transport

Full-rate sensor data should use a compact binary WebSocket or binary recording format. The browser visualization may be decimated to 10–20 Hz while the recording pipeline retains the full requested sensor rate. JSON may remain for configuration and low-rate health messages.

Use bounded ring buffers. If a client is slow, drop or decimate that client's visualization stream rather than blocking CAN reception. All recording-path drops must be counted and exposed.

---

## 16. State machines

### 16.1 Hub state machine

```text
BOOT
→ LOAD_CONFIG
→ INIT_CAN
→ INIT_SENSOR_1
→ INIT_SENSOR_2
→ INIT_SENSOR_3
→ IDLE_READY
→ ARMED
→ RECORDING
→ DRAINING
→ IDLE_READY
```

Start `OK` enters `ARMED`; only the common flagged activation sync enters
`RECORDING`. Stop policy 0 enters `DRAINING` and returns `OK` only after queued
sensor frames are handled. Stop while merely armed returns directly to
`IDLE_READY`, as specified by the normative CAN protocol.

Parallel substates handle:

- Sensor stale/recovery.
- CAN error-passive/bus-off/recovery.
- Time unsynchronized/synchronizing/synchronized.
- Configuration valid/uncommissioned.

The hub should keep sending health frames even if all BNO sensors are offline, provided CAN and the MCU are functional.

### 16.2 Main state machine

```text
BOOT
→ CAN_START
→ DISCOVER_HUBS
→ VERIFY_12_SENSORS
→ READY
→ ARMING_HUBS/WAIT_START_ACKS
→ SEND_ACTIVATION_SYNC
→ RECORDING
→ STOPPING/WAIT_DRAIN_ACKS
→ READY
```

The main controller sends the activation sync only after every required hub has
ACKed Start `OK`. It does not declare recording stopped until the required Stop
ACKs confirm each hub's drain is complete.

Any hub reboot during recording must create an explicit event and visible degraded state. The ESP32 must not silently treat a restarted sample counter as continuous data.

---

## 17. Diagnostics and robustness

### Hub counters

Maintain at least:

- UART bytes received per port.
- Valid SHTP packets per port.
- UART framing/overrun errors per port.
- Parser/length/sequence errors per port.
- Valid reports by type per port.
- Sensor timeout, reset and recovery counts.
- CAN frames sent, retries, queue overflows and dropped samples.
- CAN error-passive and bus-off counts.
- Sync beacons received/missed.
- Maximum observed scheduling and CAN-queue latency.
- Reset cause and watchdog history.

### ESP32 counters

- CAN frames received by ID/type.
- TWAI RX overflow and error counters.
- Sequence gaps per hub/sensor/type.
- Duplicate/out-of-order frames.
- Hub heartbeat age.
- Sensor online/accuracy state.
- Time-anchor residual/skew per hub.
- Recording buffer high-water mark and drops.
- Web client drop/decimation counts separately from recording drops.
- ESP32 reset/brownout reason.

Counters should be visible on a diagnostics web page and included in the session summary.

---

## 18. Status LED behaviour

Hub D3 is active HIGH. After the exact GPIO is verified, use distinct nonblocking patterns:

```text
Slow blink, 1 Hz       = booted/idle, CAN available
Short double blink    = ready, three sensors online
Brief periodic pulse  = recording normally
Fast blink, 5 Hz      = configuration invalid or CAN bus-off
Three-blink pattern   = one or more BNO sensors offline
Solid ON              = bring-up firmware only; avoid as normal release state
```

LED timing must not block sensor parsing or CAN transmission.

---

## 19. Watchdogs and failure behaviour

### STM32

- Enable the independent watchdog after initial driver bring-up is stable.
- Feed it only after UART processing, CAN processing and the main scheduler have all made progress.
- Store reset cause and publish it in the next heartbeat.
- A failed BNO sensor must not intentionally trigger a whole-hub watchdog reset.

### ESP32

- Use task watchdogs for CAN RX/aggregation and recording paths.
- Preserve reset/brownout reason.
- Wi-Fi failure must not stop CAN reception or local buffering.
- A browser disconnect must not stop a recording session unless the user explicitly chooses that policy.

---

## 20. Firmware implementation sequence

### Phase 0 — inspect and freeze the pin map

Deliver `docs/hardware-pin-map.md` containing:

- Every ESP32 CAN/OLED/LED/button pin.
- STM32 LED/reset/UART/FDCAN/SWD pins.
- J1, J2, J3, J4, J5 and J6 pin orders.
- Transceiver type and the confirmed absence or presence of mode-control wiring.
- Clock sources used by UART, timer and FDCAN.
- Links to exact schematic sheet/reference for each value.

No hardware-dependent firmware should be considered safe until this file is complete.

### Phase 1 — STM32 smoke firmware

- Clock setup.
- Active-high status LED blink.
- Read and report reset cause during debugging.
- Confirm SWD flashing and reset.
- No sensors and no CAN required initially.

### Phase 2 — one BNO085 on one UART

- UART DMA receive.
- Full UART-SHTP initialization.
- Enable required reports.
- Inspect readings in the debugger or temporary debug UART.
- Verify actual report rates and error-free continuous operation.

### Phase 3 — three BNO085 sensors on one hub

- Three independent parser instances.
- Simultaneous DMA operation.
- Independent parser/SH-2 software recovery; no RevA per-port hardware reset.
- At least a 30-minute one-hub stress test.

### Phase 4 — STM32 CAN transport

- FDCAN Classical mode at 1 Mbps.
- Internal loopback test.
- Main/USB-CAN or main/hub ping test.
- Encode vector, heartbeat, anchor and event frames.
- Verify sequence and scaling with a host decoder.

### Phase 5 — ESP32 CAN integration

- Keep existing display and web program building.
- Remove/disable MUX acquisition in the new target.
- Initialize TWAI on schematic-confirmed pins.
- Decode one hub.
- Produce `BreathTrackSample` objects.
- Show hub/sensor health on serial and OLED.

### Phase 6 — four hubs and 12 sensors

- Set and verify the PC6/PC7 boot ID switches for hub IDs 0–3.
- Verify approximately 60 Ω network termination when powered off.
- Discover exactly four unique hubs.
- Map global sensor IDs 0–11.
- Run required report rates together.
- Measure CAN utilization and every loss/error counter.

### Phase 7 — recording/web integration

- Full-rate binary recording/streaming.
- Decimated visualization.
- Session start/stop acknowledgements.
- Timestamp reconstruction.
- Export format and spirometer-alignment metadata.

### Phase 8 — hardening

- Watchdogs.
- Sensor disconnect/reconnect recovery.
- CAN unplug/replug and bus-off recovery.
- Wi-Fi loss and browser reconnection.
- Power cycling and brownout testing.
- Long-duration test.
- Later: ESP32 OTA and STM32 update-over-CAN design.

---

## 21. Bring-up and validation acceptance criteria

### Electrical first article

- No short between 5 V/GND or 3.3 V/GND.
- Hub local rail is approximately 3.3 V from a 5 V input.
- No unexplained heating or current-limit event.
- Main J2 pinout and every cable verified by continuity.
- Complete unpowered CAN network measures approximately 60 Ω.

### Functional

- All four unique hubs discovered.
- All 12 sensors identified and reporting.
- Accelerometer and gyroscope achieve 100 Hz per sensor.
- Magnetometer achieves 50 Hz per sensor.
- Every missing sample is detectable by a sequence gap; there is no silent loss.
- One disconnected sensor is detected and can recover without resetting the other sensors.
- A hub reboot is detected and logged.
- CAN bus-off/disconnection is visible and recovery is logged.
- Wi-Fi/browser activity does not cause CAN RX overflow.
- Full-rate data recording is independent of visualization rate.

### Timing

- Timestamps are monotonic for every sensor.
- Hub clock offset and drift are recorded.
- Initial engineering target: inter-hub **slot-edge** reconstruction error below
  2 ms after synchronization, to be measured rather than assumed.
- RevA BNO measurement timestamps remain explicitly estimated because HINT is
  absent. Do not report the slot-edge result as inter-sensor measurement-time
  accuracy; record the timing-degraded flags and measured UART-arrival error.
- Spirometer alignment uses session timestamps plus a common marker or signal correlation, not browser time.

### Endurance

- One-hub/three-sensor test: minimum 30 minutes during development.
- Four-hub/12-sensor test: minimum 2 hours before application integration.
- Final research prototype endurance test: 72 hours with Wi-Fi and recording load representative of use.
- Report packet counts, rate statistics, gaps, resets, recoveries, CAN errors, clock drift and buffer high-water marks.

---

## 22. Remaining hardware/toolchain inputs

The RevA study has confirmed PB5 LED, PC6/PC7 ID, J1 SWD, J4/J5/J6 nets,
absence of BNO reset/HINT, absence of a transceiver mode pin, and the three UART
and FDCAN MCU pins. The remaining values must not be guessed:

1. Exact installed ESP32 DevKit model/orientation and continuity confirmation of
   the provisional GPIO25 TWAI TX / GPIO26 TWAI RX mapping.
2. Exact OLED module and interface pins used by the installed DevKit/program.
3. Exact BNO085 breakout/module and harness mapping, including proof that its
   pin connected to permanent +3.3 V is safe and that UART straps/clock are
   correct.
4. Physical Sensor 1/2/3 labeling resolution for the apparent J4/J6 silkscreen
   reversal.
5. Measured UART transport-arrival reference, latency, and jitter bounds for
   timing-estimated samples; RevA has no HINT.
6. Final STM32 clock tree and calculated UART/FDCAN/timer bit timing.
7. Exact persistent-flash page only if a future non-identity configuration
   record requires it.

Codex must record these values with their evidence source before completing the
affected hardware drivers or claiming measurement-time accuracy.

---

## 23. Required inputs when starting the Codex coding session

Attach or make available in the same Codex workspace:

- Latest main-controller KiCad ZIP.
- Latest sensor-hub KiCad ZIP.
- Existing working ESP32/MUX firmware source, not only a compiled binary.
- Exact ESP32 DevKit photograph/pinout or seller/model documentation.
- BNO085 breakout model/link and its final five-wire cable mapping.
- This architecture document.

Start the Codex request with:

> Implement the BreathTrack firmware using `BreathTrack_Firmware_Architecture_Spec.md` as the architecture contract. First inspect both KiCad projects and the existing ESP32/MUX code. Produce `docs/hardware-pin-map.md`, an old-to-new code reuse plan, and a phased implementation checklist. Do not guess any GPIO or connector pin. After the pin map is evidenced, scaffold the shared CAN protocol and the Phase 1 STM32 smoke firmware. Build and test each target where the toolchain is available, and report unresolved hardware or toolchain blockers explicitly.

---

## 24. Decisions deliberately deferred

Do not delay initial bring-up for these later features:

- STM32 firmware update over CAN.
- Automatic UID-based hub commissioning.
- Firmware signing/readout protection.
- Extra quaternion/raw sensor reports.
- Data compression beyond the defined fixed-point protocol.
- Cloud upload or production database design.
- Final lung-volume estimation/ML model.

However, keep module and protocol boundaries clean so these can be added without rewriting the hardware drivers.
