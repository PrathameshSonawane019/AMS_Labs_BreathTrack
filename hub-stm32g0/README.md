# BreathTrack STM32G0 sensor hub

This directory contains the Phase-1 smoke-test firmware for the Rev A sensor hub.
It targets the STM32G0B1CCT6 with STM32Cube HAL through PlatformIO.

Phase 1 intentionally does **not** initialize FDCAN, any USART, DMA, BNO085
communication, or either watchdog. Its purpose is to prove the MCU, 16 MHz
crystal, status LED, two-bit hub selector, SWD connection, and shared CAN codec
before higher-risk peripherals are added.

## Build

From the repository root:

~~~powershell
pio run -d hub-stm32g0
~~~

PlatformIO Core is required. On the first build it resolves the pinned STM32
platform, STM32CubeG0 framework and ARM toolchain using network or package-cache
access. Building never programs the target unless an upload command is requested.

The project uses `boards/breathtrack_hub_rev_a.json` because PlatformIO does not
ship an exact Rev A board definition. The manifest records 256 KiB flash and
144 KiB RAM for the STM32G0B1CCT6 and selects the `STM32G0B1xx` product line.
Confirm the generated linker map and startup object during the first toolchain
build.

## Expected smoke-test behavior

- PB5 is configured as a low-speed push-pull output. The LED is active high.
- A healthy HSE boot toggles the LED every 500 ms: one complete blink per second.
- Failure to select HSE16 leaves HSI16 selected and toggles every 100 ms.
- PC6 is hub-ID bit 0 and PC7 is bit 1. Both are inputs with `GPIO_NOPULL`
  because the PCB already has 10 kohm pull-downs.
- The ID is latched once after GPIO initialization. A live value is also exposed
  for switch testing; changing it after boot sets a diagnostic fault bit but does
  not change the protocol identity.
- PA13 and PA14 are never configured, preserving SWDIO and SWCLK.

The fallback path is deliberate: an HSE fault should remain debuggable instead
of trapping inside clock setup.

## Debugger-visible status

Inspect the global volatile symbol `g_bt_hub_smoke_status`:

| Field | Meaning |
|---|---|
| `magic` | `0x42544831` (`BTH1`) when initialization reached the smoke test |
| `reset_flags_raw` | Raw `RCC->CSR`, captured before `HAL_Init()` and before flags are cleared |
| `hse_ready` | 1 when HSE is ready and selected as the configured 16 MHz SYSCLK source |
| `system_clock_hz` | HAL-reported SYSCLK frequency |
| `hub_id_latched` | Boot-time PC6/PC7 value, 0 through 3 |
| `hub_id_live` | Current selector value |
| `fault_flags` | HSE fallback, clock failure, codec failure, and post-boot ID-change bits |
| `heartbeat_*` | Protocol-v1 heartbeat CAN ID, DLC, and eight data bytes encoded in RAM |
| `tick_ms`, `loop_count` | Evidence that SysTick and the nonblocking main loop are alive |

The heartbeat is a preview only. No frame is transmitted in Phase 1.

## First-board bring-up boundaries

1. Power the hub through its 5 V trunk connector. ST-LINK pin 1 is target VREF;
   do not inject 5 V through the SWD header.
2. Keep PA13/PA14 dedicated to SWD. J1 has no SWO or debug UART.
3. The TCAN332 has no enable/standby GPIO. FDCAN pins PD0/PD1 remain in reset
   configuration in this phase.
4. Close JP1 only on the last hub. With the main-board termination and final-hub
   termination, the unpowered CANH-to-CANL resistance should be about 60 ohm.
5. Sensor connector pin 5 is permanent 3.3 V, not reset. Rev A cannot power-cycle
   or hardware-reset one BNO085 independently.
6. The outer physical sensor silkscreen labels appear reversed: the connector
   marked Sensor 1 is electrical BNO3/J6 and Sensor 3 is BNO1/J4. Do not assign
   anatomical meaning until this is checked on the manufactured board.
7. The sensor connectors do not carry BNO HINT. Two-wire UART timestamps are
   estimates on Rev A; Phase 2 must set the protocol timing-degraded flags and
   cannot claim sub-2-ms BNO measurement alignment without a measured bound or
   hardware ECO.

## Phase-1 acceptance checks

- Project firmware sources build for `stm32g0b1cct6` with strict warnings treated
  as errors.
- ST-LINK can halt, inspect the status symbol, reset, and resume repeatedly.
- `reset_flags_raw` changes as expected for pin reset and software reset.
- `hse_ready == 1` and configured `system_clock_hz == 16000000` on a healthy
  board; measure MCO or a timer output against an external reference to verify
  actual crystal frequency and tolerance.
- The LED rate clearly distinguishes normal and HSE-fallback operation.
- All four PC6/PC7 switch combinations produce latched IDs 0, 1, 2, and 3.
- The heartbeat preview uses CAN ID `0x040 + hub_id`, DLC 8, and protocol version 1.
