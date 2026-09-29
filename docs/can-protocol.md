# BreathTrack CAN application protocol v1

**Status:** normative firmware contract for protocol version 1
**Transport:** Classical CAN 2.0, 1 Mbit/s, standard 11-bit identifiers

This document supersedes section 11 of
`BreathTrack_Firmware_Architecture_Spec.md` **in full**. Earlier protocol tables
in that architecture document are historical design notes and must not be used
to implement, test, or decode protocol v1. If code, tests, or another document
disagrees with this file, stop and resolve the conflict before using hardware.

## 1. What a protocol definition means

CAN moves an identifier and up to eight data bytes. It does not inherently know
that those bytes represent acceleration, a session command, or a timestamp. This
protocol is the shared dictionary used by the ESP32 and all STM32 hubs:

- the CAN identifier says what the frame means and where it came from;
- the byte layout says how each value is encoded;
- units, axes, signedness, and rounding give values physical meaning;
- counters expose loss, duplication, and ordering errors; and
- validation and state rules make every node handle malformed or retried frames
  consistently.

Changing any of these definitions is an interface change. Update this document,
the shared codec, and its tests before either firmware uses the change.

## 2. Rules applying to every v1 frame

- Use a standard 11-bit identifier, never an extended identifier.
- Use a data frame, never an RTR/remote frame.
- Use Classical CAN, not CAN FD; BRS and other CAN-FD-only flags are invalid.
- Every application frame has DLC 8 and exactly eight data bytes.
- Multi-byte values are little-endian.
- Reserved bytes and reserved flag bits are transmitted as zero and rejected if
  nonzero on reception.
- Hub IDs are 0..3. Logical port IDs are 0..2.
- Global sensor ID is `hub_id * 3 + port_id`, giving 0..11.
- A target-specific CAN driver adapter must inspect its native receive metadata
  and reject extended, remote, CAN-FD/BRS, malformed-DLC, and short-buffer frames
  before constructing the shared `bt_can_frame_t`. The portable codec then
  validates the normalized standard identifier, DLC/length, reserved fields,
  and payload ranges. A hardware acceptance filter is not a substitute for
  either validation layer.

### 2.1 Modular ordering and rollover

For an unsigned `N`-bit sequence, let `delta = (candidate - reference) mod
2^N`. A candidate is newer only when `0 < delta < 2^(N-1)`. Delta zero is the
same sequence. Delta exactly half the range is ambiguous. A delta in the older
half is old. Ambiguous or old commands return `CONFLICT`; data receivers do not
reinterpret them as a reboot.

The maximum observation gaps are therefore:

| Value | Rate | Must be compared within |
|---|---:|---:|
| 16-bit acquisition slot | 100 Hz | 32,768 slots = 327.68 s |
| 16-bit sync sequence | 10 Hz | 32,768 beacons = 3,276.8 s |
| 32-bit local microseconds | 1 MHz | 2,147.484 s |
| 32-bit main milliseconds | 1 kHz | 24.855 days |

Normal 100 ms anchors are far inside these limits. A receiver that has been
offline longer than a half range must wait for an explicit boot/discontinuity
epoch instead of guessing across rollover. Heartbeat low-byte diagnostic
counters are modulo 256 summaries and are not lossless sequence numbers.

## 3. Identifier map

| CAN identifier | Direction | Kind |
|---:|---|---|
| `0x020` | Main to all hubs | Time synchronization |
| `0x021` | Main to all hubs | Start session |
| `0x022` | Main to all hubs | Stop session |
| `0x023` | Main to all hubs | Status request |
| `0x030 + hub_id` | Main to one hub | Configuration |
| `0x040 + hub_id` | Hub to main | Heartbeat |
| `0x050 + hub_id` | Hub to main | Time anchor |
| `0x060 + hub_id` | Hub to main | Event |
| `0x070 + hub_id` | Hub to main | Command acknowledgement |
| `0x100 + hub_id*0x20 + port_id*0x08 + type` | Hub to main | Sensor data |

Sensor types are:

| Type | Meaning | v1 state |
|---:|---|---|
| 0 | Accelerometer vector | enabled |
| 1 | Calibrated gyroscope vector | enabled |
| 2 | Calibrated magnetometer vector | enabled |
| 3 | Rotation-vector part A | reserved |
| 4 | Rotation-vector part B | reserved |
| 5 | Per-sensor status | enabled |
| 6 | Raw/debug | disabled in release |
| 7 | Reserved | reserved |

The hub sensor-ID regions deliberately contain port gaps because each port owns
an eight-ID block. Structural ID decoding rejects those gaps rather than
accepting every identifier from `0x100` to `0x177`. It may still identify types
3, 4, 6, and 7 structurally; type-specific unpackers must reject those
reserved/disabled types in v1.

## 4. Payload definitions

### 4.1 Time synchronization — `0x020`

| Bytes | Encoding | Field |
|---|---|---|
| 0..3 | `uint32` | Main monotonic time, milliseconds |
| 4..5 | `uint16` | Synchronization sequence |
| 6 | `uint8` | Protocol version; must be 1 |
| 7 | bit field | bit 0 `TIME_VALID`, bit 1 `SESSION_ACTIVE`, bit 2 `DISCONTINUITY`; bits 3..7 zero |

The ESP32 transmits a sync every 100 ms and increments the sync sequence once
per transmitted beacon. A hub atomically captures the sync receive time before
deferring any processing. `DISCONTINUITY` starts a new mapping epoch; time must
never silently step backward within an epoch.

A Start `OK` only arms a session. It does not start slot 0 and does not reset the
slot counter. After all required hubs have acknowledged Start `OK`, the ESP32
sends the next valid sync with all three flags
`TIME_VALID|SESSION_ACTIVE|DISCONTINUITY`. That received frame is the session
activation frame:

1. every armed hub accepts that same frame as the definition of acquisition
   slot 0;
2. it atomically latches the frame's sync sequence and receive timestamp;
3. it resets the session acquisition counter to zero; and
4. it enters `RECORDING` and starts the disciplined 100 Hz slot scheduler.

The activation frame's main time is the main-controller time assigned to slot
0. Let its sync sequence be `S0`. For a later periodic sync sequence `S`, with a
valid modular forward distance `k = S - S0`, that beacon corresponds to expected
slot `(10*k) mod 65536`. Thus every 100 ms sync advances the expected acquisition
timeline by exactly ten slots, even if a beacon was missed in transit. A hub
must not activate on a frame missing any of the three required activation flags,
on the wrong protocol version, or when it is not armed.

If activation main time is `T0`, every later beacon in the same epoch must carry
`main_time_ms = (T0 + 100*k) mod 2^32`. A sequence/time pair that violates that
relationship is not a trusted clock observation: the hub clears `synced`, sets
session timing degraded, and emits no trusted anchor for that beacon.

The hub uses the captured sync receive timestamps to discipline its scheduler;
it does not move already assigned sample times backward. `synced` is false when
the absolute phase error between the observed sync and the disciplined expected
slot edge exceeds 2 ms. Re-entering `synced` requires subsequent valid beacons
within tolerance according to the implementation's documented filter; this
quality transition must not create a new epoch by itself.

### 4.2 Start session — `0x021`

| Bytes | Encoding | Field |
|---|---|---|
| 0..3 | `uint32` | Session ID |
| 4..5 | `uint16` | Command sequence |
| 6 | `uint8` | Data profile; 0 = accel 100 Hz, gyro 100 Hz, mag 50 Hz |
| 7 | bit field | bit 0 allow degraded start; bits 1..7 zero |

An accepted Start moves an idle hub to `ARMED` and preserves lifetime
diagnostics. Session counters reset only on the later activation sync described
in section 4.1. A hub already armed or recording another accepted session
returns `BUSY` and reports the current session ID in ACK context.

In `IDLE`, profile 0 requires all three sensors online unless `allow degraded`
is set. If one is missing and degraded start is not allowed, return `BUSY` with
the current three-bit online mask in context bits 0..2 and zero above; do not
arm. An unsupported profile returns `UNSUPPORTED`; nonzero reserved flag bits
return `INVALID`.

### 4.3 Stop session — `0x022`

| Bytes | Encoding | Field |
|---|---|---|
| 0..3 | `uint32` | Session ID |
| 4..5 | `uint16` | Command sequence |
| 6 | `uint8` | Shutdown policy; 0 = drain queued sensor frames before ACK |
| 7 | reserved | zero |

For policy 0, a recording hub stops accepting new acquisition bundles, drains
the already queued sensor frames, enters idle, and only then sends `OK`. Stop of
the currently armed but not yet active session cancels the arm and can ACK
immediately. A different session ID returns `CONFLICT` with the current session
ID as context.

A new Stop sequence received in `IDLE` returns `CONFLICT` with context zero.
This does not change the idempotency rule: an exact duplicate of the last
accepted Stop replays its cached ACK even though the hub is now idle.

### 4.4 Status request — `0x023`

| Bytes | Encoding | Field |
|---|---|---|
| 0..1 | `uint16` | Command sequence |
| 2 | bit field | bit 0 send heartbeat, bit 1 send all sensor-status frames |
| 3..7 | reserved | zero |

The request is legal in every hub session state. The hub queues the requested
status frames and ACKs with the mask actually accepted in context bits 0..1.

### 4.5 Configuration — `0x030 + hub_id`

| Bytes | Encoding | Field |
|---|---|---|
| 0 | `uint8` | Configuration opcode |
| 1 | reserved | zero in v1 |
| 2..3 | `uint16` | Command sequence |
| 4..7 | `uint32` | Opcode-specific value |

Protocol v1 defines no mutating configuration opcode. Every opcode therefore
returns `UNSUPPORTED` with no side effect. The ACK context for `UNSUPPORTED` is
the opcode in bits 0..7 and zero in bits 8..31.

### 4.6 Heartbeat — `0x040 + hub_id`

| Byte | Field |
|---:|---|
| 0 | Firmware major version |
| 1 | Firmware minor version |
| 2 | Protocol version; must be 1 |
| 3 | Sensor-online mask in bits 0..2; bits 3..7 zero |
| 4 | Accuracy: two bits per port at bits 0..5; bits 6..7 zero |
| 5 | Aggregate UART/parser error counter low byte |
| 6 | Aggregate CAN/application-drop counter low byte |
| 7 | Flags listed below |

Heartbeat flags are:

| Bit | Name | Aggregation/lifetime |
|---:|---|---|
| 0 | synced | current hub clock state; clear when phase error exceeds 2 ms |
| 1 | recording | current state is `RECORDING` or draining its frames |
| 2 | bus-off history | sticky from boot after any bus-off |
| 3 | watchdog-reset history | sticky from boot if the reset-cause snapshot contains a watchdog reset |
| 4 | configuration valid | current state; includes boot-latched ID consistency |
| 5 | error passive | current CAN controller state |
| 6 | saturation history | sticky from boot after any fixed-point clamp |
| 7 | timing degraded | sticky for the active session after any timing-estimated sample or phase error over 2 ms; clear only at the next activation sync |

The online mask is a current snapshot. A port is online only when its required
reports are being parsed within their stale limits. Its packed accuracy is the
minimum current BNO accuracy of the three required reports; it is zero when the
port is offline, initializing, or stale. Byte 5 is the low byte of a wrapping
`uint32` sum of UART framing/overrun and SHTP parser errors over all three ports.
Byte 6 is the low byte of a wrapping `uint32` sum of CAN TX queue drops, sensor
frames discarded because CAN could not accept them, and application acquisition
bundle drops. These byte summaries never replace the full diagnostic counters.
The hub identity comes only from the CAN identifier.

For profile 0, a report becomes stale after more than three expected periods
without a new valid measurement: more than 30 ms for accelerometer/gyroscope or
more than 60 ms for magnetometer. A port's online bit clears if any required
report is stale.

### 4.7 Time anchor — `0x050 + hub_id`

| Bytes | Encoding | Field |
|---|---|---|
| 0..1 | `uint16` | Expected acquisition slot for this sync sequence |
| 2..5 | `uint32` | Exact hub-scheduler local time in microseconds of that slot edge |
| 6..7 | `uint16` | Full synchronization sequence |

An anchor is not a snapshot of an arbitrary current counter. Its counter is the
expected slot derived for its sync sequence by section 4.1, and
`local_time_us` is the exact timestamp assigned by the disciplined hub scheduler
to that slot edge. The hub uses the atomic sync RX capture to update the mapping,
then emits this internally consistent tuple. On the activation sync the anchor
is `(counter=0, activation slot-edge time, S0)`.

The local `uint32` timer wraps about every 71.6 minutes. The ESP32 unwraps
anchors under the half-range rule. A hub boot or `DISCONTINUITY` begins a new
mapping epoch; an anchor must never bridge epochs.

### 4.8 Event — `0x060 + hub_id`

| Byte | Field |
|---:|---|
| 0 | Event code |
| 1 | Logical port ID 0..2, or `0xFF` for a hub event |
| 2..3 | Related acquisition slot; zero when no session slot exists |
| 4..5 | Event-specific value |
| 6 | Severity: 0 info, 1 warning, 2 error, 3 fatal |
| 7 | bit 0 state entered, bit 1 latched/history, bit 2 data loss; bits 3..7 zero |

Code, scope, value, and normal severity are fixed as follows:

| Code | Event | Scope | Value | Severity |
|---:|---|---|---|---:|
| 1 | sensor timeout | port | consecutive stale slots, clamped to `uint16` | 1 |
| 2 | sensor software reinitialization attempted | port | lifetime attempt count low 16 bits | 1 |
| 3 | sensor recovered | port | outage duration in slots, clamped to `uint16` | 0 |
| 4 | UART/parser error threshold | port | combined port error count low 16 bits | 1 |
| 5 | CAN bus-off | hub | lifetime bus-off count low 16 bits | 2 |
| 6 | CAN recovered | hub | bus-off duration in 10 ms units, clamped to `uint16` | 0 |
| 7 | invalid configuration | hub | reason code defined below | 2 |
| 8 | watchdog-reset history | hub | exactly 1 for a watchdog-caused boot | 2 |
| 9 | hub boot/reset cause | hub | compressed reset-cause mask below | 0, or 2 when a watchdog bit is set |

Codes 1, 2, 4, 5, 7, 8, and 9 set `latched/history`; codes 1, 2, and 5 set
`data loss`, and code 4 sets it when loss is known or possible. Codes 1, 2, 4,
5, 7, 8, and 9 set `state entered`; recovery codes 3 and 6 clear it and retain
`data loss` if the outage created a gap.

RevA has no independent BNO hardware-reset conductor. Event 2 therefore means
an SH-2 command/software transport reinitialization attempt, not assertion of a
physical reset pin. Event 7 reason values are 1 live PC6/PC7 value differs from
the boot-latched ID, 2 required firmware/configuration data invalid, and 3 ID
pin sampling was unstable at boot; values 0 and 4..65535 are reserved.

For code 9, the value compresses the boot-time raw reset register without
discarding the raw value from internal diagnostics:

| Value bit | Reset cause |
|---:|---|
| 0 | power-on or power/brownout-domain reset |
| 1 | external reset pin |
| 2 | software reset |
| 3 | independent watchdog |
| 4 | window watchdog |
| 5 | low-power reset |
| 6 | option-byte loader reset |
| 7 | other or unknown raw reset bit |
| 8..15 | zero |

Multiple cause bits may be set. Receivers use code 9 as the mapping-epoch boot
boundary, not as a continuation of the prior sample counter.

### 4.9 Command acknowledgement — `0x070 + hub_id`

| Bytes | Encoding | Field |
|---|---|---|
| 0 | Command kind: `0x21`, `0x22`, `0x23`, or `0x30` |
| 1 | Result: 0 `OK`, 1 `INVALID`, 2 `BUSY`, 3 `UNSUPPORTED`, 4 `CONFLICT`, 5 `INTERNAL_ERROR` |
| 2..3 | `uint16` | Command sequence |
| 4..7 | `uint32` | Context defined below |

Each hub keeps one idempotency entry per command kind. An entry contains the
complete eight-byte request, the complete eight-byte ACK, and its sequence. For
an incoming command of that kind:

1. the same sequence and identical eight request bytes replay the cached ACK
   without repeating emissions, resets, queue drains, or any other side effect;
2. the same sequence with any different request byte returns `CONFLICT`;
3. a modularly newer sequence is evaluated once and replaces the entry; and
4. an old or exactly-half-range sequence returns `CONFLICT` and does not replace
   the entry.

An identical duplicate received while a drain or other command is still pending
joins that single pending operation and receives the same eventual ACK. It does
not start a second operation. A hub reboot starts a new command epoch and clears
all entries; the mandatory boot event tells the ESP32 not to infer idempotency
across that reboot.

Command state and ACK context are:

| Kind | Legal state / transition on `OK` | ACK context |
|---|---|---|
| Start `0x21` | `IDLE -> ARMED`; actual recording waits for activation sync | requested session ID; active-session `BUSY/CONFLICT` uses current session ID; readiness `BUSY` uses online mask |
| Stop `0x22` | `ARMED -> IDLE`, or `RECORDING -> DRAINING -> IDLE`; new Stop in `IDLE` conflicts | requested session ID; wrong-session `CONFLICT` uses current session ID; idle `CONFLICT` uses 0 |
| Status `0x23` | all states; no state change | bits 0..1 are response mask actually accepted, bits 2..31 zero |
| Config `0x30` | no v1 opcode is supported; no state change | `OK` would echo value; `UNSUPPORTED/INVALID/CONFLICT` put opcode in bits 0..7 and zero above |

For `INTERNAL_ERROR`, context is a stable implementation diagnostic code and
must not contain an address or other transient value.

### 4.10 Vector sensor frame — sensor types 0..2

| Bytes | Encoding | Field |
|---|---|---|
| 0..1 | `int16` | X |
| 2..3 | `int16` | Y |
| 4..5 | `int16` | Z |
| 6..7 | `uint16` | Hub-wide 100 Hz acquisition-slot counter |

Scaling is 1 mg/count for accelerometer, 0.01 degree/s/count for gyroscope, and
0.1 microtesla/count for magnetometer.

CAN axes are the BNO08x configured Android/device-frame X, Y, Z axes after the
documented fixed mounting transform for that physical sensor. The transform
must be a right-handed signed permutation/rotation and must be fixed in the
hardware map; firmware may not silently swap or negate axes. If the physical
mounting transform is not verified, sensor data is not release-valid.

Convert a finite physical value by dividing by the scale and rounding to the
nearest integer, with an exact half rounded away from zero. Clamp results below
`-32768` or above `32767`, set the sensor saturated status and sticky heartbeat
saturation history, and never wrap. NaN or infinity is not a numeric sample: do
not transmit it, increment the conversion/parser diagnostic, and report a gap.

Example: hub 2, port 1, gyroscope has ID `0x149`. Values X=1000, Y=-250,
Z=42, counter=513 encode as `E8 03 06 FF 2A 00 01 02`.

### 4.11 Per-sensor status — sensor type 5

| Bytes | Encoding | Field |
|---|---|---|
| 0..1 | `uint16` | Hub-wide acquisition-slot counter |
| 2 | `uint8` | Accelerometer accuracy 0..3 |
| 3 | `uint8` | Gyroscope accuracy 0..3 |
| 4 | `uint8` | Magnetometer accuracy 0..3 |
| 5 | bit field | flags listed below |
| 6 | `uint8` | Reset-attempt counter low byte |
| 7 | `uint8` | Parser-error counter low byte |

Status flags are bit 0 online, bit 1 initializing, bit 2 stale, bit 3 UART error,
bit 4 parser error, bit 5 reset attempted, bit 6 saturated, and bit 7
`TIMING_ESTIMATED`. Online/initializing/stale are current snapshots. Bits 3..7
are latched since the previous successfully queued status frame and are cleared
only after that frame is accepted by the CAN TX queue. Full counters remain
monotonic even when these indications clear.

The status frame's sample counter is the most recently completed acquisition
slot when the status snapshot is taken; it is zero before the activation sync.

## 5. Acquisition slots and BNO08x measurement time

Each hub owns one 16-bit 100 Hz acquisition-slot counter shared by all three
ports. It resets only on the activation sync. It is not reset by sensor recovery.
Every decoded report is assigned to the nearest disciplined 10 ms slot using its
measurement timestamp; an exact 5 ms tie selects the later slot. All reports in
one acquisition bundle that map to the same slot carry the same counter across
ports and types. Accel and gyro normally advance by one slot; a 50 Hz
magnetometer normally advances by two. CAN arbitration may reorder frames, so
consumers group and detect gaps by counter, never arrival order.

The hub must never substitute main-loop, parser-call, DMA-dequeue, completed-CAN,
or ESP32-receive time for the BNO measurement time.

### 5.1 BNO08x timestamp reconstruction

The [CEVA BNO08X datasheet, revision 1.17, section
1.3.5.3](https://www.ceva-ip.com/wp-content/uploads/BNO080_085-Datasheet.pdf)
defines a signed 32-bit Timebase Reference report `0xFB` in 100 us ticks and a
14-bit individual report delay formed from status bits 7..2 as the upper six
bits and the report delay byte as the lower eight bits. Given a valid
transport-reference timestamp `Tref`, reconstruct:

```text
Tmeasurement = Tref - signed_timebase_reference * 100 us
                        + report_delay * 100 us
```

This calculation belongs in each port's independent SHTP parser. Validate the
SHTP channel, complete unescaped cargo length/continuations, per-channel SHTP
sequence, report ID and minimum report length before using these fields. Keep a
Timebase Reference associated only with the cargo/bundle to which it applies.

However, the [CEVA SHTP specification, revision 1.10, sections 2.6 and
4.0](https://www.ceva-ip.com/wp-content/uploads/Sensor-Hub-Transport-Protocol.pdf)
requires the host to timestamp the separate HINT assertion to use message
timestamping. RevA exposes only UART RX and TX for each BNO085 and has no HINT
conductor. Therefore RevA cannot form the required `Tref` from the documented
interface. Unless an undocumented module signal/path is discovered and
electrically validated, every RevA BNO measurement time is necessarily a
transport-arrival estimate:

- use a documented UART transport-arrival reference, preferably hardware-captured
  at the first received flag/byte rather than parser completion;
- set sensor-status `TIMING_ESTIMATED` on every affected report interval;
- set heartbeat `timing degraded` for the session; and
- do not claim a sub-2 ms inter-sensor measurement-time guarantee.

The exact UART reference capture, latency calibration, and error bounds must be
specified and validated before implementing the sensor acquisition phase. A
separate HINT conductor is the recommended hardware ECO for a guaranteed BNO
measurement-time target. CAN synchronization can still align hub slot clocks
below 2 ms; it cannot recover measurement timing information that the two-wire
BNO transport did not provide.

## 6. Compatibility rule

Protocol v1 is fixed once hardware recording begins. A future incompatible byte
layout uses a new protocol version and must be explicitly negotiated; it must
not quietly reinterpret v1 identifiers.
