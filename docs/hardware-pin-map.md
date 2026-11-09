# BreathTrack Rev A hardware pin map

Analysis date: 2026-08-31

This file is the firmware-facing pin map derived from the active KiCad 9 schematic
and PCB files in the two supplied Rev A archives. Historical backup files are used
only where explicitly identified. It is not a manufacturing sign-off or a
substitute for continuity checks on assembled hardware.

## Evidence status

| Status | Meaning |
|---|---|
| Confirmed | Present in the active schematic/PCB net data |
| Provisional | Strong indirect or historical evidence; verify on the assembled unit before freezing firmware |
| Unresolved | The supplied files do not contain enough information |
| Contradicted | The active hardware conflicts with the firmware architecture document |

## Source identity

| Archive | SHA-256 |
|---|---|
| BNO085_Main_Controller_CAN_RevA.zip | A261559C3D23C0589885271BF912A48C2423A4FE86D6EFF8134CE91556672173 |
| BreathTrack_3Sensor_Hub_RevA.zip | 3E9A09AE1811FC3497B696AE8FED8CEBB1BB92273CA7537765A0E7E0CF49E634 |

The active top-level .kicad_sch and .kicad_pcb files were treated as authoritative,
not the timestamped backup ZIPs.

## System topology

~~~text
USB-C 5 V
   |
Main controller: ESP32 + TCAN332G + fixed 120 ohm termination
   |
   +5 V, GND, CANH, CANL
   |
Hub 0 ---- Hub 1 ---- Hub 2 ---- Hub 3
                                      |
                               JP1 closed: 120 ohm

Each hub: STM32G0B1 + TCAN332G + three UART-SHTP sensor ports
~~~

The intended harness is a straight-through daisy chain. Only the main board and
the final hub are terminated.

## Main controller

### J2 CAN and power trunk

Status: Confirmed

| J2 pin | Active PCB net | Function |
|---:|---|---|
| 1 | +5V_SYS | Trunk power |
| 2 | GND | Common ground |
| 3 | CANH | CAN high |
| 4 | CANL | CAN low |

### ESP32 carrier sockets

The active design uses generic 1x15 socket symbols. Only these active connections
are present:

| Socket | Pad | Active PCB net | Firmware meaning | Status |
|---|---:|---|---|---|
| J4 | 8 | CAN_TX | ESP32 TWAI TX candidate | Provisional |
| J4 | 9 | CAN_RX | ESP32 TWAI RX candidate | Provisional |
| J4 | 14 | GND | Ground | Confirmed |
| J4 | 15 | ESP_5V | ESP32 5 V/VIN-side supply | Confirmed |
| J3 | 14 | GND | Ground | Confirmed |
| J3 | 15 | ESP_3V3 | ESP32 3.3 V rail | Confirmed |

All other J3/J4 pads are electrically unconnected in the active carrier design.

The active files prove only J4.8 and J4.9. Historical CAD lineage provides a
strong candidate mapping:

- Active J4 pad 8 preserves PCB pad UUID
  0f2f6cdb-a6c9-41c4-9e11-12b35b998624 from the latest prototype backup,
  where that same physical pad is named D25.
- Active J4 pad 9 preserves PCB pad UUID
  809fe88e-bf4a-4920-8e66-6aeb398ae38e from the latest prototype backup,
  where that same physical pad is named D26.

Therefore the likely mapping is TWAI TX = GPIO25 and TWAI RX = GPIO26, assuming
the same 30-pin DevKit model and orientation are installed. Do not make these
release constants until one of the following confirms them:

1. exact DevKit model/pinout and insertion orientation; or
2. continuity from J4 pads 8 and 9 to the populated ESP32 module pins.

Those two pads carried historical TFT_SCK and TFT_MOSI signals in the prototype.
Any inherited TFT/display initialization on GPIO25/GPIO26 must be removed before
TWAI is enabled.

#### Complete historical header-label cross-reference

Status: Provisional; useful for continuity only

Current J3 corresponds to the prototype's labeled 3.3 V-side socket:

| J3 pad | Historical module label | Common ESP32 meaning | Active Rev A connection |
|---:|---|---|---|
| 1 | D23 | GPIO23 | NC |
| 2 | D22 | GPIO22 | NC |
| 3 | TX0 | GPIO1 / U0TXD | NC |
| 4 | RX0 | GPIO3 / U0RXD | NC |
| 5 | D21 | GPIO21 | NC |
| 6 | D19 | GPIO19 | NC |
| 7 | D18 | GPIO18 | NC |
| 8 | D5 | GPIO5 | NC |
| 9 | TX2 | GPIO17 / U2TXD | NC |
| 10 | RX2 | GPIO16 / U2RXD | NC |
| 11 | D4 | GPIO4 | NC |
| 12 | D2 | GPIO2 | NC |
| 13 | D15 | GPIO15 | NC |
| 14 | GND | Ground | GND |
| 15 | 3V3 | Module 3.3 V output | ESP_3V3 |

Current J4 corresponds to the prototype's labeled VIN-side socket:

| J4 pad | Historical module label | Common ESP32 meaning | Active Rev A connection |
|---:|---|---|---|
| 1 | EN | Enable/reset | NC |
| 2 | VP | GPIO36, input only | NC |
| 3 | VN | GPIO39, input only | NC |
| 4 | D34 | GPIO34, input only | NC |
| 5 | D35 | GPIO35, input only | NC |
| 6 | D32 | GPIO32 | NC |
| 7 | D33 | GPIO33 | NC |
| 8 | D25 | GPIO25 | CAN_TX |
| 9 | D26 | GPIO26 | CAN_RX |
| 10 | D27 | GPIO27 | NC |
| 11 | D14 | GPIO14 | NC |
| 12 | D12 | GPIO12, strapping pin | NC |
| 13 | D13 | GPIO13 | NC |
| 14 | GND | Ground | GND |
| 15 | VIN | Module 5 V input | ESP_5V |

This table documents CAD intent. It does not prove that every third-party
30-pin DevKit uses the same labels, spacing or orientation.

### Main CAN transceiver U2

Status: Confirmed

Part: TCAN332GDR, 3.3 V, SOIC-8

| U2 pin | Signal |
|---:|---|
| 1 | CAN_TX / TXD |
| 2 | GND |
| 3 | ESP_3V3 / VCC |
| 4 | CAN_RX / RXD |
| 5 | NC |
| 6 | CANL |
| 7 | CANH |
| 8 | NC |

TCAN332G has no standby, enable, silent or shutdown control pin. It is in normal
mode whenever powered. Firmware must not define a transceiver-enable GPIO.

R7 is a permanent 120 ohm resistor across CANH and CANL.

Main CAN test points:

| Test point | Net |
|---|---|
| TP3 | CAN_TX |
| TP4 | CAN_RX |
| TP5 | CANH |
| TP6 | CANL |

At GPIO/TWAI initialization, keep TX recessive/high until the controller owns the
pin; the TCAN332G also provides an internal TXD pull-up.

### USB-C and main-board power

Status: Confirmed

- J1 is a 5 V power-only USB-C sink.
- CC1 and CC2 each use 5.1 kohm to ground.
- D+/- and SBU are not routed.
- USB VBUS passes through F1, a 2 A hold / 4 A trip PTC, to +5V_SYS.
- D5, an SS14 Schottky diode, feeds ESP_5V from +5V_SYS and blocks the
  DevKit USB supply from feeding backward into the trunk.
- The main board's TLV62569 buck output is named 3V3_HUB, but it is not exported
  on J2 and does not power any remote hub. Each hub creates its own 3.3 V rail.
- Main test points TP1, TP7 and TP8 expose the local 3V3_HUB rail, ESP_5V and
  ESP_3V3 respectively.

### Main-controller items not resolved by these archives

| Item | Status | Required evidence |
|---|---|---|
| Exact installed ESP32 DevKit model and orientation | Unresolved | Board photo/model documentation |
| TWAI TX/RX module GPIOs | Provisional: likely 25/26 | Continuity or exact DevKit pinout |
| OLED interface pins | User-confirmed 2026-11-06: SSD1306 128x64, I2C 0x3C, SDA GPIO21, SCL GPIO22 | `esp32dev_three_hub_display` profile; runtime ACK/update diagnostics |
| Existing ESP32 LED/button pins | Unresolved | Actual working firmware/hardware |

The old firmware currently in this repository is a BNO055/PCA9548A program and
does not expose an OLED mapping. Its README and source also disagree about one
I2C clock pin. It is not authoritative evidence for the new carrier pin map.

## STM32 sensor hub

### MCU U2

Status: Confirmed

Part: STM32G0B1CCT6, LQFP-48

| Function | MCU pin(s) | Package pad(s) | Active net / direction |
|---|---|---:|---|
| HSE | PF0 / PF1 | 8 / 9 | OSC_IN / OSC_OUT |
| MCU reset | PF2 | 10 | NRST |
| BNO1 UART | PB6 / PB7 | 45 / 46 | USART1 TX / RX, AF0 |
| BNO2 UART | PA2 / PA3 | 13 / 14 | USART2 TX / RX, AF1 |
| BNO3 UART | PB10 / PB11 | 22 / 23 | USART3 TX / RX, AF4 |
| Hub ID bit 0 | PC6 | 30 | HUB_ID0 |
| Hub ID bit 1 | PC7 | 31 | HUB_ID1 |
| SWD | PA13 / PA14 | 35 / 36 | SWDIO / SWCLK_BOOT0 |
| FDCAN1 | PD0 / PD1 | 38 / 39 | RX / TX, AF3 |
| Status LED | PB5 | 44 | Active HIGH |

The alternate functions above are supported by the official
[STM32G0B1 datasheet](https://www.st.com/resource/en/datasheet/stm32g0b1cc.pdf).
All three USARTs support DMA through the STM32G0 DMAMUX.

### Sensor connectors J4, J5 and J6

Status: Confirmed

| Pin | J4 / BNO1 | J5 / BNO2 | J6 / BNO3 |
|---:|---|---|---|
| 1 | +3V3_HUB | +3V3_HUB | +3V3_HUB |
| 2 | GND | GND | GND |
| 3 | BNO1_CABLE_TX | BNO2_CABLE_TX | BNO3_CABLE_TX |
| 4 | BNO1_CABLE_RX | BNO2_CABLE_RX | BNO3_CABLE_RX |
| 5 | +3V3_HUB | +3V3_HUB | +3V3_HUB |

Pin 3 is driven by the STM32 and must reach the BNO085 receiver. Pin 4 returns
from the BNO085 transmitter to the STM32 receiver.

Each UART pair passes through its own USBLC6-2SC6 dual-line ESD protector
(U4/U5/U6), referenced to +3V3_HUB and ground. Check unintended back-power paths
when either side of a sensor cable is unpowered.

Important contradiction: pin 5 is not reset. It is permanently tied to 3.3 V on
all three connectors. No STM32 GPIO, load switch or separate reset net reaches
any sensor port.

Consequences for Rev A:

- Independent BNO085 hardware reset is impossible.
- Independent sensor power cycling is impossible.
- A shorted sensor can pull down the shared 3.3 V rail.
- Recovery is limited to SHTP/software reset or cycling the whole hub.
- Do not connect a sensor harness until its pin-5 destination is known and proven
  safe at a permanent 3.3 V.

The exact BNO085 breakout remains unresolved. Full UART-SHTP requires the module
to provide the correct interface straps and an external clock/crystal; the hub
connector cannot configure those signals. See the official
[BNO08X datasheet](https://www.ceva-ip.com/wp-content/uploads/BNO080_085-Datasheet.pdf).

The connector also has no BNO `H_INT_N`/HINT signal. CEVA specifies that a
separate HINT signal is required to use accurate SHTP message timestamping over
UART; RX/TX-only operation is supported, but lacks the transport time reference.
Rev A firmware must therefore mark BNO measurement timestamps as estimated and
must not infer sub-2-ms measurement alignment from CAN synchronization alone.
See the official
[Sensor Hub Transport Protocol](https://www.ceva-ip.com/wp-content/uploads/Sensor-Hub-Transport-Protocol.pdf),
section 4.0.

### Logical connector names versus physical silkscreen

Status: Confirmed from PCB coordinates; verify once on the manufactured board

The rear-silkscreen labels appear reversed for the outer two ports:

| Physical label near connector | Connector | Electrical channel | MCU peripheral |
|---|---|---|---|
| Sensor 1 | J6 | BNO3 | USART3 |
| Sensor 2 | J5 | BNO2 | USART2 |
| Sensor 3 | J4 | BNO1 | USART1 |

This is a research-data integrity risk. Firmware must not infer anatomical sensor
identity from BNO1/BNO2/BNO3 until the manufactured board is checked. Correct the
silkscreen in a hardware revision or define and label an explicit translation.

### Hub CAN transceiver U3

Status: Confirmed

Part: TCAN332GDR, 3.3 V, SOIC-8

| U3 pin | Signal |
|---:|---|
| 1 | FDCAN1_TX_MCU / TXD |
| 2 | GND |
| 3 | +3V3_HUB / VCC |
| 4 | FDCAN1_RX_MCU / RXD |
| 5 | NC |
| 6 | CANL_TRUNK |
| 7 | CANH_TRUNK |
| 8 | NC |

As on the main board, there is no transceiver mode-control GPIO.

### Hub J2/J3 trunk connectors

Status: Confirmed

J2 IN and J3 OUT are electrically identical and directly paralleled:

| Pin | Net |
|---:|---|
| 1 | +5V_TRUNK |
| 2 | GND |
| 3 | CANH_TRUNK |
| 4 | CANL_TRUNK |

IN and OUT are mechanical/topological labels only; the circuit is not directional.

### Hub termination

Status: Confirmed

R2 and JP1 form:

~~~text
CANH_TRUNK -- R2 120 ohm -- JP1 normally open -- CANL_TRUNK
~~~

JP1 is a solder jumper. Close it only on the final physical hub.

Expected power-off measurements:

| Test configuration | CANH-to-CANL resistance |
|---|---:|
| Main only | Approximately 120 ohm |
| Main plus final hub, JP1 closed | Approximately 60 ohm |
| Three total terminators | Approximately 40 ohm, incorrect |
| Four total terminators | Approximately 30 ohm, incorrect |

### Hub ID switch SW1

Status: Confirmed

| Signal | MCU pin | Pull state | Switch state |
|---|---|---|---|
| HUB_ID0 | PC6 | R3 10 kohm to GND | Open = 0, closed = 1 |
| HUB_ID1 | PC7 | R4 10 kohm to GND | Open = 0, closed = 1 |

The two bits directly support hub IDs 0 through 3. This supersedes the
architecture document's assumption that prototype IDs must initially be compiled
or written into flash. The physical bit order and ON direction are not clearly
identified on silkscreen, so record a photographed truth table during bring-up.

### Status LED

Status: Confirmed

PB5 / STATUS_LED drives R5 (2.2 kohm), then the D3 anode; D3 cathode is grounded.
The LED is active HIGH.

### SWD connector J1

Status: Confirmed

| J1 pin | Signal |
|---:|---|
| 1 | +3V3_HUB, target VREF |
| 2 | SWDIO / PA13 |
| 3 | NRST |
| 4 | SWCLK_BOOT0 / PA14 |
| 5 | GND |
| 6 | NC |

Power the hub from its 5 V connector during programming. J1 pin 1 is the
programmer's target-voltage reference, not a 5 V power input. No SWO or dedicated
debug UART is exposed.

### Hub clock and implemented timing

Status: hardware and firmware configuration confirmed; bench measurement pending

- Y1 is marked 16 MHz.
- PF0/PF1 are the HSE input/output.
- C8 and C10 are 12 pF load capacitors.
- R1 is a 0 ohm series link in the crystal-output path.
- The exact crystal MPN/load capacitance is absent.
- Firmware configures the 16 MHz HSE through PLL M=2, N=12, R=2 for a 48 MHz
  system/APB clock. A 48 MHz HSI/PLL fallback is available for diagnosis but
  clears the protocol configuration-valid indication.
- USART1/2/3 run at 3 Mbit/s, 8-N-1 from the 48 MHz peripheral clock.
- FDCAN1 runs Classical CAN at 1 Mbit/s with nominal prescaler 3, TSEG1 13,
  TSEG2 2, and SJW 2 from its 48 MHz kernel clock.
- TIM2 provides the 1 MHz local timebase used for CAN sync capture and sensor
  slot assignment.

These values build successfully and are derived consistently from the selected
clock tree. Their actual bit periods and oscillator behavior still must be
measured on produced hardware before qualification.

## Firmware constants safe to use now

The following hub constants are supported by active Rev A net data:

- BNO1 USART1: PB6 TX, PB7 RX
- BNO2 USART2: PA2 TX, PA3 RX
- BNO3 USART3: PB10 TX, PB11 RX
- FDCAN1: PD1 TX, PD0 RX
- LED: PB5, active HIGH
- Hub ID: PC6 bit 0, PC7 bit 1, active HIGH with external pulldowns
- HSE value: 16 MHz
- System/peripheral clock: 48 MHz using HSE PLL M=2, N=12, R=2
- UART rate: 3 Mbit/s, 8-N-1
- FDCAN rate: 1 Mbit/s, prescaler 3, TSEG1 13, TSEG2 2, SJW 2
- TIM2 local timer: 1 MHz
- SWD: PA13/PA14, with NRST exposed
- TCAN332 mode GPIO: none

## Constants that must not be frozen yet

- ESP32 TWAI GPIO25/GPIO26 until DevKit continuity/model verification
- ESP32 LED and ESP32 button pins (OLED wiring is confirmed above)
- Any BNO reset GPIO: Rev A has none
- Physical sensor-number mapping until the silkscreen reversal is resolved
- BNO085 interface configuration until the exact breakout and harness are known
