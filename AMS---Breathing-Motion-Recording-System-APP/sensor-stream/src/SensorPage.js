import React, { useEffect, useMemo, useState, useRef } from "react";
import {
  LineChart,
  Line,
  XAxis,
  YAxis,
  CartesianGrid,
  Tooltip,
  Legend,
  ResponsiveContainer
} from "recharts";
import { CONTROLLER_FRESHNESS_MS, liveSensorIds, observeSensorSample } from "./liveSensors";
import { SensorBuffer, SENSOR_UI_UPDATE_MS, sensorSamples } from "./sensorBuffer";
import { createSpirometerParser } from "./spirometerSerial";
import BreathComparisonChart from "./BreathComparisonChart";
import { compareBreaths, COMPARISON_WINDOW_MS } from "./breathComparison";

const SPIROMETER_PREVIEW_MS = 50;
const VOLUME_PREVIEW_POINTS = Math.ceil(COMPARISON_WINDOW_MS / SPIROMETER_PREVIEW_MS) + 1;

const vernierColumns = ["source", "flowLps", "volumeL", "voltageV", "deviceTimeUs", "sampleSequence", "zeroState"];
const vernierStatus = ["Zero required", "Zeroing with no airflow…", "Zeroed", "Zero rejected. Check the connection and keep the flow head still."];
const recoverableSerialErrors = new Set(["BufferOverrunError", "BreakError", "FramingError", "ParityError"]);

// ---------------- CSV Download ----------------
function downloadCSV(data, filename = "sensor_data.csv") {
  if (data.length === 0) return;

  const headers = Object.keys(data[0]);
  const csvRows = [
    headers.join(","),
    ...data.map(row =>
      headers.map(header => JSON.stringify(row[header] ?? "")).join(",")
    )
  ];

  const blob = new Blob([csvRows.join("\n")], { type: "text/csv;charset=utf-8;" });
  const url = URL.createObjectURL(blob);

  const link = document.createElement("a");
  link.href = url;
  link.setAttribute("download", filename);
  document.body.appendChild(link);
  link.click();
  document.body.removeChild(link);
}

// ---------------- Combined CSV (local download only; no database upload)
function downloadCombinedValuesCSV(allData, spirometerData, filename = "combined_values.csv") {

  const allEntries = [];

  Object.values(allData).forEach(deviceData => {
    deviceData.forEach(entry => {
      allEntries.push({ ...entry, dataType: "sensor" });
    });
  });

  spirometerData.forEach(entry => {
    allEntries.push({
      ...entry,
      dataType: "spirometer",
      ModuleID: "SPIROMETER",
      SensorID: "SPIRO",
      accelX: "",
      accelY: "",
      accelZ: "",
      gyroX: "",
      gyroY: "",
      gyroZ: "",
      magX: "",
      magY: "",
      magZ: ""
    });
  });

  allEntries.sort((a, b) => a.timestamp - b.timestamp);

  if (!allEntries.length) return;

  const userInfo = JSON.parse(localStorage.getItem("userInfo") || "{}");
  const signupKeys = Object.keys(userInfo);

  const sensorKeys = [
    "ModuleID",
    "SensorID",
    "dataType",
    "timestamp",
    "elapsedTime",
    "accelX",
    "accelY",
    "accelZ",
    "gyroX",
    "gyroY",
    "gyroZ",
    "magX",
    "magY",
    "magZ",
    "value",
    "spirometerValue",
    ...vernierColumns,
  ];

  const headers = [...signupKeys, ...sensorKeys];

  const csvRows = [
    headers.join(","),
    ...allEntries.map(entry => {
      const rowData = [
        ...signupKeys.map(k => userInfo[k] || ""),
        entry.ModuleID || "",
        entry.SensorID || "",
        entry.dataType || "",
        entry.timestamp ?? "",
        entry.elapsedTime ?? "",
        entry.accelX ?? "",
        entry.accelY ?? "",
        entry.accelZ ?? "",
        entry.gyroX ?? "",
        entry.gyroY ?? "",
        entry.gyroZ ?? "",
        entry.magX ?? "",
        entry.magY ?? "",
        entry.magZ ?? "",
        entry.value ?? "",
        entry.value ?? "",
        ...vernierColumns.map(key => entry[key] ?? ""),
      ];
      return rowData.map(v => JSON.stringify(v ?? "")).join(",");
    })
  ];

  const blob = new Blob([csvRows.join("\n")], { type: "text/csv;charset=utf-8;" });
  const link = document.createElement("a");
  link.href = URL.createObjectURL(blob);
  link.setAttribute("download", filename);
  document.body.appendChild(link);
  link.click();
  document.body.removeChild(link);
}

function downloadRecordedSession(recordingData) {
  const sensorRows = Object.values(recordingData.sensor || {}).flat();
  const spirometerRows = recordingData.spirometer || [];
  if (sensorRows.length === 0) {
    alert("No sensor values were received during this session.");
    return;
  }
  const timestamp = new Date().toISOString().replace(/[:.]/g, "-");
  if (spirometerRows.length > 0) {
    downloadCombinedValuesCSV(
      recordingData.sensor,
      spirometerRows,
      `recording_${timestamp}.csv`
    );
  } else {
    downloadCSV(sensorRows, `sensor_recording_${timestamp}.csv`);
  }
}

// ---------------- Chart Component ----------------
function Chart({ data, keys, title, yAxisDomain }) {
  const colors = ["#0b7a75", "#2563eb", "#e88924", "#7c3aed", "#0f9f75", "#dc4c64"];

  return (
    <div className="chart-card">
      <h3>{title}</h3>
      <ResponsiveContainer width="100%" height={250}>
        <LineChart data={data}>
          <CartesianGrid strokeDasharray="3 3" stroke="#e4edef" />
          <XAxis
            dataKey="elapsedTime"
            tickFormatter={(ms) => `${(ms / 1000).toFixed(1)}s`}
            label={{ value: "Time (s)", position: "insideBottomRight", offset: -5 }}
            tick={{ fill: "#6a8292", fontSize: 11 }}
            axisLine={{ stroke: "#dce7eb" }}
            tickLine={{ stroke: "#dce7eb" }}
          />
          <YAxis domain={yAxisDomain} tick={{ fill: "#6a8292", fontSize: 11 }} axisLine={false} tickLine={false} />
          <Tooltip
            formatter={(value, name) => [typeof value === 'number' ? value.toFixed(4) : value, name]}
            labelFormatter={(ms) => `Elapsed: ${(ms / 1000).toFixed(2)} s`}
          />
          <Legend />
          {keys.map((key, i) => (
            <Line
              key={key}
              type="monotone"
              dataKey={key}
              stroke={colors[i % colors.length]}
              strokeWidth={2}
              dot={false}
              isAnimationActive={false}
            />
          ))}
        </LineChart>
      </ResponsiveContainer>
    </div>
  );
}

// ---------------- Main SensorPage ----------------
const SensorPage = () => {
  const [allData, setAllData] = useState({});
  const [breathingData, setBreathingData] = useState([]);
  const [spirometerData, setSpirometerData] = useState([]);
  const [selectedDevice, setSelectedDevice] = useState(null);
  const [latest, setLatest] = useState(null);
  const [latestSpirometer, setLatestSpirometer] = useState(null);
  const [syncStartTime, setSyncStartTime] = useState(null);
  const [connectionStatus, setConnectionStatus] = useState("Disconnected");
  const [availableDevices, setAvailableDevices] = useState([]);
  const [serialPort, setSerialPort] = useState(null);
  const [spirometerSampleCount, setSpirometerSampleCount] = useState(0);
  const [spirometerVerified, setSpirometerVerified] = useState(false);
  const [sensorStreamReady, setSensorStreamReady] = useState(false);
  const [isRecording, setIsRecording] = useState(false);
  const [receivedSampleCount, setReceivedSampleCount] = useState(0);
  const [sensorLastMinuteCount, setSensorLastMinuteCount] = useState({});
  const [sensorThisMinuteCount, setSensorThisMinuteCount] = useState({});
  const [controllerStatus, setControllerStatus] = useState(null);
  const [commandPending, setCommandPending] = useState(null);
  const sensorBufferRef = useRef(null);
  if (!sensorBufferRef.current) sensorBufferRef.current = new SensorBuffer();
  const MAX_POINTS = 100;
  const wsRef = useRef(null);
  const serialConnectionRef = useRef(null);
  const vernierCaptureRef = useRef([]);
  const spirometerVerifiedRef = useRef(false);
  const isRecordingRef = useRef(false);
  const sensorSessionEpochRef = useRef(null);
  const sensorSessionIdRef = useRef(null);
  const commandPendingRef = useRef(null);
  const selectedDeviceRef = useRef(null);
  const recordingDataRef = useRef({ sensor: {}, spirometer: [] });
  const pendingStopDownloadRef = useRef(false);
  const startProgressSeenRef = useRef(false);

  useEffect(() => {
    isRecordingRef.current = isRecording;
  }, [isRecording]);

  useEffect(() => {
    selectedDeviceRef.current = selectedDevice;
    setLatest(sensorBufferRef.current.latest[selectedDevice] || null);
  }, [selectedDevice]);

  useEffect(() => {
    spirometerVerifiedRef.current = spirometerVerified;
  }, [spirometerVerified]);

  // Ensure sensor websocket can start even before spirometer serial is connected.
  useEffect(() => {
    if (!syncStartTime) {
      setSyncStartTime(Date.now());
    }
  }, [syncStartTime]);

  // Auto-select first device when it appears
  useEffect(() => {
    if (availableDevices.length > 0 && !selectedDevice) {
      setSelectedDevice(availableDevices[0]);
    }
  }, [availableDevices, selectedDevice]);

  useEffect(() => () => {
    const connection = serialConnectionRef.current;
    serialConnectionRef.current = null;
    connection?.reader?.cancel().catch(() => {});
  }, []);

  const readSpirometer = async (connection) => {
    const { port, parse } = connection;
    let pending = "";
    let discardPartialLine = false;
    try {
      while (serialConnectionRef.current === connection && port.readable) {
        const reader = port.readable.getReader();
        connection.reader = reader;
        const decoder = new TextDecoder();
        try {
          while (serialConnectionRef.current === connection) {
            const { value, done } = await reader.read();
            if (done || serialConnectionRef.current !== connection) return;
            pending += decoder.decode(value, { stream: true });
            if (discardPartialLine) {
              const boundary = pending.indexOf("\n");
              if (boundary < 0) { pending = ""; continue; }
              pending = pending.slice(boundary + 1);
              discardPartialLine = false;
            }
            const lines = pending.split("\n");
            pending = lines.pop() || "";
            if (pending.length > 1024) pending = "";
            for (const line of lines) {
              const entry = parse(line);
              if (!entry) continue;
              if (entry.source === "Vernier" && connection.latest?.source === "Vernier" &&
                  ((entry.sampleSequence - connection.latest.sampleSequence) >>> 0) > 0x7fffffff) {
                connection.preview.length = 0;
              }
              connection.latest = entry;
              connection.updated = true;
              connection.lastReceivedAt = performance.now();
              connection.ready = entry.value !== null;
              if (!connection.ready) {
                connection.preview.length = 0;
                continue;
              }
              connection.count += 1;
              if (entry.source === "Vernier") vernierCaptureRef.current.push(entry);
              if (isRecordingRef.current) recordingDataRef.current.spirometer.push(entry);
              const previous = connection.preview[connection.preview.length - 1];
              if (!previous || entry.elapsedTime < previous.elapsedTime || entry.elapsedTime - previous.elapsedTime >= SPIROMETER_PREVIEW_MS) {
                connection.preview.push(entry);
                const limit = entry.source === "Vernier" ? VOLUME_PREVIEW_POINTS : MAX_POINTS;
                if (connection.preview.length > limit) connection.preview.shift();
              }
            }
          }
        } catch (error) {
          if (serialConnectionRef.current !== connection) return;
          if (!recoverableSerialErrors.has(error.name)) throw error;
          // The browser replaces the readable stream after a recoverable error.
          // Resume at a new line; bytes lost in the error cannot form a valid row.
          pending = "";
          discardPartialLine = true;
          console.warn("Spirometer read interrupted; resuming:", error);
        } finally {
          reader.releaseLock();
          connection.reader = null;
        }
      }
    } catch (error) {
      console.error("Spirometer read failed:", error);
    } finally {
      await port.close().catch(() => {});
      if (serialConnectionRef.current === connection) {
        serialConnectionRef.current = null;
        setSerialPort(null);
        setSpirometerVerified(false);
        setConnectionStatus("Spirometer disconnected");
      }
    }
  };

  const connectSerial = async () => {
    if (!navigator.serial) {
      alert("Use desktop Chrome or Edge to connect the spirometer over USB.");
      return;
    }
    let port;
    let opened = false;
    try {
      port = await navigator.serial.requestPort();
      await port.open({ baudRate: 115200, bufferSize: 64 * 1024 });
      opened = true;
      const connection = {
        port, reader: null, parse: createSpirometerParser(syncStartTime || Date.now()),
        preview: [], count: 0, ready: false,
      };
      serialConnectionRef.current = connection;
      vernierCaptureRef.current = [];
      setSpirometerData([]);
      setSpirometerSampleCount(0);
      setLatestSpirometer(null);
      setSerialPort(port);
      setSpirometerVerified(false);
      setConnectionStatus("USB connected. Waiting for spirometer data.");
      connection.done = readSpirometer(connection);
    } catch (error) {
      if (opened) await port.close().catch(() => {});
      if (error.name !== "NotFoundError") {
        console.error("Spirometer connection failed:", error);
        setConnectionStatus("Could not open the spirometer USB port");
      }
    }
  };

  const disconnectSerial = async () => {
    const connection = serialConnectionRef.current;
    if (!connection) return;
    serialConnectionRef.current = null;
    await connection.reader?.cancel().catch(() => {});
    await connection.done;
    setSerialPort(null);
    setSpirometerVerified(false);
    setConnectionStatus("Spirometer disconnected");
  };

  const sendSpirometerCommand = async command => {
    let writer;
    try {
      writer = serialPort.writable.getWriter();
      await writer.write(new TextEncoder().encode(`${command}\n`));
      if (command === "r" && serialConnectionRef.current?.port === serialPort) {
        serialConnectionRef.current.preview.length = 0;
        setSpirometerData([]);
      }
    } catch (error) {
      console.error("Spirometer command failed:", error);
      setConnectionStatus("Spirometer command failed");
    } finally {
      writer?.releaseLock();
    }
  };

  // Start/Stop recording
  const startRecording = () => {
    if (!wsRef.current || wsRef.current.readyState !== WebSocket.OPEN) {
      alert("Cannot start: the BreathTrack controller is not connected.");
      return;
    }
    commandPendingRef.current = "start";
    startProgressSeenRef.current = false;
    setCommandPending("start");
    const emptyRecording = { sensor: {}, spirometer: [] };
    recordingDataRef.current = emptyRecording;
    pendingStopDownloadRef.current = false;
    sensorBufferRef.current = new SensorBuffer();
    setReceivedSampleCount(0);
    setAllData({});
    setBreathingData([]);
    setSensorThisMinuteCount({});
    setSensorLastMinuteCount({});
    setLatest(null);
    setConnectionStatus("Starting sensor session...");
    sensorSessionEpochRef.current = null;
    sensorSessionIdRef.current = null;
    wsRef.current.send(JSON.stringify({
      type: "command",
      command: "start",
      allowDegraded: true
    }));
  };

  const stopRecording = () => {
    if (wsRef.current && wsRef.current.readyState === WebSocket.OPEN) {
      wsRef.current.send(JSON.stringify({ type: "command", command: "stop" }));
      commandPendingRef.current = "stop";
      setCommandPending("stop");
    }
    pendingStopDownloadRef.current = true;
    setConnectionStatus("Stopping and draining sensor session...");
};

  // WebSocket for sensor data
  useEffect(() => {
    if (!syncStartTime) return;

    const sensorPresence = new Map();
    let lastControllerStatusMs = null;
    let reconnectTimer = null;
    let disposed = false;
    const clearLivePresence = () => {
      sensorPresence.clear();
      lastControllerStatusMs = null;
      setAvailableDevices([]);
      setSensorStreamReady(false);
      setControllerStatus(null);
    };
    clearLivePresence();
    const freshnessTimer = setInterval(() => {
      const spirometer = serialConnectionRef.current;
      if (spirometer) {
        if (spirometer.updated) {
          spirometer.updated = false;
          setLatestSpirometer(spirometer.latest);
          setSpirometerData([...spirometer.preview]);
          setSpirometerSampleCount(spirometer.count);
        }
        const ready = spirometer.ready && performance.now() - spirometer.lastReceivedAt <= 1500;
        if (ready !== spirometerVerifiedRef.current) {
          spirometerVerifiedRef.current = ready;
          setSpirometerVerified(ready);
        }
      }
      const snapshot = sensorBufferRef.current.snapshot();
      if (snapshot) {
        setAllData(snapshot.charts);
        setBreathingData(snapshot.breathing);
        setSensorThisMinuteCount(snapshot.thisMinute);
        setSensorLastMinuteCount(snapshot.lastMinute);
        setReceivedSampleCount(snapshot.total);
        const selected = selectedDeviceRef.current || Object.keys(snapshot.charts)[0];
        setLatest(sensorBufferRef.current.latest[selected] || null);
      }
      const nowMs = performance.now();
      const liveDevices = liveSensorIds(sensorPresence, nowMs);
      setAvailableDevices(previous =>
        previous.length === liveDevices.length &&
        previous.every((deviceId, index) => deviceId === liveDevices[index])
          ? previous : liveDevices);
      setSensorStreamReady(liveDevices.length > 0);
      if (lastControllerStatusMs !== null &&
          nowMs - lastControllerStatusMs > CONTROLLER_FRESHNESS_MS) {
        lastControllerStatusMs = null;
        setControllerStatus(null);
      }
    }, SENSOR_UI_UPDATE_MS);

    const connectWebSocket = () => {
      try {
        const backendHost = process.env.REACT_APP_BACKEND_HOST || window.location.hostname || "localhost";
        const wsProtocol = window.location.protocol === "https:" ? "wss" : "ws";
        const ws = new WebSocket(`${wsProtocol}://${backendHost}:8000/ws`);
        wsRef.current = ws;

        ws.onopen = () => {
          console.log("✅ WebSocket connected");
          if (isRecordingRef.current) {
            setConnectionStatus("Recording...");
          } else if (spirometerVerifiedRef.current) {
            setConnectionStatus("Web Connected - Spirometer Ready");
          } else {
            setConnectionStatus("Web Connected - Waiting for ESP32");
          }
          ws.send(JSON.stringify({ deviceId: "viewer" }));
        };

        ws.onmessage = (event) => {
          if (wsRef.current !== ws) return;
          try {
            const parsed = JSON.parse(event.data);

            if (parsed.type === "controllerStatus") {
              lastControllerStatusMs = performance.now();
              setControllerStatus(parsed);
              if (parsed.state === "RECORDING") {
                isRecordingRef.current = true;
                setIsRecording(true);
                commandPendingRef.current = null;
                setCommandPending(null);
                setConnectionStatus("Recording...");
              } else if (parsed.state === "ARMING" || parsed.state === "CANCELING_START") {
                startProgressSeenRef.current = true;
              } else if (parsed.state !== "ARMING" && parsed.state !== "STOPPING") {
                // Wait until the ESP32 has transmitted its remaining queued samples.
                if (isRecordingRef.current && parsed.queueDepth > 0) {
                  setConnectionStatus("Draining buffered sensor samples...");
                  return;
                }
                isRecordingRef.current = false;
                setIsRecording(false);
                if (pendingStopDownloadRef.current) {
                  pendingStopDownloadRef.current = false;
                  downloadRecordedSession(recordingDataRef.current);
                }
                if (commandPendingRef.current === "stop" ||
                    (commandPendingRef.current === "start" && startProgressSeenRef.current)) {
                  commandPendingRef.current = null;
                  setCommandPending(null);
                }
                setConnectionStatus(spirometerVerifiedRef.current
                  ? "Controller Connected - Sensor + Spirometer Ready"
                  : "Controller Connected - Ready for Sensor-Only Session");
              }
              return;
            }

            if (parsed.type === "commandResult") {
              if (parsed.result !== "OK") {
                if (parsed.command === "stop") {
                  pendingStopDownloadRef.current = false;
                }
                if (parsed.command === "start") {
                  startProgressSeenRef.current = false;
                }
                commandPendingRef.current = null;
                setCommandPending(null);
                alert(`${parsed.command || "Controller"} failed: ${parsed.result}`);
              }
              return;
            }

            if (parsed.type === "commandQueued" && parsed.devices === 0) {
              commandPendingRef.current = null;
              setCommandPending(null);
              alert("No ESP32 controller is connected to the backend.");
              return;
            }
            
            const samples = sensorSamples(parsed);
            const receivedAt = Date.now();
            for (const sample of samples) {
              if (!sample.accel || !sample.gyro || !sample.mag ||
                  sample.sensorId === undefined || !sample.mac || !sample.moduleId) continue;
              const parsed = sample;

              const deviceId = `${parsed.moduleId}_${parsed.sensorId}_${parsed.mac}`;
              const elapsedTime = Number(parsed.timestampUs) / 1000;

              if (!Number.isFinite(elapsedTime)) continue;
              if (!parsed.cached && (sensorSessionEpochRef.current === null || sensorSessionIdRef.current !== parsed.sessionId)) {
                // Backdate the older samples in the first Wi-Fi batch. Cached
                // samples from before this viewer connected cannot set the clock.
                const latestUs = samples.reduce((latest, s) => !s.cached && s.sessionId === parsed.sessionId && Number.isFinite(s.timestampUs)
                  ? Math.max(latest, s.timestampUs) : latest, parsed.timestampUs);
                sensorSessionIdRef.current = parsed.sessionId;
                sensorSessionEpochRef.current = receivedAt - latestUs / 1000;
              }
              const wallTimestamp = sensorSessionEpochRef.current !== null && sensorSessionIdRef.current === parsed.sessionId
                ? sensorSessionEpochRef.current + elapsedTime : receivedAt;

              observeSensorSample(sensorPresence, deviceId, parsed, performance.now());

              const newEntry = {
                ModuleID: parsed.moduleId,
                SensorID: parsed.sensorId,
                SessionID: parsed.sessionId,
                HubID: parsed.hubId,
                PortID: parsed.portId,
                SampleCounter: parsed.sampleCounter,
                SensorTimestampUs: parsed.timestampUs,
                Accuracy: parsed.accuracy,
                ValidityFlags: parsed.validityFlags,
                timestamp: wallTimestamp,
                elapsedTime: elapsedTime,
                accelX: parsed.accel[0],
                accelY: parsed.accel[1],
                accelZ: parsed.accel[2],
                gyroX: parsed.gyro[0],
                gyroY: parsed.gyro[1],
                gyroZ: parsed.gyro[2],
                magX: parsed.mag[0],
                magY: parsed.mag[1],
                magZ: parsed.mag[2],
              };

              if (sensorBufferRef.current.add(deviceId, newEntry, parsed.cached)) {
                // Append every received sample; rendering uses separate bounded chart data.
                recordingDataRef.current.sensor = sensorBufferRef.current.samples;
              }
            }
          } catch (e) {
            console.error("WebSocket parse error:", e);
          }
        };

        ws.onerror = (error) => {
          if (wsRef.current !== ws) return;
          clearLivePresence();
          setConnectionStatus("WebSocket Error");
        };

        ws.onclose = () => {
          if (disposed || wsRef.current !== ws) return;
          clearLivePresence();
          setConnectionStatus("WebSocket Closed");
          reconnectTimer = setTimeout(connectWebSocket, 1000);
        };

        return () => {
          if (ws.readyState === WebSocket.OPEN) {
            ws.close();
          }
        };
      } catch (error) {
        console.error("WebSocket connection failed:", error);
        clearLivePresence();
        setConnectionStatus("WebSocket Failed");
        if (!disposed) reconnectTimer = setTimeout(connectWebSocket, 1000);
      }
    };

    connectWebSocket();

    return () => {
      disposed = true;
      clearTimeout(reconnectTimer);
      clearInterval(freshnessTimer);
      if (wsRef.current) {
        const ws = wsRef.current;
        wsRef.current = null;
        ws.close();
      }
    };
  }, [syncStartTime]);

  useEffect(() => {
    if (isRecording) return;

    if (sensorStreamReady && spirometerVerified) {
      setConnectionStatus("Ready - Sensor + Spirometer Verified");
    } else if (sensorStreamReady && !spirometerVerified) {
      setConnectionStatus("Sensor Ready - Spirometer Optional");
    } else if (!sensorStreamReady && spirometerVerified) {
      setConnectionStatus("Spirometer Ready - Waiting for Sensor");
    } else if (controllerStatus) {
      setConnectionStatus("Controller Connected - Ready for Sensor-Only Session");
    }
  }, [sensorStreamReady, spirometerVerified, isRecording, controllerStatus]);

  const currentData = (allData[selectedDevice] || []).slice(-MAX_POINTS);
  const contributingIMUs = breathingData[breathingData.length - 1]?.contributors || 0;
  const comparisonRows = useMemo(() => compareBreaths(breathingData, spirometerData), [breathingData, spirometerData]);
  const hasBreathingTrace = comparisonRows.some(point => point.motion !== null);
  const hasVolumeTrace = comparisonRows.some(point => point.volumeL !== null);
  const currentSpirometerData = spirometerData.slice(-MAX_POINTS);
  const isVernier = latestSpirometer?.source === "Vernier";
  const spirometerExport = vernierCaptureRef.current.length ? vernierCaptureRef.current : recordingDataRef.current.spirometer;
  const latestSensorElapsedMs = Object.values(allData).reduce((latestElapsed, deviceData) => {
    const lastEntry = deviceData[deviceData.length - 1];
    return Math.max(latestElapsed, Number(lastEntry?.elapsedTime) || 0);
  }, 0);
  const sessionElapsedMs = spirometerData.length > 0
    ? Number(spirometerData[spirometerData.length - 1]?.elapsedTime) || 0
    : latestSensorElapsedMs;

  // Combined data for spirometer chart with sensor data
  const combinedChartData = isVernier ? [] : currentData.map(sensorEntry => {
    // Find closest spirometer reading
    const closestSpirometer = currentSpirometerData.reduce((closest, spiro) => {
      if (!closest) return spiro;
      return Math.abs(spiro.elapsedTime - sensorEntry.elapsedTime) < 
             Math.abs(closest.elapsedTime - sensorEntry.elapsedTime) ? spiro : closest;
    }, null);

    return {
      ...sensorEntry,
      spirometerValue: closestSpirometer ? closestSpirometer.value : null
    };
  });

  const statusBannerClass = isRecording
    ? "status-banner status-banner--recording"
    : (connectionStatus.includes("Connected") || connectionStatus.includes("Ready") || connectionStatus.includes("Verified"))
      ? "status-banner status-banner--ready"
      : "status-banner";

  return (
    <main className="sensor-page">
      <aside className="sensor-sidebar">
        <header className="dashboard-intro">
          <p className="eyebrow">Live acquisition</p>
          <h1>Breathing motion monitor</h1>
          <p>Record the respiratory sensor stream directly. Connect a spirometer only when synchronized airflow data is needed.</p>
        </header>

        <section className={statusBannerClass} aria-label={`Connection status: ${connectionStatus}`}>
          <div className="status-heading">
            <span className="status-dot" aria-hidden="true" />
            <span>{isRecording ? "Recording in progress" : connectionStatus}</span>
          </div>
          <div className="status-meta">
            <span>{isRecording ? "Live capture active" : "System status"}</span>
            <span>{syncStartTime ? new Date(syncStartTime).toLocaleTimeString() : "Not synchronized"}</span>
          </div>
        </section>

        <section className="control-card">
          <h2 className="control-card-title">Recording</h2>
          <div className="action-row">
            <button type="button" className="btn btn--primary" onClick={startRecording} disabled={isRecording || commandPending !== null || !controllerStatus}>
              <span aria-hidden="true">●</span> Start sensor stream
            </button>
            <button type="button" className="btn btn--danger" onClick={stopRecording} disabled={!isRecording || commandPending !== null}>
              <span aria-hidden="true">■</span> Stop
            </button>
          </div>
        </section>

        <section className="control-card">
          <h2 className="control-card-title">Spirometer (optional)</h2>
          {!serialPort ? (
            <button type="button" className="btn btn--info btn--block" onClick={connectSerial} disabled={isRecording}>
              <span aria-hidden="true">⌁</span> Connect optional spirometer
            </button>
          ) : (
            <button type="button" className="btn btn--danger btn--block" onClick={disconnectSerial} disabled={isRecording}>
              Disconnect spirometer
            </button>
          )}
          {serialPort && isVernier && (
            <>
              <p role="status">{vernierStatus[latestSpirometer.zeroState]}</p>
              <div className="action-row">
                <button type="button" className="btn btn--secondary" onClick={() => sendSpirometerCommand("z")}
                  disabled={isRecording || latestSpirometer.zeroState === 1}>Zero flow</button>
                <button type="button" className="btn btn--secondary" onClick={() => sendSpirometerCommand("r")}
                  disabled={isRecording || !spirometerVerified}>Reset volume</button>
              </div>
            </>
          )}
        </section>

        <section className="control-card device-select">
          <h2 className="control-card-title">Sensor device</h2>
          <label htmlFor="sensor-device-select">
            Select sensor (includes recorded sources)
            <select id="sensor-device-select" className="select-control" value={selectedDevice || ""} onChange={(e) => setSelectedDevice(e.target.value)}>
              <option value="">-- Select a device --</option>
              {Object.keys(allData).map(deviceId => (
                <option key={deviceId} value={deviceId}>
                  {deviceId} — {availableDevices.includes(deviceId) ? "Sending data" : "No recent data"}
                </option>
              ))}
            </select>
          </label>
        </section>

        <section className="control-card">
          <h2 className="control-card-title">Session overview</h2>
          <div className="metrics-grid">
            <div className="metric-card"><strong>{availableDevices.length}</strong><span>Sensors sending data</span></div>
            <div className="metric-card"><strong>{spirometerSampleCount}</strong><span>Spirometer readings</span></div>
            <div className="metric-card"><strong>{receivedSampleCount}</strong><span>Sensor data points</span></div>
            <div className="metric-card"><strong>{`${(sessionElapsedMs / 1000).toFixed(1)}s`}</strong><span>Elapsed time</span></div>
            <div className="metric-card"><strong>{sensorStreamReady ? "Ready" : "Waiting"}</strong><span>Sensor stream</span></div>
            <div className="metric-card"><strong>{spirometerVerified ? "Ready" : "Optional"}</strong><span>Spirometer stream</span></div>
            <div className="metric-card"><strong>{controllerStatus?.state || "Waiting"}</strong><span>ESP32 controller</span></div>
            <div className="metric-card"><strong>{controllerStatus?.sensorsOnline ?? "—"}</strong><span>Sensors reported online</span></div>
          </div>
        </section>

        {latestSpirometer && (
          <section className="control-card">
            <h2 className="control-card-title">Latest spirometer</h2>
            <div className="reading-list">
              {isVernier ? (
                <>
                  <div className="reading-row"><span>Analog input</span><strong>{latestSpirometer.voltageV.toFixed(3)} V</strong></div>
                  <div className="reading-row"><span>Flow</span><strong>{latestSpirometer.flowLps === null ? "—" : `${latestSpirometer.flowLps.toFixed(3)} L/s`}</strong></div>
                  <div className="reading-row"><span>Signed volume</span><strong>{latestSpirometer.volumeL === null ? "—" : `${latestSpirometer.volumeL.toFixed(3)} L`}</strong></div>
                </>
              ) : <div className="reading-row"><span>Value</span><strong>{latestSpirometer.value.toFixed(4)}</strong></div>}
              <div className="reading-row"><span>Elapsed</span><strong>{(latestSpirometer.elapsedTime / 1000).toFixed(2)}s</strong></div>
              <div className="reading-row"><span>Captured</span><strong>{new Date(latestSpirometer.timestamp).toLocaleTimeString()}</strong></div>
            </div>
          </section>
        )}

        {latest && (
          <section className="control-card">
            <h2 className="control-card-title">Latest sensor</h2>
            <div className="reading-list">
              <div className="reading-row"><span>Device</span><strong>{selectedDevice}</strong></div>
              <div className="reading-row"><span>Data status</span><strong>{availableDevices.includes(selectedDevice) ? "Sending data" : "No recent data"}</strong></div>
              <div className="reading-row"><span>Elapsed</span><strong>{(latest.elapsedTime / 1000).toFixed(2)}s</strong></div>
              <div className="reading-row"><span>This minute</span><strong>{selectedDevice ? (sensorThisMinuteCount[selectedDevice] || 0) : 0}</strong></div>
              <div className="reading-row"><span>Last minute</span><strong>{selectedDevice ? (sensorLastMinuteCount[selectedDevice] || 0) : 0}</strong></div>
            </div>
          </section>
        )}

        <section className="control-card">
          <h2 className="control-card-title">Export data</h2>
          <div className="download-stack">
            <button type="button" className="btn btn--primary btn--block" onClick={() => downloadCombinedValuesCSV(recordingDataRef.current.sensor, recordingDataRef.current.spirometer)} disabled={receivedSampleCount === 0 && recordingDataRef.current.spirometer.length === 0}>
              Download combined CSV
            </button>
            <button type="button" className="btn btn--secondary btn--block" onClick={() => downloadCSV(recordingDataRef.current.sensor[selectedDevice] || [])} disabled={!selectedDevice || !recordingDataRef.current.sensor[selectedDevice]?.length}>
              Download sensor CSV
            </button>
            <button type="button" className="btn btn--secondary btn--block" onClick={() => downloadCSV(spirometerExport, "spirometer_data.csv")} disabled={spirometerExport.length === 0}>
              Download spirometer CSV
            </button>
          </div>
        </section>
      </aside>

      <section className="sensor-main" aria-label="Live charts">
        <section className="chart-section" aria-label="Combined IMU breathing pattern">
          <header className="chart-section-header">
            <h2>Combined IMU breathing pattern</h2>
            <span>{sensorStreamReady && contributingIMUs
              ? `${contributingIMUs} ${contributingIMUs === 1 ? "IMU" : "IMUs"} contributing`
              : hasBreathingTrace ? "Last readings" : "Waiting for motion"}</span>
          </header>
          {hasBreathingTrace || hasVolumeTrace ? (
            <BreathComparisonChart rows={comparisonRows} hasVolume={hasVolumeTrace} />
          ) : (
            <p className="breathing-placeholder">{sensorStreamReady || isRecording
              ? "Learning the motion pattern. Breathe naturally for a few seconds."
              : "Start the sensor stream to see breathing motion from the connected IMUs."}</p>
          )}
        </section>
        {currentSpirometerData.length > 0 && (
          <section className="chart-section">
            <header className="chart-section-header">
              <h2>Spirometer signal</h2>
              <span>{currentSpirometerData.length} visible readings</span>
            </header>
            {isVernier ? (
              <>
                <Chart data={currentSpirometerData} keys={["flowLps"]} title="Airflow (L/s)" yAxisDomain={['auto', 'auto']} />
                <Chart data={currentSpirometerData} keys={["volumeL"]} title="Signed volume (L)" yAxisDomain={['auto', 'auto']} />
              </>
            ) : <Chart data={currentSpirometerData} keys={["value"]} title="Spirometer values" yAxisDomain={['auto', 'auto']} />}
          </section>
        )}

        {combinedChartData.length > 0 && currentSpirometerData.length > 0 && (
          <section className="chart-section">
            <header className="chart-section-header">
              <h2>Synchronized signal</h2>
              <span>{selectedDevice}</span>
            </header>
            <Chart data={combinedChartData} keys={["spirometerValue"]} title="Spirometer values aligned to sensor time" yAxisDomain={['auto', 'auto']} />
          </section>
        )}

        {currentData.length > 0 && (
          <section className="chart-section">
            <header className="chart-section-header">
              <h2>Motion sensor channels</h2>
              <span>{selectedDevice}</span>
            </header>
            <Chart data={currentData} keys={["accelX", "accelY", "accelZ"]} title="Acceleration (m/s²)" yAxisDomain={['auto', 'auto']} />
            <Chart data={currentData} keys={["gyroX", "gyroY", "gyroZ"]} title="Gyroscope (rad/s)" yAxisDomain={['auto', 'auto']} />
            <Chart data={currentData} keys={["magX", "magY", "magZ"]} title="Magnetometer (μT)" yAxisDomain={['auto', 'auto']} />
          </section>
        )}

        {currentSpirometerData.length === 0 && currentData.length === 0 && (
          <div className="empty-state">
            <div>
              <div className="empty-state-icon" aria-hidden="true">⌁</div>
              <h3>Waiting for live data</h3>
              <p>
                {!selectedDevice ? "Start the sensor stream or connect and zero the spirometer to populate the live charts." :
                 isRecording ? "Recording is active. Incoming data will appear here." :
                 "The selected device has not sent sensor data yet."}
              </p>
            </div>
          </div>
        )}
      </section>
    </main>
  );
};

export default SensorPage;
