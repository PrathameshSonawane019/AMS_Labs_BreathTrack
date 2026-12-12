import { compareBreaths } from "./breathComparison";

const volume = (timestamp, volumeL) => ({
  timestamp, volumeL, elapsedTime: timestamp - 10000, source: "Vernier", zeroState: 2,
});
const motion = (timestamp, value) => ({ timestamp, motion: value, elapsedTime: timestamp + 500000 });

test("joins by browser time and keeps signed litres, real zeros and independent gaps", () => {
  const rows = compareBreaths(
    [motion(10045, 0), motion(10145, 2), motion(10345, -1), motion(10545, 1)],
    [volume(10010, 4), volume(10060, -0.5), volume(10250, 0),
      { ...volume(10350, 9), zeroState: 1 }, { ...volume(10450, 9), source: "legacy" }]
  );
  expect(rows).toEqual([
    { offsetMs: -500, motion: 0, volumeL: -0.5 },
    { offsetMs: -400, motion: 2, volumeL: null },
    { offsetMs: -300, motion: null, volumeL: 0 },
    { offsetMs: -200, motion: -1, volumeL: null },
    { offsetMs: -100, motion: null, volumeL: null },
    { offsetMs: 0, motion: 1, volumeL: null },
  ]);
});

test("either stream can advance the window past the last sample from the other", () => {
  const onlyVolume = compareBreaths([motion(1000, 0.7)], [volume(41000, 3.2)]);
  expect(onlyVolume).toHaveLength(300);
  expect(onlyVolume.every(p => p.motion === null)).toBe(true);
  expect(onlyVolume[299].volumeL).toBe(3.2);
  const onlyMotion = compareBreaths([motion(41000, 1.4)], [volume(1000, 3.2)]);
  expect(onlyMotion.every(p => p.volumeL === null)).toBe(true);
  expect(onlyMotion[299].motion).toBe(1.4);
});
