# BreathTrack home test handoff

This is the starting point on another computer. It records the repository state,
the commands to reproduce the software validation, the hardware test order, and
the evidence that must be saved. It supplements the detailed
[`evening-bring-up-checklist.md`](evening-bring-up-checklist.md); if the two
documents disagree, stop and resolve the discrepancy before powering hardware.

## Current project state

The software implementation is complete for the current pre-hardware milestone:

- shared Classical CAN protocol v1 codec;
- ESP32 controller discovery, session, synchronization, aggregation, and fault
  handling;
- STM32G0 hub clock, three UART-DMA/SHTP sensor paths, FDCAN transport, session
  state machine, diagnostics, and recovery;
- host unit tests for the codec, controller, and hub;
- a four-hub/12-sensor simulated end-to-end test;
- reproducible validation and firmware-packaging scripts.

Pull request: [#5 — Complete STM32 hub firmware and bench readiness](https://github.com/PrathameshSonawane019/AMS_Labs_BreathTrack/pull/5)

The firmware is not yet hardware-qualified. These facts intentionally remain
unverified until measured on the produced assemblies:

- ESP32 carrier CAN continuity to GPIO25 TX and GPIO26 RX;
- exact BNO085 breakout and five-wire harness compatibility;
- physical J4/J5/J6 sensor labels and all three mounting-axis transforms;
- measured 3 Mbit/s UART and 1 Mbit/s CAN timing;
- worst-case loop/recovery time needed before enabling the STM32 watchdog.

## Get exactly the tested branch

For an existing clone:

```powershell
git fetch origin
git switch codex/stm32-hub-firmware
git pull --ff-only origin codex/stm32-hub-firmware
git status --short --branch
git rev-parse HEAD
git rev-parse origin/codex/stm32-hub-firmware
```

The two full commit hashes must match and `git status` must show no local file
changes before building. If the PR has already been merged, use the updated
`main` branch instead:

```powershell
git switch main
git pull --ff-only origin main
```

For a new clone:

```powershell
git clone https://github.com/PrathameshSonawane019/AMS_Labs_BreathTrack.git
cd AMS_Labs_BreathTrack
git switch --track origin/codex/stm32-hub-firmware
```

Do not copy `.pio` build folders between computers. Rebuild from source so the
manifest and binaries describe the local checkout.

## Required bench items

- Windows PowerShell, Git, Python, and PlatformIO;
- ST-Link with the correct six-pin SWD cable and installed driver;
- USB data cable and the driver for the populated ESP32 DevKit;
- current-limited 5 V supply;
- multimeter with continuity and resistance modes;
- preferably an oscilloscope or logic analyzer capable of checking 3 Mbit/s
  UART and 1 Mbit/s CAN;
- one known BNO085 breakout/harness before attempting all twelve sensors;
- labels or a test sheet for hub IDs and physical sensor positions.

## Reproduce software validation first

From the repository root:

```powershell
& .\scripts\validate-firmware.ps1
& .\scripts\package-firmware.ps1 -SkipValidation
```

Required result:

| Check | Expected |
|---|---|
| Shared protocol tests | 2/2 pass |
| ESP32 controller tests | pass |
| STM32 hub tests | pass |
| Four-hub integration test | pass, 312 checks |
| STM32 PlatformIO build | pass |
| ESP32 safe build | pass |
| ESP32 CAN-enabled compile check | pass |
| ESP32 guarded hardware build | pass |

The generated package is under `artifacts/firmware/` and is intentionally
ignored by Git. Keep its `manifest.json` with the bench results. Do not flash a
package whose manifest reports a dirty worktree.

## Hardware test order

Follow the detailed evening checklist and do not skip forward:

1. Perform all unpowered short, harness, ESP32 continuity, and CAN-termination
   checks.
2. Power and flash one STM32 hub with all sensors disconnected; inspect
   `g_bt_hub_status` through SWD.
3. Only after GPIO25/GPIO26 continuity passes, use the guarded ESP32 hardware
   environment and verify one hub heartbeat over CAN.
4. Connect one known BNO085 to one verified port and prove stable UART-SHTP
   traffic.
5. Expand to three sensors on that hub and run at least 30 minutes.
6. Measure, document, and implement the three right-handed mounting transforms.
7. Rerun all software validation, rebuild, and flash the reviewed image.
8. Expand to four unique hub IDs and twelve sensors; verify `hubs=0x0F/0x0F`,
   `cfg=0x0F`, and `sensors=12/12`.
9. Exercise `start`, recording data, `stop`, sensor loss/recovery, CAN loss,
   hub reboot, and command retries.
10. Run the complete system for at least two hours before application
    integration. Keep watchdog enablement for a later reviewed change after
    loop and recovery timing has been measured.

## Immediate stop conditions

Remove power and investigate if any of these occur:

- a supply enters current limit, voltage collapses, or a component heats
  unexpectedly;
- measured CANH-to-CANL resistance is inconsistent with the intended two
  terminators;
- ESP32 continuity does not prove the exact GPIO25/GPIO26 mapping;
- BNO harness pin 5 is not proven safe at permanent 3.3 V;
- hub ID changes without a power cycle or duplicate IDs appear;
- UART/parser/CAN-drop counters continually increase during an otherwise idle,
  stable test;
- the controller reports configuration valid before transforms were actually
  measured and enabled;
- any data is labeled release-valid while timing-estimated or configuration
  invalid status is being ignored.

## Save the evidence and push it

Copy [`test-results/bring-up-template.md`](test-results/bring-up-template.md) to
a new dated file such as `docs/test-results/2026-10-13-rev-a-bring-up.md`. Fill
it during the test, add photographs or analyzer exports only when they contain
no credentials or private data, then run:

```powershell
git status --short
git add docs/test-results
git commit -m "docs: record Rev A hardware bring-up results"
git push
```

If the measurements require firmware changes, make those changes on the same
branch, rerun `scripts/validate-firmware.ps1`, regenerate the package, and list
the new manifest and test outcome in the result file before pushing.

## What comes after a successful bench session

The next engineering milestone is application recording integration: a
versioned full-rate binary recording/streaming format that preserves session
timestamps, counters, validity flags, gaps, and recovery events. After that come
Wi-Fi/browser fault testing, watchdog qualification, the two-hour system run,
and finally the 72-hour representative-load endurance test.
