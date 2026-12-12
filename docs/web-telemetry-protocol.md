# BreathTrack WebSocket telemetry protocol v2

The ESP32 sends completed application samples, not raw CAN frames, to the
FastAPI backend at `/ws/device`. Multi-byte fields are little-endian. Fields
are encoded individually; C structure memory must never be copied directly to
the wire.

## Sample batch header (16 bytes)

| Offset | Size | Field | Value |
|---:|---:|---|---|
| 0 | 4 | magic | ASCII `BTWS` |
| 4 | 1 | version | `2` |
| 5 | 1 | message type | `1` = sample batch |
| 6 | 2 | record count | 1..64 |
| 8 | 4 | session ID | ESP32/CAN session ID |
| 12 | 4 | batch sequence | increments for every transmitted batch |

## Sample record (36 bytes)

| Offset | Size | Field | Unit |
|---:|---:|---|---|
| 0 | 1 | global sensor ID | 0..11 |
| 1 | 1 | hub ID | 0..3 |
| 2 | 1 | port ID | 0..2 |
| 3 | 1 | accuracy | 0..3 |
| 4 | 2 | sample counter | session slot, wrapping `uint16` |
| 6 | 8 | timestamp | microseconds from the common session timeline |
| 14 | 6 | acceleration XYZ | three signed `int16`, mg |
| 20 | 6 | gyroscope XYZ | three signed `int16`, centidegrees/second |
| 26 | 6 | magnetometer XYZ | three signed `int16`, deci-microtesla |
| 32 | 4 | validity flags | `BT_SAMPLE_*` from `breathtrack_types.h` |

The backend validates the exact frame length, identity relationship
`global_sensor_id == hub_id * 3 + port_id`, accuracy and validity flags. It
preserves raw values and timestamps, converts units for the React charts, and
relays every decoded record to viewers. Live v2 values remain in memory and
are not written to the database.

## Backend-to-viewer batches

The `/ws` viewer receives JSON `sensorBatch` messages containing `sessionId`,
`batchSequence`, `moduleId`, `mac`, and a `samples` array. Every record from the
ESP32 batch is retained, including multiple records from the same sensor.
Viewers must process the whole array. The current browser also accepts the
previous individual `sensorSample` messages.

Initial latest-sample previews carry `cached: true`; these populate chart
previews without increasing live counts or recorded sample totals. Recording
and CSV export retain every received non-duplicate sample. Individual-channel
previews select up to 20 points per second. The combined IMU preview groups
valid accelerations into 100 ms bins. UI snapshots refresh at 10 Hz. Stop waits for a terminal
controller state with `queueDepth == 0` before exporting the final samples.

The viewer anchors the newest device timestamp in the first live batch of a
session to browser receipt time. Cached samples cannot set that anchor. Vernier
USB samples use the Arduino clock with a separate browser receipt anchor.
The [comparison chart](breath-comparison.md) uses the resulting browser timestamps
to display both streams together. USB and Wi-Fi delays limit timing precision.

## Control messages

Browser-to-backend and backend-to-ESP32 control messages are JSON text:

```json
{"type":"command","command":"start","allowDegraded":true}
{"type":"command","command":"stop"}
```

The ESP32 reports `commandResult` and periodic `controllerStatus` JSON. A Start
button is successful only when the controller reaches `RECORDING`; Stop is
complete only after it returns to a non-stopping state.

## Rate and buffering

The ESP32 queue holds 512 completed samples and transmits up to 16 records per
WebSocket frame. At the final 12-sensor, 100 Hz configuration, the raw record
rate is about 43.2 kB/s before WebSocket/TCP overhead. CAN receive and protocol
processing remain independent of the lower-priority Wi-Fi task.
