import { createSpirometerParser } from "./spirometerSerial";

test("Vernier zero states do not expose uncalibrated flow or volume", () => {
  const parse = createSpirometerParser(1000);
  expect(parse("SPR,10,100000,2.2500,0.0000,0.00000,0", 1200)).toMatchObject({
    voltageV: 2.25, zeroState: 0, flowLps: null, volumeL: null,
  });
  expect(parse("SPR,11,110000,2.3500,0.7800,0.00390,2", 1400)).toMatchObject({
    flowLps: 0.78, volumeL: 0.0039, deviceTimeUs: 110000, elapsedTime: 210,
  });
  expect(parse("SPR,12,120000,2.3500,NaN,0.00390,2", 1500)).toBeNull();
  expect(parse("0.00390,2", 1500)).toBeNull();
});

test("device microsecond rollover preserves sample spacing", () => {
  const parse = createSpirometerParser(1000);
  parse("SPR,10,4294960000,2.2500,0,0,2", 1200);
  expect(parse("SPR,11,2704,2.2500,0,0,2", 1400).elapsedTime).toBe(210);
});

test("legacy numeric, CSV and JSON readings are still accepted", () => {
  const parse = createSpirometerParser(1000);
  expect(parse("2.25,0,0,0", 1200)).toBeNull();
  expect(parse("-0.5", 1200)).toEqual({ value: -0.5, elapsedTime: 200, timestamp: 1200 });
  expect(parse("0,250", 1300)).toEqual({ value: 0, elapsedTime: 250, timestamp: 1250 });
  expect(parse('{"spirometer":{"flow":0.1,"elapsedTime":300}}', 1400)).toEqual({
    value: 0.1, elapsedTime: 300, timestamp: 1300,
  });
});
