import { BreathingPattern } from "./breathingPattern";

const breath = ms => Math.sin(2 * Math.PI * ms / 5000);
const entry = (ms, x, y = 0, session = 1) => ({
  SessionID: session, elapsedTime: ms, accelX: x, accelY: y, accelZ: 9.81, ValidityFlags: 1
});

test("mirrored and rotated IMUs combine into one rhythm despite a differently moving sensor", () => {
  const pattern = new BreathingPattern();
  for (let ms = 0; ms < 45000; ms += 10) {
    const b = breath(ms);
    pattern.add("a", entry(ms, b));
    pattern.add("b", entry(ms + 5, 0, -2 * b));
    pattern.add("c", entry(ms, -3 * b));
    pattern.add("d", entry(ms, 2 * Math.sin(ms / 230)));
  }
  const points = pattern.snapshot();
  expect(points).toHaveLength(300);
  expect(points.every(p => p.contributors === 4)).toBe(true);
  const peaks = points.filter((p, i) => i > 0 && i < points.length - 1 &&
    p.motion >= points[i-1].motion && p.motion > points[i+1].motion && p.motion > 0.6);
  expect(peaks).toHaveLength(6);
});

test("marks missing data, ignores invalid accelerations, and resets for a new session", () => {
  const pattern = new BreathingPattern();
  for (let ms = 0; ms < 17000; ms += 20) {
    if (ms < 12000 || ms >= 14500) pattern.add("a", entry(ms, breath(ms)));
    if (ms < 9000) pattern.add("b", entry(ms, -breath(ms)));
    pattern.add("invalid", { ...entry(ms, breath(ms)), ValidityFlags: 2 });
  }
  const points = pattern.snapshot();
  expect(points.find(p => p.elapsedTime === 8500).contributors).toBe(2);
  expect(points.find(p => p.elapsedTime === 10000).contributors).toBe(1);
  expect(points.find(p => p.elapsedTime === 13500).motion).toBeNull();
  expect(points.find(p => p.elapsedTime === 16000).motion).toEqual(expect.any(Number));
  pattern.add("a", entry(0, 0, 0, 2));
  expect(pattern.snapshot()).toEqual([]);
});
