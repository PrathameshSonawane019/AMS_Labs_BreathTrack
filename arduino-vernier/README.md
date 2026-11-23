# Vernier spirometer on a SparkFun RedBoard

The sketch targets the SparkFun RedBoard through the Arduino Uno profile
(`arduino:avr:uno`). Plug the Vernier sensor into the SparkFun shield's Analog 2
socket. A2 carries its 0–5 V signal. D10 high and D11 low select Analog 2 for the
shield's identification lines. See the [SparkFun shield pinout](https://learn.sparkfun.com/tutorials/vernier-shield-hookup-guide/vernier-shield-pin-out-and-configuration).

Upload `VernierSpirometer/VernierSpirometer.ino`, close any serial monitor, and
open the [local BreathTrack dashboard](http://localhost:3000/main). Choose
**Connect optional spirometer** and select the RedBoard USB port. The raw A2
voltage appears before calibration. With the flow head stationary and no air
flowing, choose **Zero flow**. After a successful zero, the dashboard displays
airflow in L/s and signed integrated volume in liters. **Reset volume** starts
the volume integral at zero. **Download spirometer CSV** works without an ESP32
session and retains all calibrated rows received during the USB connection.

The board sends newline-terminated `SPR` rows at 100 Hz and 115200 baud. Each
row contains the sequence, device time in microseconds, ADC voltage, signed
flow, signed volume and zero state. Commands `z` and `r` zero the flow and
reset volume, respectively. The optional diagnostic command `d` reports the
selected ADC with and without its weak pull-up, followed by the other flow ADC
and A1, A3, A4 and A5. To isolate Analog 1, build with
`--build-property compiler.cpp.extra_flags=-DVERNIER_ANALOG_PORT=1` and use A0.

`ShieldDiagnostics/ShieldDiagnostics.ino` is a separate troubleshooting sketch
for the same Uno profile. Unplug all sensors before uploading it and read its
`SHIELD` rows at 115200 baud. It reports raw ADC counts (0–1023) for the MCU's
internal bandgap and ground, the D12 button, both ports' Vres/ID lines, and A0/A2.
The shield LED blinks once per second and the button reads 0 while pressed.
With empty ports, the Vres/ID lines should return near 1023 after the sketch
briefly pulls them low; floating A0/A2 readings do not establish sensor health.
Restore `VernierSpirometer/VernierSpirometer.ino` afterward to resume flow and
volume acquisition.

The initial conversion assumes a nominal 5 V ADC reference and the SPR-BTA
factory slope of 7.8 (L/s)/V. The no-flow calibration replaces the nominal
offset, and the board integrates using device time. Verify the volume scale
with a known syringe volume before comparing it with BreathTrack. Use the
recorded device timing and a shared event to align the two signals. See the
[Vernier calibration procedure](https://www.vernier.com/til/3353).
