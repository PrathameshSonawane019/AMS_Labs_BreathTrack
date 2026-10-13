# BreathTrack ESP32 main controller

This PlatformIO/Arduino target implements the protocol-side ESP32 controller for
the Rev A distributed BreathTrack system. It replaces direct BNO/I2C polling
with four STM32 hubs and the normative Classical CAN v1 contract.

## Implemented controller behavior

- boot-time shared-codec golden-vector self-test;
- guarded 1 Mbit/s Classical CAN/TWAI transport;
- bounded 256-frame application receive queue;
- standard-ID, non-RTR, DLC-8 validation before portable decoding;
- bus-off, error-passive, RX-overflow, and recovery accounting;
- periodic 100 ms time-sync beacons;
- active discovery of four hubs and twelve required sensors;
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
- thread-safe latest-sample snapshots for future web/display/recording tasks;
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
- `start` requires all four hubs and all twelve sensors;
- `start degraded` still requires four hubs but explicitly allows missing
  sensors;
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

## Deliberately not enabled yet

- No GPIO25/GPIO26 access in the default build until continuity is measured.
- No embedded Wi-Fi SSID or password.
- No WebSocket upload until a credential provisioning method and a versioned
  timestamp-preserving backend packet are agreed.
- No OLED access until the installed module and its exact pins are verified.
- No physical flash/upload was performed by this implementation.

The old 37-byte WebSocket packet contains only channel plus nine floats and uses
server-arrival time. Reusing it as the authoritative recording format would
discard the new session timestamp, slot counter, validity, accuracy, gap, and
recovery information. It may later be retained only as a decimated legacy
visualization stream; recording needs a versioned binary format.
