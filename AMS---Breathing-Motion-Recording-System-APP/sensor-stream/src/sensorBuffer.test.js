import { SensorBuffer, sensorSamples } from "./sensorBuffer";

const entry = counter => ({ SessionID: 1, SampleCounter: counter,
  SensorTimestampUs: counter * 10000, elapsedTime: counter * 10, accelX: 0 });

test("retains all 6000 samples in a minute while bounding chart data", () => {
  const buffer = new SensorBuffer();
  for (let i = 0; i < 6000; i++) buffer.add("a", entry(i));
  const snapshot = buffer.snapshot();
  expect(buffer.samples.a).toHaveLength(6000);
  expect(snapshot.total).toBe(6000);
  expect(snapshot.thisMinute.a).toBe(6000);
  expect(snapshot.charts.a).toHaveLength(100);
  buffer.add("a", entry(6000));
  expect(buffer.snapshot().lastMinute.a).toBe(6000);
});

test("cached and duplicate samples cannot inflate a recording", () => {
  const buffer = new SensorBuffer();
  buffer.add("a", entry(0), true);
  expect(buffer.total).toBe(0);
  buffer.add("a", entry(1));
  buffer.add("a", entry(1));
  expect(buffer.total).toBe(1);
  expect(buffer.samples.a).toHaveLength(1);
});

test("batch normalization preserves all rows and controller identity", () => {
  const samples = Array.from({ length: 16 }, (_, sampleCounter) => ({ sampleCounter }));
  const normalized = sensorSamples({ type: "sensorBatch", moduleId: "main", mac: "TEST", sessionId: 1, samples });
  expect(normalized).toHaveLength(16);
  expect(normalized.map(s => s.sampleCounter)).toEqual(samples.map(s => s.sampleCounter));
  expect(normalized.every(s => s.moduleId === "main" && s.mac === "TEST" && s.sessionId === 1)).toBe(true);
});

test("legacy individual samples remain supported", () => {
  const sample = { type: "sensorSample", sampleCounter: 1 };
  expect(sensorSamples(sample)).toEqual([sample]);
  expect(sensorSamples({ type: "sensorBatch", samples: null })).toEqual([]);
});
