export function createSpirometerParser(startTime) {
  let previousSample;
  let elapsedUs;

  return (line, receivedAt = Date.now()) => {
    const text = line.replace(/\0/g, "").trim();
    if (!text) return null;
    const fallbackElapsed = Math.max(0, receivedAt - startTime);

    if (text.startsWith("SPR,")) {
      const fields = text.split(",").slice(1);
      if (fields.length !== 6 || fields.some(field => !field.trim())) return null;
      const [sampleSequence, deviceTimeUs, voltageV, flow, volume, zeroState] = fields.map(Number);
      const isUint32 = value => Number.isInteger(value) && value >= 0 && value <= 0xffffffff;
      if (!isUint32(sampleSequence) || !isUint32(deviceTimeUs) ||
          !Number.isFinite(voltageV) || voltageV < 0 || voltageV > 5 ||
          !Number.isFinite(flow) || !Number.isFinite(volume) ||
          ![0, 1, 2, 3].includes(zeroState)) return null;

      if (!previousSample || ((sampleSequence - previousSample.sampleSequence) >>> 0) > 0x7fffffff) {
        elapsedUs = fallbackElapsed * 1000;
      } else {
        elapsedUs += (deviceTimeUs - previousSample.deviceTimeUs) >>> 0;
      }
      previousSample = { sampleSequence, deviceTimeUs };
      const elapsedTime = elapsedUs / 1000;
      const flowLps = zeroState === 2 ? flow : null;
      return {
        source: "Vernier", value: flowLps, flowLps, volumeL: zeroState === 2 ? volume : null,
        voltageV, zeroState, sampleSequence, deviceTimeUs, elapsedTime, timestamp: startTime + elapsedTime,
      };
    }

    // Once identified, a Vernier stream may contain diagnostics or partial rows.
    if (previousSample) return null;

    let value;
    let elapsedTime;
    if (text.startsWith("{")) {
      try {
        const message = JSON.parse(text);
        const sample = message.spirometer ?? message;
        value = Number(sample.value ?? sample.flow ?? sample.spirometerValue);
        elapsedTime = Number(sample.elapsedTime ?? sample.elapsed ?? sample.time ?? fallbackElapsed);
      } catch {
        return null;
      }
    } else {
      const fields = text.split(",");
      if (fields.length > 2) return null;
      const [reading, elapsed] = fields;
      value = parseFloat(reading);
      elapsedTime = elapsed === undefined ? fallbackElapsed : parseFloat(elapsed);
    }
    if (!Number.isFinite(value) || !Number.isFinite(elapsedTime)) return null;
    return { value, elapsedTime, timestamp: startTime + elapsedTime };
  };
}
