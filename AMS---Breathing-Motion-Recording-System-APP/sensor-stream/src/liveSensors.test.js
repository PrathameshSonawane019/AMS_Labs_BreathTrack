import { liveSensorIds, observeSensorSample, SENSOR_FRESHNESS_MS } from "./liveSensors";

const sample = (counter, extra = {}) => ({
  sessionId: 1, sampleCounter: counter, timestampUs: counter * 10000,
  validityFlags: 3, ...extra,
});

test("a cached first sample cannot count as a live sensor", () => {
  const presence = new Map();
  observeSensorSample(presence, "a", sample(10), 0);
  expect(liveSensorIds(presence, 0)).toEqual([]);
  observeSensorSample(presence, "a", sample(11), 50);
  expect(liveSensorIds(presence, 50)).toEqual(["a"]);
});

test("only the unplugged sensor expires, and advancing samples restore it", () => {
  const presence = new Map();
  for (const id of ["a", "b"]) {
    observeSensorSample(presence, id, sample(1), 0);
    observeSensorSample(presence, id, sample(2), 50);
  }
  observeSensorSample(presence, "b", sample(3), 1000);
  expect(liveSensorIds(presence, SENSOR_FRESHNESS_MS + 51)).toEqual(["b"]);
  observeSensorSample(presence, "a", sample(3), 2000);
  expect(liveSensorIds(presence, 2000)).not.toContain("a");
  observeSensorSample(presence, "a", sample(4), 2050);
  expect(liveSensorIds(presence, 2050)).toContain("a");
});

test("duplicate packets do not keep an unplugged sensor alive", () => {
  const presence = new Map();
  observeSensorSample(presence, "a", sample(1), 0);
  observeSensorSample(presence, "a", sample(2), 50);
  observeSensorSample(presence, "a", sample(2), 1500);
  expect(liveSensorIds(presence, 1600)).toEqual([]);
});

test("invalid and explicitly cached samples cannot confirm liveness", () => {
  const presence = new Map();
  observeSensorSample(presence, "a", sample(1), 0);
  observeSensorSample(presence, "a", sample(2, { validityFlags: 1 }), 50);
  observeSensorSample(presence, "a", sample(3, { cached: true }), 100);
  expect(liveSensorIds(presence, 100)).toEqual([]);
});

test("a new session requires its own advancing samples", () => {
  const presence = new Map();
  observeSensorSample(presence, "a", sample(1), 0);
  observeSensorSample(presence, "a", sample(2), 50);
  observeSensorSample(presence, "a", sample(0, { sessionId: 2 }), 100);
  expect(liveSensorIds(presence, 100)).toEqual([]);
  observeSensorSample(presence, "a", sample(1, { sessionId: 2 }), 150);
  expect(liveSensorIds(presence, 150)).toEqual(["a"]);
});
