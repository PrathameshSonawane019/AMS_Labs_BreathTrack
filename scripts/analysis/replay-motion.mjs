import { createInterface } from "node:readline";
import { BreathingPattern } from "../../AMS---Breathing-Motion-Recording-System-APP/sensor-stream/src/breathingPattern.js";

// The Python reader supplies only numeric sensor fields for one session.
const pattern = new BreathingPattern();
let lastWritten = -Infinity;
let lastFlush = -Infinity;
function writePoints() {
  for (const point of pattern.snapshot()) {
    if (point.elapsedTime > lastWritten) {
      process.stdout.write(`${point.timestamp},${point.motion ?? ""},${point.contributors}\n`);
      lastWritten = point.elapsedTime;
    }
  }
}

process.stdout.write("timestamp,motion,contributors\n");
for await (const line of createInterface({ input: process.stdin, crlfDelay: Infinity })) {
  const [id, timestamp, elapsedTime, accelX, accelY, accelZ] = line.split(",").map(Number);
  pattern.add(id, { SessionID: 1, elapsedTime, timestamp, accelX, accelY, accelZ, ValidityFlags: 1 });
  if (elapsedTime - lastFlush >= 1000) {
    writePoints();
    lastFlush = elapsedTime;
  }
}
writePoints();
