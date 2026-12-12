// Preview only. Device time groups the sensors even when Wi-Fi delivers bursts.
const STEP_MS = 100;
const WINDOW = 300;       // 30 seconds of chart history
const FIT_WINDOW = 120;   // Learn a direction from the last 12 seconds
const MIN_OVERLAP = 30;   // Three seconds of paired observations
const REORDER_BINS = 2;
const MIN_SD = 0.02;      // m/s²; avoid normalising nearly constant channels
export { STEP_MS as BREATHING_BIN_MS, WINDOW as BREATHING_WINDOW_BINS };

function median(values) {
  values.sort((a, b) => a - b);
  const middle = Math.floor(values.length / 2);
  return (values[middle] + values[Math.floor((values.length - 1) / 2)]) / 2;
}

function correlation(a, b) {
  let n = 0, sx = 0, sy = 0, xx = 0, yy = 0, xy = 0;
  for (let i = 0; i < a.length; i++) {
    const x = a[i], y = b[i];
    if (x == null || y == null) continue;
    n++;
    sx += x; sy += y;
    xx += x * x; yy += y * y; xy += x * y;
  }
  if (n < MIN_OVERLAP) return 0;
  const scale = Math.sqrt(Math.max(0, n * xx - sx * sx) * Math.max(0, n * yy - sy * sy));
  return scale > 0 ? (n * xy - sx * sy) / scale : 0;
}

function fitSensors(frames) {
  const ids = new Set(frames.flatMap(frame => [...frame.signals.keys()]));
  const candidates = [];
  for (const id of ids) {
    const vectors = frames.map(frame => frame.signals.get(id));
    const valid = vectors.filter(Boolean);
    if (valid.length < MIN_OVERLAP) continue;
    let best = null;
    for (let axis = 0; axis < 3; axis++) {
      const mean = valid.reduce((sum, v) => sum + v[axis], 0) / valid.length;
      const sd = Math.sqrt(valid.reduce((sum, v) => sum + (v[axis] - mean) ** 2, 0) / valid.length);
      if (sd >= MIN_SD && (!best || sd > best.sd)) best = { id, axis, sd };
    }
    if (best) candidates.push({ ...best, trace: vectors.map(v => v?.[best.axis]) });
  }
  if (!candidates.length) return new Map();

  // Use the sensor that agrees with the most motion across the group as the
  // direction reference. Mirrored mounting changes polarity, not agreement.
  const agreement = candidates.map(a => candidates.map(b => correlation(a.trace, b.trace)));
  const scores = agreement.map(row => row.reduce((total, r) => total + Math.abs(r), 0));
  const ref = scores.indexOf(Math.max(...scores));
  const previous = frames.map(frame => frame.motion);
  const polarity = correlation(candidates[ref].trace, previous) < 0 ? -1 : 1;
  const fit = new Map();
  candidates.forEach(({ id, axis, sd }, i) => {
    const r = agreement[ref][i];
    if (r !== 0) fit.set(id, { axis, gain: polarity * Math.sign(r) / sd });
  });
  return fit;
}

export class BreathingPattern {
  constructor() {
    this.session = undefined;
    this.pending = new Map();
    this.filters = new Map();
    this.fit = new Map();
    this.history = [];
    this.newest = null;
    this.next = null;
    this.points = null;
  }

  add(id, entry) {
    if (!Number.isFinite(entry.elapsedTime) || entry.elapsedTime < 0) return;
    if (this.next === null || this.session !== entry.SessionID) {
      this.session = entry.SessionID;
      this.epoch = entry.timestamp - entry.elapsedTime;
      this.pending.clear();
      this.filters.clear();
      this.fit.clear();
      this.history = [];
      this.newest = this.next = null;
      this.points = null;
    }
    const index = Math.floor(entry.elapsedTime / STEP_MS);
    if (this.next === null) this.next = index;
    if (index < this.next) return;
    if (this.newest === null || index > this.newest) {
      this.newest = index;
      // Bound the work when a laptop sleeps or a controller stream pauses.
      if (this.next < index - WINDOW) {
        this.next = index - WINDOW;
        this.history = [];
        this.filters.clear();
        this.fit.clear();
        this.pending.clear();
      }
      while (this.next < index - REORDER_BINS) this.finish(this.next++);
    }
    const axes = [entry.accelX, entry.accelY, entry.accelZ];
    if (!(entry.ValidityFlags & 1) || !axes.every(Number.isFinite)) return;
    if (!this.pending.has(index)) this.pending.set(index, new Map());
    const bin = this.pending.get(index);
    if (!bin.has(id)) bin.set(id, [0, 0, 0, 0]);
    const sum = bin.get(id);
    for (let axis = 0; axis < 3; axis++) sum[axis] += axes[axis];
    sum[3]++;
  }

  finish(index) {
    const signals = new Map();
    for (const [id, sum] of this.pending.get(index) || []) {
      const mean = sum.slice(0, 3).map(value => value / sum[3]);
      let filter = this.filters.get(id);
      if (!filter || index - filter.index > 5) {
        filter = { index, slow: [...mean], fast: [...mean] };
        this.filters.set(id, filter);
      }
      const dt = (index - filter.index) * STEP_MS / 1000;
      // Smooth jitter (~0.8 Hz low-pass) and remove gravity/posture baseline.
      const fast = 1 - Math.exp(-dt / 0.2), slow = 1 - Math.exp(-dt / 2.5);
      signals.set(id, mean.map((value, axis) => {
        filter.fast[axis] += fast * (value - filter.fast[axis]);
        filter.slow[axis] += slow * (value - filter.slow[axis]);
        return filter.fast[axis] - filter.slow[axis];
      }));
      filter.index = index;
    }
    this.pending.delete(index);
    const frame = { elapsedTime: index * STEP_MS, signals, motion: null, contributors: 0 };
    this.history.push(frame);
    if (this.history.length > WINDOW) this.history.shift();
    if (index % 10 === 0 && signals.size) this.fit = fitSensors(this.history.slice(-FIT_WINDOW));
    const values = [];
    for (const [id, vector] of signals) {
      const direction = this.fit.get(id);
      if (direction) values.push(vector[direction.axis] * direction.gain);
    }
    if (values.length) {
      frame.motion = median(values);
      frame.contributors = values.length;
    }
    this.points = null;
  }

  snapshot() {
    if (!this.points) {
      this.points = this.history.map(({ elapsedTime, motion, contributors }) => ({
        elapsedTime, motion, contributors,
        // The acceleration used for this point spans the entire device-time bin.
        timestamp: this.epoch + elapsedTime + STEP_MS / 2,
      }));
    }
    return this.points;
  }
}
