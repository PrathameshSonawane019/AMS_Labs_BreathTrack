# BreathTrack ESP32 main controller

This clean Phase-1 target replaces the legacy direct-I2C/BNO055 prototype. It
currently provides:

- the shared CAN v1 codec and a boot-time golden-vector self-test;
- a guarded 1 Mbit/s TWAI receive path;
- fast frame-format and known-identifier checks outside the web and recording
  paths;
- bus-off/error-passive/queue-full alert accounting and bus-off recovery; and
- debugger-visible counters in `g_bt_main_status`.

It intentionally contains no Wi-Fi credentials and does not yet start the web,
display, session, or recording layers.

## Mandatory pin verification

CAD evidence maps carrier J4 pad 8 `CAN_TX` to GPIO25 and pad 9 `CAN_RX` to
GPIO26, but the exact populated ESP32 DevKit has not been physically identified.
The default build therefore sets `BT_TWAI_PINS_VERIFIED=0` and never configures
or drives those pins.

With all power removed, verify continuity from:

1. J4 pad 8 / TP3 to the populated module's GPIO25; and
2. J4 pad 9 / TP4 to the populated module's GPIO26.

After both are proven, change the build flag to
`BT_TWAI_PINS_VERIFIED=1`. Do not guess: driving a misidentified pin can contend
with another circuit.

## Build

From this directory:

```powershell
pio run
```

The current phase is safe to build without hardware. Do not upload until the
DevKit identity, pin continuity, 60-ohm two-end termination, common ground, and
3.3 V transceiver supply have been checked.

The `esp32dev_phase1_verified_compile` environment exists only to compile-check
the guarded TWAI code. A pre-upload guard rejects attempts to upload that target.
After physical verification, promote the proven pins into a separately reviewed
hardware environment rather than removing this guard.
