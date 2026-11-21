import { act, cleanup, fireEvent, render, screen } from "@testing-library/react";
import SensorPage from "./SensorPage";
import { TextDecoder, TextEncoder } from "util";

jest.mock("recharts", () => {
  const Container = ({ children }) => <div>{children}</div>;
  const Empty = () => null;
  return { ResponsiveContainer: Container, LineChart: Container, Line: Empty,
    XAxis: Empty, YAxis: Empty, CartesianGrid: Empty, Tooltip: Empty, Legend: Empty };
});

const originalWebSocket = global.WebSocket;
let sockets;
class TestWebSocket {
  static OPEN = 1;
  constructor() { this.readyState = 1; this.send = jest.fn(); sockets.push(this); }
  close() { this.readyState = 3; this.onclose?.(); }
}

beforeEach(() => {
  jest.useFakeTimers("modern");
  jest.setSystemTime(new Date("2026-11-06T12:00:00Z"));
  sockets = [];
  global.WebSocket = TestWebSocket;
});
afterEach(() => {
  cleanup();
  jest.useRealTimers();
  global.WebSocket = originalWebSocket;
});

const metric = label => screen.getByText(label).closest(".metric-card").querySelector("strong").textContent;
const advance = ms => act(() => jest.advanceTimersByTime(ms));
const receive = message => act(() => sockets[sockets.length - 1].onmessage({ data: JSON.stringify(message) }));
const status = (online = 2) => receive({ type: "controllerStatus", state: "RECORDING", sensorsOnline: online });
const sample = (id, counter) => receive({
  type: "sensorSample", moduleId: "Hub", sensorId: String(id), mac: "TEST",
  sessionId: 1, sampleCounter: counter, timestampUs: counter * 10000,
  validityFlags: 3, accel: [0, 0, 1], gyro: [0, 0, 0], mag: [0, 0, 0],
});

test("live recording count falls on removal and rises on reattachment without deleting history", () => {
  render(<SensorPage />);
  status();
  sample(0, 1); sample(1, 1);
  advance(50);
  sample(0, 2); sample(1, 2);
  advance(250);
  expect(metric("Sensors sending data")).toBe("2");
  for (let i = 3; i <= 5; i++) { advance(600); sample(1, i); }
  advance(250);
  expect(metric("Sensors sending data")).toBe("1");
  expect(screen.getByRole("option", { name: /Hub_0_TEST — No recent data/ })).toBeInTheDocument();
  expect(metric("Sensor data points")).toBe("7");
  sample(0, 3);
  advance(50);
  sample(0, 4);
  advance(250);
  expect(metric("Sensors sending data")).toBe("2");
  expect(metric("Sensor data points")).toBe("9");
});

test("remembered samples are not live and stale controller counts expire", () => {
  render(<SensorPage />);
  status(5);
  sample(0, 20); sample(1, 30);
  advance(250);
  expect(metric("Sensors sending data")).toBe("0");
  expect(metric("Sensors reported online")).toBe("5");
  advance(4000);
  expect(metric("Sensors reported online")).toBe("—");
  status(1);
  expect(metric("Sensors reported online")).toBe("1");
});

test("backend disconnect clears live counts while retaining captured samples", () => {
  render(<SensorPage />);
  status(1);
  sample(0, 1);
  advance(50);
  sample(0, 2);
  advance(250);
  expect(metric("Sensors sending data")).toBe("1");
  act(() => sockets[0].onclose());
  expect(metric("Sensors sending data")).toBe("0");
  expect(metric("Sensors reported online")).toBe("—");
  expect(metric("Sensor data points")).toBe("2");
});

function batch(count, start = 0) {
  receive({ type: "sensorBatch", moduleId: "Hub", mac: "TEST", sessionId: 1,
    samples: Array.from({ length: count }, (_, i) => ({
      sensorId: "0", sampleCounter: start + i, timestampUs: (start + i) * 10000,
      validityFlags: 3, accel: [0, 0, 1], gyro: [0, 0, 0], mag: [0, 0, 0],
    })) });
}

function captureDownloads() {
  const blobs = [];
  const blob = jest.spyOn(global, "Blob").mockImplementation(parts => {
    blobs.push(parts.join("")); return {};
  });
  const previousUrl = URL.createObjectURL;
  URL.createObjectURL = jest.fn(() => "blob:test");
  const click = jest.spyOn(HTMLAnchorElement.prototype, "click").mockImplementation(() => {});
  return { blobs, restore() { blob.mockRestore(); click.mockRestore(); URL.createObjectURL = previousUrl; } };
}

test("full-rate batches export every sample including zero values", () => {
  const downloads = captureDownloads();
  try {
    render(<SensorPage />);
    status(1);
    for (let i = 0; i < 10; i++) batch(10, i * 10);
    advance(150);
    expect(metric("Sensor data points")).toBe("100");
    expect(metric("Sensors sending data")).toBe("1");
    fireEvent.click(screen.getByRole("button", { name: "Download sensor CSV" }));
    const rows = downloads.blobs[0].split("\n");
    expect(rows).toHaveLength(101);
    expect(rows[1]).toContain(",0,0,1,0,0,0,0,0,0");
  } finally { downloads.restore(); }
});

test("stop waits for the ESP32 queue to drain before downloading the final samples", () => {
  const downloads = captureDownloads();
  try {
    render(<SensorPage />);
    status(1);
    batch(2);
    advance(150);
    fireEvent.click(screen.getByRole("button", { name: /Stop/ }));
    receive({ type: "controllerStatus", state: "READY", sensorsOnline: 1, queueDepth: 2 });
    expect(downloads.blobs).toHaveLength(0);
    batch(2, 2);
    receive({ type: "controllerStatus", state: "READY", sensorsOnline: 1, queueDepth: 0 });
    expect(downloads.blobs).toHaveLength(1);
    expect(downloads.blobs[0].split("\n")).toHaveLength(5);
  } finally { downloads.restore(); }
});

test("viewer reconnects after a server restart without resetting retained samples", () => {
  render(<SensorPage />);
  status(1);
  batch(2);
  advance(150);
  act(() => sockets[0].onclose());
  advance(1100);
  expect(sockets).toHaveLength(2);
  act(() => sockets[1].onopen());
  receive({ type: "sensorSample", cached: true, moduleId: "Hub", mac: "TEST",
    sensorId: "0", sessionId: 1, sampleCounter: 1, timestampUs: 10000,
    validityFlags: 3, accel: [0, 0, 1], gyro: [0, 0, 0], mag: [0, 0, 0] });
  batch(1, 2);
  advance(150);
  expect(metric("Sensor data points")).toBe("3");
});

test("Vernier displays calibrated flow and exports every ready row without an ESP32 session", async () => {
  const downloads = captureDownloads();
  const originalDecoder = global.TextDecoder;
  const originalEncoder = global.TextEncoder;
  const previousSerial = Object.getOwnPropertyDescriptor(navigator, "serial");
  global.TextDecoder = TextDecoder;
  global.TextEncoder = TextEncoder;
  const encode = value => new TextEncoder().encode(value);
  let nextRead;
  const reader = {
    read: jest.fn(() => new Promise(resolve => { nextRead = resolve; })),
    cancel: jest.fn(async () => nextRead({ done: true })),
    releaseLock: jest.fn(),
  };
  const writer = { write: jest.fn(async () => {}), releaseLock: jest.fn() };
  const port = {
    open: jest.fn(async () => {}), close: jest.fn(async () => {}),
    readable: { getReader: () => reader }, writable: { getWriter: () => writer },
  };
  Object.defineProperty(navigator, "serial", { configurable: true, value: { requestPort: async () => port } });
  const receiveSerial = value => act(async () => nextRead({ value: encode(value), done: false }));
  try {
    render(<SensorPage />);
    await act(async () => fireEvent.click(screen.getByRole("button", { name: /Connect optional spirometer/ })));
    await receiveSerial("SPR,1,10000,2.2500,0,0,0\r\nSPR,2,20000,");
    advance(100);
    expect(screen.getByText("Zero required")).toBeInTheDocument();
    expect(screen.getByRole("button", { name: "Download spirometer CSV" })).toBeDisabled();
    await act(async () => fireEvent.click(screen.getByRole("button", { name: "Zero flow" })));
    expect(writer.write).toHaveBeenCalledWith(encode("z\n"));
    await receiveSerial("2.3000,0.3900,0.00195,2\r\nSPR,3,30000,2.3100,0.4680,0.00624,2\r\n");
    advance(100);
    expect(screen.getByText("0.468 L/s")).toBeInTheDocument();
    expect(screen.getByText("0.006 L")).toBeInTheDocument();
    expect(metric("Spirometer readings")).toBe("2");
    fireEvent.click(screen.getByRole("button", { name: "Download spirometer CSV" }));
    expect(downloads.blobs[0].split("\n")).toHaveLength(3);
    expect(downloads.blobs[0]).toContain("flowLps,volumeL,voltageV,zeroState,sampleSequence,deviceTimeUs");
    await act(async () => fireEvent.click(screen.getByRole("button", { name: "Disconnect spirometer" })));
    expect(port.close).toHaveBeenCalledTimes(1);
  } finally {
    downloads.restore();
    global.TextDecoder = originalDecoder;
    global.TextEncoder = originalEncoder;
    if (previousSerial) Object.defineProperty(navigator, "serial", previousSerial);
    else delete navigator.serial;
  }
});
