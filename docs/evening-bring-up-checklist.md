# BreathTrack Rev A evening bring-up checklist

This procedure moves from unpowered inspection to one hub, one sensor, one
complete hub, and finally the four-hub system. Stop at the first unexpected
electrical, clock, UART, or CAN result. Passing a software build is not evidence
that a physical pin, harness, or mounting transform is correct.

On a different computer, first follow
[`home-test-handoff.md`](home-test-handoff.md) to synchronize the exact Git
branch and reproduce the software validation.

## 1. Prepare the software before touching hardware

From the repository root:

```powershell
& .\scripts\validate-firmware.ps1
& .\scripts\package-firmware.ps1 -SkipValidation
```

Expected result: all four host suites pass and these PlatformIO environments
build:

- `hub-stm32g0:breathtrack_hub_rev_a`
- `main-esp32:esp32dev_phase1` (TWAI intentionally disabled)
- `main-esp32:esp32dev_phase1_verified_compile` (compile only)
- `main-esp32:esp32dev_rev_a_hardware` (upload guarded)

Record the Git commit and retain the generated `manifest.json` with the test
notes. Do not use an older binary after changing an axis transform or pin map.

## 2. Unpowered electrical checks

- Inspect every board and cable for solder bridges, reversed connectors, and
  damaged pins.
- Confirm no short between 5 V and ground or 3.3 V and ground.
- Confirm the hub ID switch wiring: PC6 is bit 0 and PC7 is bit 1, both with
  external pull-downs.
- Confirm only the main end and final hub terminate CAN. Measure about 60 ohms
  between CANH and CANL across the complete, unpowered network.
- Identify the exact populated ESP32 DevKit. Measure continuity from carrier J4
  pad 8 / TP3 `CAN_TX` to module GPIO25 and J4 pad 9 / TP4 `CAN_RX` to GPIO26.
- Verify the BNO085 module and five-wire harness against
  `docs/hardware-pin-map.md`. Hub connector pin 5 is permanent 3.3 V; it is not
  a BNO reset line. Do not connect an unknown breakout.

Do not continue if either ESP32 continuity measurement or the BNO harness is
ambiguous.

## 3. Flash and inspect one STM32 hub with sensors disconnected

Set the first hub ID to 0, connect ST-Link to J1, leave J4/J5/J6 disconnected,
and run:

```powershell
pio run -d hub-stm32g0 -e breathtrack_hub_rev_a -t upload
```

In the debugger inspect `g_bt_hub_status` and confirm:

- `magic == 0x42544832` (`BTH2`);
- `system_clock_hz == 48000000`;
- `hub_id_latched == 0` and `hub_id_live == 0`;
- `clock_valid == 1` and `transport_valid == 1`;
- `loop_count` continuously increases;
- `watchdog_enabled == 0` as intentionally designed for first bring-up;
- the PB5 LED fast-blinks because mounting transforms are not commissioned.

If possible, scope the HSE/derived clocks, 3 Mbit/s UART bit period, and 1 Mbit/s
CAN timing before adding sensors.

## 4. Enable and flash ESP32 CAN only after continuity passes

The hardware environment refuses upload unless the pin check is acknowledged
for that command. Replace `COMx` with the actual serial port:

```powershell
$env:BT_HARDWARE_VERIFIED = 'GPIO25_GPIO26_CONFIRMED'
pio run -d main-esp32 -e esp32dev_rev_a_hardware -t upload --upload-port COMx
Remove-Item Env:BT_HARDWARE_VERIFIED
pio device monitor -d main-esp32 -b 115200 --port COMx
```

Never set the confirmation persistently, and do not bypass the upload guard
with a raw `esptool` command. With the STM32 connected to CAN, verify reception
of hub 0 heartbeats and the boot event. `cfg=0x00` is expected until the sensor
mounting transforms have been measured; recording start is deliberately
blocked in both normal and degraded modes.

## 5. Bring up one verified BNO085, then three

Connect one known module to one verified hub port. Watch the STM32 debugger
status and ESP32 serial diagnostics. Confirm the corresponding port progresses
from initializing to online and produces stable accel/gyro/mag traffic without
increasing parser or UART error counters.

Repeat for the other two electrical ports. Logical firmware ports are:

| Port | Connector |
|---:|---|
| 0 | J4 |
| 1 | J5 |
| 2 | J6 |

Do not trust the outer rear Sensor 1/3 silkscreen until its apparent reversal
has been resolved on the produced PCB. Run one hub with all three sensors for at
least 30 minutes and record packet, parser, UART, CAN-drop, and recovery counts.

## 6. Measure and commission the mounting transforms

For each physical sensor, identify the signed sensor axes relative to the agreed
BreathTrack body frame. Each entry in `g_axis_transforms` in
`hub-stm32g0/Core/Src/main.c` must be a right-handed signed permutation. Check
the transform using known poses and rotations; do not infer it only from cable
direction or silkscreen.

After all three port transforms have been measured and reviewed:

1. update the three `g_axis_transforms` entries;
2. set `BT_HUB_MOUNTING_TRANSFORMS_VERIFIED` to `1U` in
   `hub-stm32g0/Core/Inc/hub_board.h`;
3. rerun `scripts/validate-firmware.ps1`;
4. rebuild and flash every hub with that same reviewed image.

Only then should each hub heartbeat set `configuration valid`, and the ESP32
status should reach `cfg=0x0F` when all four hubs are online.

## 7. Expand to four hubs and twelve sensors

- Set boot IDs 0, 1, 2, and 3 with PC6/PC7; power-cycle after changing a switch.
- Verify exactly one unique heartbeat per ID and twelve online sensor ports.
- Verify the final unpowered bus resistance remains about 60 ohms.
- Confirm ESP32 serial status shows `hubs=0x0F/0x0F`, `cfg=0x0F`, and
  `sensors=12/12` before starting.

At the ESP32 serial prompt run:

```text
status
start
status
stop
status
```

Confirm all hubs move IDLE -> ARMED -> RECORDING together on the common
activation sync, emit samples, then drain and ACK Stop before returning to
IDLE. Rev A samples are expected to set timing-estimated/degraded indications
because BNO HINT is not routed; that must not be reported as sub-2-ms sensor
measurement alignment.

## 8. Fault and endurance checks

- Disconnect and reconnect one sensor; the other two on that hub must continue.
- Disconnect/reconnect CAN and verify visible bus-off/recovery events.
- Retry Start and Stop commands and verify idempotent ACK behavior.
- Power-cycle one hub during a session and verify the ESP32 detects a new boot
  epoch and marks the session degraded.
- Run Wi-Fi/browser activity while watching CAN overflow and drop counters.
- Run the one-hub test for at least 30 minutes and the complete system for at
  least two hours before application integration.

Do not enable the STM32 independent watchdog until the maximum loop and
recovery times have been measured during these tests. Final prototype
qualification still requires the documented 72-hour representative-load run.

## Acceptance record

Record at minimum: commit, firmware hashes, board serial/label, hub switch IDs,
sensor-to-port mapping, measured transforms, termination resistance, supply
voltages, report rates, gaps, parser/UART errors, CAN drops, bus-off events,
resets, anchor residuals, start/stop result, test duration, and operator.
Use [`test-results/bring-up-template.md`](test-results/bring-up-template.md) and
commit the completed dated result to the repository.
