# BreathTrack STM32G0 three-sensor hub

This directory contains the Rev A firmware for one STM32G0B1CCT6 sensor hub.
It reads three BNO085 modules over independent UART-SHTP links, converts their
acceleration/gyroscope/magnetometer reports to the units in
[`docs/can-protocol.md`](../docs/can-protocol.md), and publishes them on the
shared 1 Mbit/s Classical CAN bus.

The firmware implementation and host tests are complete. On 2026-11-05 the
firmware was flashed to the produced Rev A hub and all three BNO085 UART links
were observed online together with rising packet counters and zero parser/UART
errors. The remaining hardware qualification gates at the end of this file are
still mandatory.

## Implemented behavior

- STM32 system clock: 48 MHz from the 16 MHz HSE through PLL. A 48 MHz HSI/PLL
  fallback remains debuggable but clears the protocol `configuration valid`
  indication.
- FDCAN1 on PD0/PD1: standard 11-bit IDs, Classical CAN, DLC 8, 1 Mbit/s,
  automatic retransmission, command-range hardware filtering, interrupt-time
  sync timestamp capture, and delayed bus-off recovery.
- USART1 PB6/PB7, USART2 PA2/PA3, and USART3 PB10/PB11: fixed 3 Mbit/s, 8-N-1,
  circular DMA reception, overflow/error accounting, and automatic DMA restart.
- Three independent UART-SHTP parsers: RFC1662 escaping, buffer-status flow
  control, channel sequences, continuation reassembly, advertisements,
  reset-complete/SH-2-ready gating, feature readback verification, software
  reset recovery, and sequential J4/J5/J6 first-start configuration. Rev A
  startup includes a 250 ms power-settle pause followed by direct software
  resets spaced 250 ms apart; silent-port recovery can send the same reset
  without first waiting for UART buffer credit.
- BNO profile: accelerometer 100 Hz, calibrated gyroscope 100 Hz, calibrated
  magnetometer 50 Hz.
- Exact integer conversions with round-half-away-from-zero and saturation:
  acceleration to mg, gyroscope to 0.01 degree/s, and magnetometer to 0.1 uT.
- Complete protocol-v1 hub state machine: IDLE, ARMED, RECORDING, DRAINING;
  Start/Stop/Status/Config ACK semantics; command idempotency; 100 ms sync
  validation; 100 Hz acquisition-slot assignment; anchors; heartbeat; status;
  and events.
- Valid sync observations re-anchor the future slot schedule to the captured CAN
  receive edge. A phase excursion over 2 ms clears `synced`, rebases without
  emitting a trusted anchor, and requires the next in-tolerance beacon to
  re-enter `synced`.
- Bounded control/data CAN queues. Control traffic has priority, while Stop ACK
  is held until queued sensor traffic and the hardware CAN TX buffers drain.
- Boot reset-cause capture and debugger-visible runtime diagnostics.

## Build and test

From the repository root:

```powershell
pio run -d hub-stm32g0
& .\hub-stm32g0\hub_tests\run_tests.ps1
```

The PlatformIO environment pins `ststm32@19.7.0`, uses STM32CubeG0, and treats
project warnings as errors. The host suite checks fixed-point conversion,
UART-SHTP parsing and continuation assembly, the BNO configuration handshake,
protocol ACK semantics, session activation/drain, acquisition slots, and sync
sequence rollover. Neither command flashes a target.

## Runtime architecture

- `Core/Src/bno_shtp.c`: portable per-sensor UART/SHTP parser and recovery
  machine.
- `Core/Src/hub_core.c`: portable CAN application protocol and session logic.
- `Core/Src/hub_transport.c`: STM32 HAL timer, UART/DMA, and FDCAN adapter.
- `Core/Src/main.c`: initialization and nonblocking foreground integration.
- `hub_tests/`: hardware-independent tests for the parser and protocol core.

CAN receive work is bounded in the interrupt: native metadata is validated, a
TIM2 microsecond timestamp is captured, and the normalized frame is queued.
BNO DMA buffers are consumed in the foreground. There is no dynamic allocation.

## Debugger-visible status

Inspect the global volatile `g_bt_hub_status` (`magic == 0x42544832`, `BTH2`).
It exposes the raw boot reset flags, clock, latched/live hub ID, main-loop count,
hub state, configuration/transport flags, CAN counters, and per-port packet and
parser-error counters. Status version 3 temporarily adds one cold-start I2C
probe result per sensor: `0x4A/0x4B` means BNO application/I2C mode,
`0x28/0x29` means BNO bootloader/I2C mode, `0xFF` means no address acknowledged,
and `0xFE` means a line was stuck low. `watchdog_enabled` intentionally remains
zero until the complete loop and recovery paths have been timed on hardware.

PB5 is active-high. It toggles every 500 ms when configuration and transport
are valid, or every 100 ms when a validation fault is present. PA13/PA14 remain
dedicated to SWD.

## Rev A timing limitation

Rev A does not route BNO `H_INT_N`/HINT. The firmware therefore estimates each
transport reference from the first UART flag using the DMA snapshot and 3 Mbit/s
wire time. Every resulting measurement sets sensor `TIMING_ESTIMATED`, and any
recording session that accepts such a report sets heartbeat `timing degraded`.
This implementation does not claim sub-2-ms BNO measurement alignment. Adding
HINT on a future board revision is the recommended correction.

## Hardware validation gates

For a complete cross-computer test handoff and evidence template, start with
[`docs/home-test-handoff.md`](../docs/home-test-handoff.md) and then follow the
steps below.

The checked-in per-port transforms are identity placeholders and
`BT_HUB_MOUNTING_TRANSFORMS_VERIFIED` is deliberately zero. Consequently a
fresh build reports invalid configuration until all of the following are done:

1. The connected modules are Adafruit BNO085 breakouts with PS1 closed, PS0
   open/low and the onboard 32.768 kHz crystal. Preserve that configuration for
   replacements and verify the five-wire harness. Hub connector pin 5 is
   permanent 3.3 V, not reset.
2. Verify the physical labels. Electrical logical ports 0/1/2 are J4/J5/J6;
   the outer rear silkscreen labels appear reversed.
3. Measure each sensor's right-handed signed mounting transform, update
   `g_axis_transforms` in `Core/Src/main.c`, then set
   `BT_HUB_MOUNTING_TRANSFORMS_VERIFIED` to 1 in `Core/Inc/hub_board.h`.
4. Scope the 48 MHz clock-derived UART baud and CAN bit timing before attaching
   all sensors.
5. Bring up one known sensor on one port, then three on one hub, then all hubs.
6. Exercise CAN disconnect/reconnect, sensor silence, parser corruption,
   command retries, and long recordings while checking counters and events.
7. Enable and validate the independent watchdog only after worst-case loop time
   and recovery behavior have been measured.

Close JP1 only on the last hub. With main-board and final-hub termination, the
unpowered CANH-to-CANL resistance should be approximately 60 ohm.
