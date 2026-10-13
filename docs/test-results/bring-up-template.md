# BreathTrack Rev A bring-up result

## Identification

| Field | Value |
|---|---|
| Date/time and timezone | |
| Operator | |
| Git commit (`git rev-parse HEAD`) | |
| Firmware package/manifest | |
| ESP32 DevKit model and orientation | |
| STM32 hub board revision/labels | |
| BNO085 module/harness model | |
| Test equipment | |

## Unpowered checks

| Check | Measured result | Pass/Fail |
|---|---|---|
| 5 V to GND resistance/no short | | |
| 3.3 V to GND resistance/no short | | |
| CANH-to-CANL resistance | | |
| Active terminator locations | | |
| J4.8/TP3 to ESP32 GPIO25 continuity | | |
| J4.9/TP4 to ESP32 GPIO26 continuity | | |
| BNO harness pins 1–5 verified | | |

## Hub identity and electrical results

| Hub label | PC7/PC6 | Reported ID | 3.3 V rail | Clock/UART/CAN measurement | Pass/Fail |
|---|---|---:|---:|---|---|
| | | | | | |
| | | | | | |
| | | | | | |
| | | | | | |

## Physical sensor mapping and transforms

Logical electrical ports are port 0 = J4, port 1 = J5, and port 2 = J6.

| Hub | Port/connector | Physical label/location | Transform axis order | Signs | Verified pose/rotation |
|---:|---|---|---|---|---|
| | | | | | |

Describe the agreed BreathTrack body-frame axes:

```text
X =
Y =
Z =
```

## Firmware observations

| Observation | Expected | Actual | Pass/Fail |
|---|---|---|---|
| STM32 `magic` | `0x42544832` | | |
| STM32 system clock | 48,000,000 Hz | | |
| STM32 clock/transport valid | 1 / 1 | | |
| ESP32 hubs online | `0x0F/0x0F` | | |
| ESP32 configurations valid | `cfg=0x0F` after transform commissioning | | |
| ESP32 sensors online | `12/12` | | |
| Start/activation | all hubs recording together | | |
| Stop/drain | all hubs idle only after ACK | | |
| Rev A timing indication | estimated/degraded visible | | |

## Rates and diagnostic counters

| Scope | Duration | Accel rate | Gyro rate | Mag rate | Gaps | UART/parser errors | CAN drops/bus-off | Resets/recoveries |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| | | | | | | | | |

Maximum/minimum anchor residual and observed drift:

```text

```

## Fault tests

| Test | Expected behavior | Actual behavior | Pass/Fail |
|---|---|---|---|
| Disconnect/reconnect one sensor | other ports continue; loss/recovery visible | | |
| Disconnect/reconnect CAN | bus-off/recovery visible | | |
| Retry Start/Stop | idempotent ACK behavior | | |
| Reboot one hub during recording | new epoch and degraded session | | |
| Wi-Fi/browser load | no CAN RX overflow | | |

## Outcome

- Overall result:
- Blocking defects:
- Firmware/document changes required:
- Next test and owner:
- Links to photographs, scope traces, CAN logs, or external raw captures:
