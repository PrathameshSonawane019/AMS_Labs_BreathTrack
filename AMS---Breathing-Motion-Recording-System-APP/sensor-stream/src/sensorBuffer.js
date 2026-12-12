import { BreathingPattern } from "./breathingPattern";

// Receiving and retaining samples is independent of React/chart refreshes.
export const SENSOR_UI_UPDATE_MS = 100;
const CHART_SAMPLE_INTERVAL_MS = 50;

export function sensorSamples(message) {
  if (message.type === "sensorSample") return [message];
  if (message.type !== "sensorBatch" || !Array.isArray(message.samples)) return [];
  return message.samples.filter(sample => sample && typeof sample === "object")
    .map(sample => ({
      ...sample,
      moduleId: sample.moduleId ?? message.moduleId,
      mac: sample.mac ?? message.mac,
      sessionId: sample.sessionId ?? message.sessionId,
      cached: Boolean(message.cached || sample.cached),
    }));
}

export class SensorBuffer {
  constructor(maxChartPoints = 100) {
    this.maxChartPoints = maxChartPoints;
    this.breathing = new BreathingPattern();
    this.samples = {};
    this.charts = {};
    this.latest = {};
    this.minuteCounts = {};
    this.lastTokens = {};
    this.total = 0;
    this.dirty = false;
  }

  add(deviceId, entry, cached = false) {
    if (cached) {
      if (!this.latest[deviceId]) {
        this.latest[deviceId] = entry;
        this.charts[deviceId] = [entry];
        this.dirty = true;
      }
      return false;
    }
    const token = `${entry.SessionID}:${entry.SampleCounter}:${entry.SensorTimestampUs}`;
    if (this.lastTokens[deviceId] === token) return false;
    this.lastTokens[deviceId] = token;
    this.breathing.add(deviceId, entry);
    (this.samples[deviceId] ||= []).push(entry);
    this.total += 1;
    this.latest[deviceId] = entry;
    const minute = Math.floor(entry.elapsedTime / 60000);
    let counts = this.minuteCounts[deviceId];
    if (!counts || counts.sessionId !== entry.SessionID) {
      counts = { sessionId: entry.SessionID, minute, current: 0, previous: 0 };
      this.minuteCounts[deviceId] = counts;
    } else if (counts.minute !== minute) {
      counts.previous = counts.minute === minute - 1 ? counts.current : 0;
      counts.minute = minute;
      counts.current = 0;
    }
    counts.current += 1;
    const chart = this.charts[deviceId] ||= [];
    const last = chart[chart.length - 1];
    if (!last || last.SessionID !== entry.SessionID ||
        entry.elapsedTime - last.elapsedTime >= CHART_SAMPLE_INTERVAL_MS) {
      chart.push(entry);
      if (chart.length > this.maxChartPoints) chart.shift();
    }
    this.dirty = true;
    return true;
  }

  snapshot() {
    if (!this.dirty) return null;
    this.dirty = false;
    return {
      charts: Object.fromEntries(Object.entries(this.charts).map(([id, rows]) => [id, [...rows]])),
      breathing: this.breathing.snapshot(),
      thisMinute: Object.fromEntries(Object.entries(this.minuteCounts).map(([id, counts]) => [id, counts.current])),
      lastMinute: Object.fromEntries(Object.entries(this.minuteCounts).map(([id, counts]) => [id, counts.previous])),
      total: this.total,
    };
  }
}
