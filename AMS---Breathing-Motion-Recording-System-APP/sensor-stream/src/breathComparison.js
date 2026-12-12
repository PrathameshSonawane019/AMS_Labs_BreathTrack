import { BREATHING_BIN_MS, BREATHING_WINDOW_BINS } from "./breathingPattern";

export const COMPARISON_WINDOW_MS = BREATHING_BIN_MS * BREATHING_WINDOW_BINS;

// Each device has its own elapsed clock. Only the timestamps anchored to the
// browser are comparable. Leave a missing observation blank on its own line.
export function compareBreaths(motionPoints, spirometerPoints) {
  const bins = new Map();
  function binAt(timestamp) {
    const index = Math.floor(timestamp / BREATHING_BIN_MS);
    if (!bins.has(index)) bins.set(index, { motion: null, volumeL: null, distance: Infinity });
    return bins.get(index);
  }
  for (const point of motionPoints) {
    if (Number.isFinite(point.timestamp)) binAt(point.timestamp).motion = point.motion;
  }
  for (const point of spirometerPoints) {
    if (point.source !== "Vernier" || point.zeroState !== 2 ||
        !Number.isFinite(point.volumeL) || !Number.isFinite(point.timestamp)) continue;
    const bin = binAt(point.timestamp);
    const distance = Math.abs(point.timestamp % BREATHING_BIN_MS - BREATHING_BIN_MS / 2);
    if (distance < bin.distance) {
      bin.volumeL = point.volumeL;
      bin.distance = distance;
    }
  }
  if (!bins.size) return [];
  const last = Math.max(...bins.keys());
  const first = Math.max(Math.min(...bins.keys()), last - BREATHING_WINDOW_BINS + 1);
  const rows = [];
  for (let index = first; index <= last; index++) {
    const bin = bins.get(index);
    rows.push({
      offsetMs: (index - last) * BREATHING_BIN_MS,
      motion: bin?.motion ?? null,
      volumeL: bin?.volumeL ?? null,
    });
  }
  return rows;
}
