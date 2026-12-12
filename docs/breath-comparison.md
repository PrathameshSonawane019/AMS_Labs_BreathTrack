# Comparing IMU motion and spirometer volume

## Live recording

1. Start the [web application](../AMS---Breathing-Motion-Recording-System-APP/README.md) and open the [recording dashboard](http://localhost:3000/main).
2. To include a volume reference, connect the [Vernier RedBoard](../arduino-vernier/README.md) over USB. In desktop Chrome or Edge, choose **Connect optional spirometer**. Keep the flow head still with no airflow, click **Zero flow**, and wait for **Zeroed**.
3. Click **Start sensor stream**. Breathe naturally while the combined motion trace learns a direction from several seconds of data. The header shows how many IMUs contribute to the latest point.
4. Read the most recent 30 seconds in **Combined IMU breathing pattern**. The solid teal line shows relative motion on the left axis. The dashed orange line shows Vernier signed volume in litres on the right. Hover at a time point to inspect both values. Gaps show where a stream has no observation in a display bin.
5. Click **Stop** and allow the controller queue to drain. The combined CSV contains the received full-rate IMU and spirometer samples. The same dashboard also supports IMU-only recording.

### Reading the two lines

Every 100 ms the dashboard averages the three acceleration axes of each IMU.
Each axis starts with its first bin as its baseline. A fast average (0.2 s time
constant) minus a slower baseline (2.5 s) captures motion around the resting
posture. Each second, the dashboard uses up to 12 seconds of history to select
each sensor's most variable axis and scale it by its standard deviation. It
aligns signs across sensors and plots the median of the available contributions.
Replacing a sensor or shifting posture can change the shape or direction of the trace.

Use peak spacing to compare the breathing rhythm. Use the right axis to read
spirometer litres. Each stream has its own device clock and a browser time
anchor, so small horizontal offsets can include transport delay. The IMU
direction depends on mounting. The spirometer integrates airflow, so the signed
volume baseline can drift over a recording. For a single breath, measure its
excursion above the surrounding troughs. [Vernier guidance on volume drift](https://www.vernier.com/til/3505)

## Estimate volume from a saved recording

The offline analysis accepts one dashboard **combined CSV** from a single
controller session, with at least four contributing IMUs and a continuous,
zeroed Vernier reference near 100 Hz. It uses Python with NumPy, pandas, SciPy
and Matplotlib, and Node.js 22.12 or later on the path to replay the same
motion calculation as the dashboard.

Run these commands from the repository root in an environment with Python and Node.js:

```powershell
python -m pip install numpy pandas scipy matplotlib
python scripts/analysis/estimate_breath_volumes.py "path/to/recording.csv"
```

By default, the script writes `imu-volume-per-breath.csv` and
`imu-volume-held-out.png` under `artifacts/analysis/<recording-name>/`. Pass
`--output-dir` to choose another folder. The CSV lists times, motion features,
Vernier reference litres, model estimates, signed errors (estimate minus
reference), and unmatched breaths. The console reports the fitted coefficients,
coverage counts and errors. The live graph displays the measured Vernier litres;
the IMU estimates in litres are produced by this offline script.

### What the calibration learns

- The first two thirds of the recording by elapsed time supply calibration breaths. The last third supplies the held-out breaths. The calibration portion establishes the polarity of the IMU waveform.
- The IMU waveform marks complete trough-to-trough cycles. The detector requires at least four contributors and bridges at most two missing 100 ms bins. Reference cycles are detected independently in the smoothed Vernier volume. Each reference value is the maximum rise above a straight line between the two adjacent troughs.
- To pair cycles, their peaks must fall within 1.25 s and their common interval must cover at least 40% of their total time span. Each cycle can match only once. Unmatched reference breaths count toward detection coverage.
- Two separate linear fits estimate reference litres from either the scaled chart height or the underlying acceleration excursion. For the latter, each axis contributes its 95th minus 5th percentile over one breath. The script combines the three axis ranges by their Euclidean norm and takes the median across sensors with at least 90% bin coverage. The constant comparison always predicts the calibration median.

### Supine recording check

In one supine recording, eight IMUs contributed and 18 matched breaths formed
the calibration set. In the later portion, 12 of 16 complete reference breaths
matched the IMU detector (75% coverage).

| Estimate | Mean absolute difference from the Vernier on the 12 matched breaths |
|---|---:|
| Calibration median for every breath | 127 mL |
| Combined chart height | 114 mL |
| Underlying acceleration excursion | 77 mL |

These are within-session results. They establish agreement with this Vernier
recording only for matched breaths. A new recording with the original
coefficients held fixed would test repeatability. Testing new participants
with their data excluded from fitting would evaluate performance on unseen
people. A known-volume syringe provides an independent check of the Vernier
scale. [Vernier calibration procedure](https://www.vernier.com/til/3353)
