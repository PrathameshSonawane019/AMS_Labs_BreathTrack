export const SENSOR_FRESHNESS_MS = 1500;
export const CONTROLLER_FRESHNESS_MS = 3500;

// Advancing samples confirm a stream; a cached sample alone is not live data.
export function observeSensorSample(presence, deviceId, sample, nowMs) {
  if (sample.cached || !Number.isInteger(sample.sampleCounter) ||
      !Number.isFinite(sample.timestampUs) || (sample.validityFlags & 3) !== 3) {
    return;
  }
  const previous = presence.get(deviceId);
  const token = `${sample.sessionId}:${sample.sampleCounter}:${sample.timestampUs}`;
  if (previous?.token === token) return;
  const followsRecentSample = previous &&
    previous.sessionId === sample.sessionId &&
    nowMs - previous.receivedAtMs <= SENSOR_FRESHNESS_MS;
  presence.set(deviceId, {
    token,
    sessionId: sample.sessionId,
    receivedAtMs: nowMs,
    confirmed: Boolean(followsRecentSample),
  });
}

export function liveSensorIds(presence, nowMs) {
  return [...presence.entries()]
    .filter(([, sensor]) => sensor.confirmed &&
      nowMs - sensor.receivedAtMs <= SENSOR_FRESHNESS_MS)
    .map(([deviceId]) => deviceId);
}
