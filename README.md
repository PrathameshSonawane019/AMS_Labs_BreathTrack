# BreathTrack

BreathTrack is a distributed breathing-motion acquisition system with one
ESP32 main controller, four STM32G0 sensor hubs, twelve BNO085 sensors, and a
shared 1 Mbit/s Classical CAN network.

The [Rev A PCB designs](hardware/rev-a/README.md) include the editable KiCad
projects and fabrication files for the main controller and three-sensor hub.

## Breathing dashboard and volume analysis

The [recording dashboard](AMS---Breathing-Motion-Recording-System-APP/README.md)
combines the active IMUs into a live breathing-motion trace. A USB-connected
Vernier spirometer adds a signed volume trace in litres on the same timeline.
The [breath comparison guide](docs/breath-comparison.md) covers setup, how to
read the graph, and how to estimate per-breath volume offline from a combined CSV.

## Firmware status

- The shared CAN protocol and tested codec are in `shared/protocol`.
- The ESP32 controller firmware is in `main-esp32`.
- The three-sensor STM32 hub firmware is in `hub-stm32g0`.
- The portable four-hub end-to-end test is in `integration_tests`.
- Hardware evidence, protocol details, and the bench checklist are in `docs`.
- Start on another computer with `docs/home-test-handoff.md`.

The firmware is buildable and host-tested, but the produced hardware still
requires the explicit commissioning gates in
`docs/evening-bring-up-checklist.md`. In particular, ESP32 CAN pins and BNO085
mounting transforms are not considered verified merely because builds pass.

## Validate everything without flashing

From the repository root:

```powershell
& .\scripts\validate-firmware.ps1
```

This runs the protocol, ESP32, STM32, and complete simulated-system test suites,
then builds the STM32 image plus safe, compile-check, and guarded ESP32 images.

## Create a firmware bundle

```powershell
& .\scripts\package-firmware.ps1
```

The generated, ignored `artifacts/firmware` bundle includes binaries, ELF files,
SHA-256 hashes, hardware warnings, and the documents needed at the bench.

## Next milestone

The next task is physical Rev A commissioning, not additional blind firmware
changes. Follow `docs/home-test-handoff.md`, then
`docs/evening-bring-up-checklist.md`: reproduce the builds, verify the unpowered
wiring and termination, bring up one hub and one sensor, commission mounting
transforms, expand to all four hubs, and record the results under
`docs/test-results/`.
