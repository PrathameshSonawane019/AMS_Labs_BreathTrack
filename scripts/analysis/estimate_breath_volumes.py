"""Fit and evaluate per-breath volume against a Vernier in one combined CSV."""
import argparse
from io import BytesIO
from pathlib import Path
import subprocess
from tempfile import TemporaryFile

import matplotlib
import numpy as np
import pandas as pd
from scipy import signal

matplotlib.use("Agg")
import matplotlib.pyplot as plt

AXES = ["accelX", "accelY", "accelZ"]
HERE = Path(__file__).resolve().parent


def read_recording(source):
    fields = ["dataType", "source", "ModuleID", "SensorID", "timestamp", "elapsedTime", *AXES,
              "volumeL", "zeroState", "sampleSequence", "deviceTimeUs"]
    df = pd.read_csv(source, usecols=fields)
    if df.empty or not np.isfinite(df.timestamp).all():
        raise ValueError("A combined recording with numeric timestamps is required.")
    origin = df.timestamp.min()
    df["t"] = (df.timestamp - origin) / 1000
    imu = df.loc[df.dataType.eq("sensor")].copy()
    sp = df.loc[df.dataType.eq("spirometer") & df.source.eq("Vernier")].copy()
    if imu.empty or sp.empty or imu.ModuleID.nunique() != 1:
        raise ValueError("Use a combined recording from one controller and a zeroed Vernier.")
    imu["SensorID"] = pd.to_numeric(imu.SensorID, errors="raise")
    if not np.isfinite(imu[["SensorID", "elapsedTime", *AXES]]).all().all():
        raise ValueError("The recording contains missing sensor IDs, timestamps or acceleration values.")
    if imu.SensorID.nunique() < 4:
        raise ValueError("This estimator needs at least four contributing IMUs.")
    if (imu.groupby("SensorID").elapsedTime.diff() < 0).any():
        raise ValueError("Use a single recording session with advancing IMU device time.")
    if not (sp.zeroState == 2).all() or not np.isfinite(sp.volumeL).all():
        raise ValueError("Every Vernier reference sample must have a zeroed, finite volume.")
    seq_delta = np.diff(sp.sampleSequence) % 2**32
    us_delta = np.diff(sp.deviceTimeUs) % 2**32
    if (not len(us_delta) or not np.all(seq_delta == 1) or not np.all((us_delta > 5000) & (us_delta < 15000))
            or not np.isclose(np.median(us_delta), 10000, atol=500) or (sp.t.diff() <= 0).any()):
        raise ValueError("The reference analysis expects one continuous 100 Hz Vernier stream.")
    return imu, sp, origin, 2 * df.t.max() / 3


def replay_motion(imu, origin):
    # Reuse the dashboard implementation. The CSV contains no validity flags,
    # so this replay treats finite exported accelerations as valid.
    fields = ["SensorID", "timestamp", "elapsedTime", *AXES]
    with TemporaryFile(mode="w+b") as inputs:
        imu[fields].to_csv(inputs, index=False, header=False)
        inputs.seek(0)
        run = subprocess.run(["node", str(HERE / "replay-motion.mjs")], stdin=inputs,
                             stdout=subprocess.PIPE, check=True)
    replay = pd.read_csv(BytesIO(run.stdout))
    replay["t"] = (replay.timestamp - origin) / 1000
    return replay


def volume_trace(g):
    return signal.sosfiltfilt(signal.butter(3, 1.2, fs=100, output="sos"), g.volumeL)


def reference_breaths(g):
    v = volume_trace(g)
    t = g.t.to_numpy()
    lows = signal.find_peaks(-v, prominence=.15, distance=120)[0]
    breaths = []
    for left, right in zip(lows, lows[1:]):
        base = np.linspace(v[left], v[right], right-left+1)
        above = v[left:right+1] - base
        peak = int(np.argmax(above))
        if 0 < peak < right-left:
            breaths.append({"ref_start_s": t[left], "ref_peak_s": t[left+peak],
                            "ref_end_s": t[right], "vernier_L": above[peak]})
    return pd.DataFrame(breaths, columns=["ref_start_s", "ref_peak_s", "ref_end_s", "vernier_L"])


def orientation(calibration_motion, calibration_sp):
    # The sign of combined motion is arbitrary. Establish it once using only
    # earlier data, then keep it fixed even if it matches later breaths poorly.
    v = volume_trace(calibration_sp)
    band = signal.butter(2, [.08, .8], fs=100, btype="bandpass", output="sos")
    ref = signal.sosfiltfilt(band, v)
    good = calibration_motion.dropna(subset=["motion"]).query("contributors >= 4")
    if len(good) < 30 or good.motion.std() == 0:
        raise ValueError("Too little usable IMU motion during calibration.")
    sampled_ref = np.interp(good.t, calibration_sp.t, ref)
    r = np.corrcoef(good.motion, sampled_ref)[0, 1]
    if not np.isfinite(r):
        raise ValueError("Cannot establish IMU polarity from the calibration data.")
    return 1 if r >= 0 else -1


def raw_amplitude(raw, start, end):
    # Keep acceleration in m/s². Per-axis robust ranges are invariant to a
    # change of axis sign. Their vector norm summarises motion at one site.
    bins = np.arange(int(np.ceil(start * 10 - .5)), int(np.floor(end * 10 - .5)) + 1)
    excursions = []
    for series in raw.values():
        values = series.reindex(bins).dropna().to_numpy()
        if len(values) >= .9 * len(bins) and len(values):
            low, high = np.quantile(values, [.05, .95], axis=0)
            excursions.append(np.linalg.norm(high - low))
    return (np.median(excursions) if len(excursions) >= 4 else np.nan), len(excursions)


def detect_motion_breaths(g, polarity, raw):
    t = g.t.to_numpy()
    y = (g.motion.where(g.contributors >= 4) * polarity).to_numpy(copy=True)
    # Bridge only fully bounded gaps of at most two chart bins (0.2 s).
    good = np.flatnonzero(np.isfinite(y))
    for a, b in zip(good, good[1:]):
        if 1 < b-a <= 3 and t[b] - t[a] <= .301:
            y[a:b+1] = np.linspace(y[a], y[b], b-a+1)
    finite = np.flatnonzero(np.isfinite(y))
    breaths = []
    breaks = (np.diff(finite) > 1) | (np.diff(t[finite]) > .101)
    for part in np.split(finite, np.flatnonzero(breaks) + 1):
        if len(part) < 20:
            continue
        smooth = np.convolve(np.pad(y[part], 1, mode="edge"), [.25, .5, .25], mode="valid")
        lows = signal.find_peaks(-smooth, prominence=.55, distance=16)[0]
        for a, b in zip(lows, lows[1:]):
            k = a + int(np.argmax(smooth[a:b+1]))
            start, peak, end = t[part[[a, k, b]]]
            if not (1.8 <= end-start <= 12 and smooth[k]-max(smooth[a], smooth[b]) >= .55):
                continue
            amplitude = smooth[k] - np.interp(peak, [start, end], smooth[[a, b]])
            raw_value, n = raw_amplitude(raw, start, end)
            breaths.append({"imu_start_s": start, "imu_peak_s": peak, "imu_end_s": end,
                            "chart_amplitude": amplitude, "raw_motion_m_s2": raw_value, "imus_used": n})
    return pd.DataFrame(breaths, columns=["imu_start_s", "imu_peak_s", "imu_end_s", "chart_amplitude",
                                         "raw_motion_m_s2", "imus_used"])


def pair_breaths(motion, reference):
    # Timing is used solely to assign labels / score predictions. No time shift
    # is optimised. A cycle must overlap and the peak must be within 1.25 s.
    candidates = []
    for i, a in motion.iterrows():
        for j, b in reference.iterrows():
            dt = abs(a.imu_peak_s - b.ref_peak_s)
            overlap = min(a.imu_end_s, b.ref_end_s) - max(a.imu_start_s, b.ref_start_s)
            span = max(a.imu_end_s, b.ref_end_s) - min(a.imu_start_s, b.ref_start_s)
            if dt <= 1.25 and overlap >= .4 * span:
                candidates.append((dt, i, j))
    pairs, used_m, used_v = [], set(), set()
    for _, i, j in sorted(candidates):
        if i not in used_m and j not in used_v:
            pairs.append({"imu_id": i, "ref_id": j})
            used_m.add(i)
            used_v.add(j)
    assignments = pd.DataFrame(pairs, columns=["imu_id", "ref_id"])
    return (motion.rename_axis("imu_id").reset_index().merge(assignments, how="left", on="imu_id")
            .merge(reference.rename_axis("ref_id").reset_index(), how="outer", on="ref_id"))


def analyze(source, output):
    imu, sp, origin, split = read_recording(source)
    if len(sp.loc[sp.t < split]) < 100:
        raise ValueError("Too few reference samples in the calibration period.")
    replay = replay_motion(imu, origin)
    imu["bin"] = np.floor(imu.t * 10).astype(int)
    raw = {sid: g.groupby("bin")[AXES].mean() for sid, g in imu.groupby("SensorID")}
    train_motion = replay.loc[replay.t < split]
    polarity = orientation(train_motion, sp.loc[sp.t < split])
    parts = []
    for name, motion_block, sp_block in [
        ("calibration", train_motion, sp.loc[sp.t < split]),
        ("held-out", replay.loc[replay.t >= split], sp.loc[sp.t >= split]),
    ]:
        if len(sp_block) < 100:
            raise ValueError(f"Too few spirometer samples in the {name} period.")
        result = pair_breaths(detect_motion_breaths(motion_block, polarity, raw), reference_breaths(sp_block))
        result["block"] = name
        parts.append(result)
    rows = pd.concat(parts, ignore_index=True)
    rows["time_s"] = rows.imu_peak_s.fillna(rows.ref_peak_s)
    rows = rows.sort_values("time_s").reset_index(drop=True)
    rows["status"] = np.select(
        [rows.imu_id.isna(), rows.ref_id.isna(), rows.raw_motion_m_s2.isna()],
        ["reference only", "IMU only", "incomplete raw motion"], default="paired")
    train = rows[(rows.block == "calibration") & (rows.status == "paired")]
    test_mask = (rows.block == "held-out") & (rows.status == "paired")
    if len(train) < 3 or train[["chart_amplitude", "raw_motion_m_s2"]].nunique().min() < 2:
        raise ValueError("Calibration needs at least three matched breaths with varying motion.")
    if not test_mask.any():
        raise ValueError("No complete IMU and Vernier breaths matched in the held-out period.")
    median = train.vernier_L.median()
    rows["constant_L"] = median
    models = [("chart_amplitude", "chart_estimate_L"), ("raw_motion_m_s2", "raw_estimate_L")]
    for feature, estimate in models:
        slope, intercept = np.polyfit(train[feature], train.vernier_L, 1)
        rows[estimate] = intercept + slope * rows[feature]
        print(estimate, "intercept", intercept, "slope", slope)

    test = rows[test_mask].copy()
    print("split", split, "polarity", polarity, "training median", median)
    print(rows.groupby(["block", "status"]).size().to_string())
    for model in ["constant_L", "chart_estimate_L", "raw_estimate_L"]:
        err = test[model] - test.vernier_L
        print(model, "MAE", err.abs().mean(), "RMSE", np.sqrt((err**2).mean()), "bias", err.mean(),
              "range", test[model].min(), test[model].max())
    print("test reference range", test.vernier_L.min(), test.vernier_L.max())
    print(test[["imu_peak_s", "chart_estimate_L", "raw_estimate_L", "vernier_L"]].round(3).to_string(index=False))
    rows["chart_error_L"] = rows.chart_estimate_L - rows.vernier_L
    rows["raw_error_L"] = rows.raw_estimate_L - rows.vernier_L
    output.mkdir(parents=True, exist_ok=True)
    rows.drop(columns=["imu_id", "ref_id", "time_s"]).to_csv(output / "imu-volume-per-breath.csv", index=False, float_format="%.5f")

    fig, ax = plt.subplots(figsize=(9.4, 4.5), layout="constrained")
    ax.scatter(test.imu_peak_s, test.vernier_L, marker="o", s=58, color="#193953", label="Vernier reference")
    ax.scatter(test.imu_peak_s, test.chart_estimate_L, marker="^", s=54, color="#a34a24", label="From teal curve height")
    ax.scatter(test.imu_peak_s, test.raw_estimate_L, marker="D", s=36, color="#137566", label="From raw IMU motion")
    ax.axhline(median, color="#777", ls="--", lw=1.2, label="Calibration median")
    ax.set(title=f"Breath volume in the held-out portion of the recording ({len(test)} matched breaths)",
           xlabel="IMU breath peak (seconds from recording start)", ylabel="Volume per breath (L)")
    ax.grid(axis="y", alpha=.2)
    ax.spines[["top", "right"]].set_visible(False)
    ax.legend(loc="upper center", bbox_to_anchor=(.5, -.18), ncol=2, frameon=False)
    fig.savefig(output / "imu-volume-held-out.png", dpi=170)
    plt.close(fig)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recording", type=Path, help="Combined sensor and Vernier CSV from the dashboard")
    parser.add_argument("--output-dir", type=Path, help="Directory for the per-breath CSV and plot")
    args = parser.parse_args()
    output_dir = args.output_dir or HERE.parents[1] / "artifacts" / "analysis" / args.recording.stem
    try:
        analyze(args.recording, output_dir)
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Analysis failed: {error}\n")
    print(f"Results written to {output_dir}")
