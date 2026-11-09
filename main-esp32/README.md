# BreathTrack ESP32 main controller

This PlatformIO/Arduino target implements the protocol-side ESP32 controller for
the Rev A distributed BreathTrack system. It replaces direct BNO/I2C polling
with up to four STM32 hubs and the normative Classical CAN v1 contract.

## Implemented controller behavior

- boot-time shared-codec golden-vector self-test;
- guarded 1 Mbit/s Classical CAN/TWAI transport;
- bounded 256-frame application receive queue;
- standard-ID, non-RTR, DLC-8 validation before portable decoding;
- bus-off, error-passive, RX-overflow, and recovery accounting;
- periodic 100 ms time-sync beacons;
- active discovery of the selected hubs and their sensors;
- a hard start interlock requiring every selected hub to report valid hardware
  configuration (degraded mode does not bypass this);
- heartbeat and per-sensor health registry;
- Start/ACK/common-activation-sync session state machine;
- Stop/drain/ACK session state machine;
- exact-command retries with bounded timeouts;
- all-hub partial-start cancellation, including the case where every Start ACK
  was lost after hubs may already have armed;
- NVS-reserved command-sequence blocks for safe ESP32 restart ordering;
- time-anchor structure, counter, epoch, rollover, and residual validation;
- hub-boot epoch invalidation during a session;
- per-hub/per-port/per-type duplicate, ordering, and gap diagnostics;
- bounded four-slot sensor aggregation;
- 100 Hz accel/gyro application samples with optional same-slot 50 Hz mag;
- session timestamps reconstructed from the common activation slot;
- application validity flags for timing estimate, synchronization, gaps,
  saturation, online state, and measurement presence;
- thread-safe latest-sample snapshots for web/display/recording tasks;
- guarded SSD1306 OLED status with separate online and freshly received counts;
- bounded 512-sample WebSocket queue and versioned binary telemetry batches;
- independent low-priority Wi-Fi/WebSocket task with reconnection and counters;
- browser Start/Stop command relay through FastAPI;
- serial `status`, `start`, `start degraded`, `stop`, and `help` commands.

The CAN receive task only normalizes frames and queues them. Protocol decoding,
sample aggregation, Serial output, and future network/display work remain
outside the high-priority receive path.

## Mandatory pin verification

The complete repository sync, bench sequence, and result-recording procedure is
in [`docs/home-test-handoff.md`](../docs/home-test-handoff.md).

CAD evidence maps carrier J4 pad 8 `CAN_TX` to GPIO25 and pad 9 `CAN_RX` to
GPIO26, but the exact populated ESP32 DevKit has not been physically identified.
The default build therefore sets `BT_TWAI_PINS_VERIFIED=0` and never configures
or drives those pins.

With all power removed, verify continuity from:

1. J4 pad 8 / TP3 to the populated module's GPIO25; and
2. J4 pad 9 / TP4 to the populated module's GPIO26.

Also verify common ground, a powered 3.3 V TCAN332, and approximately 60 ohms
between CANH and CANL with the system unpowered and exactly two terminations.

## Builds

From the repository root:

```powershell
pio run -d main-esp32 -e esp32dev_phase1
pio run -d main-esp32 -e esp32dev_phase1_verified_compile
pio run -d main-esp32 -e esp32dev_rev_a_hardware
```

The default environment is electrically safe and compiles all controller logic
while leaving TWAI disabled. The second environment compile-checks the complete
TWAI path. Its pre-upload guard deliberately rejects uploads; after physical
verification, use `esp32dev_rev_a_hardware`. That environment still blocks
upload unless the one-shot `BT_HARDWARE_VERIFIED=GPIO25_GPIO26_CONFIRMED`
confirmation described in the evening bring-up checklist is present.

Run the portable controller tests with:

```powershell
powershell -ExecutionPolicy Bypass `
  -File main-esp32/controller_tests/run_tests.ps1 -Configuration Release
```

## Serial operation

At 115200 baud:

- `status` prints state, hub/sensor availability, session, gaps, samples, and
  transport errors;
- `sensors` prints each selected hub's J4/J5/J6 state, received sample rate,
  reset-attempt counter (`R`), and parser-error counter (`P`);
- `start` requires every hub and sensor selected by the build profile (four
  hubs/twelve sensors in the default profile, three/nine in the OLED profile);
- `start degraded` still requires all selected hubs but explicitly allows
  missing sensors;
- `stop` requests drain-before-ACK from all required hubs; and
- `help` prints the command list.

The main state progression is:

```text
DISCOVERING -> READY -> ARMING -> RECORDING -> STOPPING -> READY
```

Failed or timed-out Start attempts enter `CANCELING_START` and broadcast Stop
to every required hub. The controller waits until each hub confirms that it
stopped or was already idle. An unrecoverable Stop/cancel error enters `FAULT`
rather than silently claiming that recording ended.

## Application data boundary

`bt_sensor_sample_t` is the stable handoff to future display, web, and recording
tasks. Each emitted record contains hub/port/global identity, a session slot,
monotonic session timestamp, accel/gyro, optional same-slot magnetometer, sensor
accuracy, and explicit validity flags. `bt_sample_store_snapshot()` provides a
thread-safe latest value for each of the twelve sensors.

The WebSocket v2 packet is defined in
[`docs/web-telemetry-protocol.md`](../docs/web-telemetry-protocol.md). The
network task batches up to 16 explicit 36-byte records and never blocks the CAN
receive task. FastAPI keeps the live stream in memory and decimates it for the
browser; no live samples are written to PostgreSQL.

## One-hub web commissioning

1. Start the FastAPI backend and React frontend.
2. Build/upload `esp32dev_one_hub_web` using the normal hardware-confirmation
   guard, then open the serial monitor at 115200 baud.
3. Provision the network once over Serial. The values are saved in ESP32 NVS
   and the password is never printed:

   ```text
   wifi <ssid>|<password>
   server <computer-LAN-IP> 8000
   network
   ```

   As an alternative for a disposable bench build, copy
   `include/secrets.example.h` to ignored `include/secrets.h` before building.
4. Open the React dashboard. The ESP32 controller status appears before sensor
   data. Press **Start sensor stream**, inspect the three sensor charts, then
   press **Stop** to download a local CSV.

The commissioning environment requires only hub 0 and permits unverified
mounting transforms. It is intentionally unsuitable for final research data.
The production environment keeps the four-hub/configuration-valid interlock.

## Three-hub OLED commissioning

`esp32dev_three_hub_display` selects hub IDs 0, 1, and 2 (nine sensors). It uses
the user-confirmed 128x64 SSD1306 at I2C address `0x3C`, with SDA on GPIO21 and
SCL on GPIO22. Display pins are distinct from the confirmed CAN pins 25/26.
Build/upload this profile using the same one-shot CAN hardware-confirmation
guard as `esp32dev_rev_a_hardware`.

The display refreshes twice per second from a separate low-priority task.
Pages rotate every ten seconds: overview, one page per selected hub, then
Wi-Fi/server connection status (five pages for three hubs). The overview shows:

- **Hubs** counts selected hubs with a heartbeat no older than 2.5 seconds.
- **Sensors** counts sensors reported online by those fresh hub heartbeats.
- **Data RX** counts sensors with a valid accel/gyro sample received by this
  ESP32 in the last 500 ms of the current active session. It is zero while
  idle, stopping, or disconnected; a heartbeat alone never increments it.

Start a live bench stream from the web interface or Serial (`start degraded`
allows a missing sensor while still requiring all three hubs). `stop` ends the
stream. There is no automatic Start at boot. The header distinguishes idle,
streaming, missing data, CAN recovery, and controller timeout. The Serial
`status` command reports the same sensor/data counts plus OLED ACK/update/error
counters. A missing display is retried without blocking CAN reception.
Title/status occupy rows 0-15 and the three counter rows start at 16/32/48,
so text does not straddle the fixed colour boundary on yellow/blue panels.

Each hub page identifies its sensors by **J4/J5/J6**, not by the potentially
reversed rear Sensor 1/3 silkscreen. Hub numbers 1/2/3 correspond to firmware
IDs 0/1/2. The state beside each connector means:

- `LIVE`: a valid accel/gyro sample reached this ESP32 within 500 ms.
- `READY`: the hub reports the sensor online while the stream is idle.
- `NO DATA`: the hub reports it online, but current-session samples are missing;
  check the stream/CAN path before assuming that sensor needs a reset.
- `RECOVER`: an automatic software reset was recently reported or the sensor
  reports initialization.
- `CHECK`: at least three distinct reset attempts have been observed across
  ten seconds without recovery. Check power, cables and interface straps; this
  does not prove that another reset will fix it.
- `OFFLINE`: that sensor is not reported online. `HUB OFF` means its whole hub
  has no fresh heartbeat, so check hub power/CAN first.

Hub pages show only the connector and its state in large text. Detailed sample
rates and `R`/`P` counters remain available with the Serial `sensors` command.
`?` means not yet known; `R~` is an 8-bit status fallback until a full 16-bit
reset-event count arrives. Parser counts are 8-bit and reset-event counts are
16-bit; both can wrap and restart when the hub reboots. Recovery history is
retained across Start/Stop sessions and cleared for a hub when it reports a
boot. The controller requests fresh sensor status every five seconds in this
bench profile. Other profiles retain their original polling interval.

The last page shows **Wi-Fi**, **Server**, and the ESP32's IP address when
connected. `ON` confirms an active connection; `WAIT` means waiting/reconnecting,
`SETUP` means configuration is missing, and Server `OFF` means Wi-Fi is up but
the backend WebSocket is disconnected. `--` means a network update is not yet
available or has become stale. Server `ON` requires the backend WebSocket
connection, not just Wi-Fi association. Snapshot age is checked so old state
cannot remain shown as connected indefinitely if the network task stalls.
The OLED never displays passwords. Wi-Fi can connect even before a server
address is configured. Existing saved credentials and server settings are used.

Dense CAN counters are kept off the OLED. The Serial `status` command retains
CAN receive rate, gaps, TX failures, bus-off events and network connection state.
`R` counts automatic attempts already made by the hub; it is not a reset button.
Rev A has no independently controlled sensor reset/power lines. After checking
wiring/power, a manual power cycle affects the entire hub and all three sensors.

Like the one-hub web profile, this is a **bench commissioning** environment
that permits unverified mounting transforms. The display identifies it as
`BENCH`. It does not certify calibration, lossless delivery, server receipt, or
research-recording readiness. Other profiles keep display access disabled.

## Production items still deliberately external

- No GPIO25/GPIO26 access in the default build until continuity is measured.
- No committed Wi-Fi SSID or password; local values belong only in ignored
  `include/secrets.h`.
- OLED access is enabled only in the profile for the confirmed SSD1306 wiring.

The backend retains temporary compatibility with the old 37-byte BNO055 packet,
but the new controller exclusively emits WebSocket telemetry v2. The v2 format
preserves session timestamp, slot counter, validity, accuracy, gaps and sensor
identity.
