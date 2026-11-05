import React, { useEffect, useState, useRef } from "react";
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
    "spirometerValue"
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
        entry.timestamp || "",
        entry.elapsedTime || "",
        entry.accelX || "",
        entry.accelY || "",
        entry.accelZ || "",
        entry.gyroX || "",
        entry.gyroY || "",
        entry.gyroZ || "",
        entry.magX || "",
        entry.magY || "",
        entry.magZ || "",
        entry.value || "",
        entry.value || ""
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
  const [spirometerData, setSpirometerData] = useState([]);
  const [selectedDevice, setSelectedDevice] = useState(null);
  const [latest, setLatest] = useState(null);
  const [latestSpirometer, setLatestSpirometer] = useState(null);
  const [syncStartTime, setSyncStartTime] = useState(null);
  const [connectionStatus, setConnectionStatus] = useState("Disconnected");
  const [availableDevices, setAvailableDevices] = useState([]);
  const [serialPort, setSerialPort] = useState(null);
  const [reader, setReader] = useState(null);
  const [spirometerVerified, setSpirometerVerified] = useState(false);
  const [sensorStreamReady, setSensorStreamReady] = useState(false);
  const [isRecording, setIsRecording] = useState(false);
  const [recordingData, setRecordingData] = useState({ sensor: {}, spirometer: [] });
  const [sensorLastMinuteCount, setSensorLastMinuteCount] = useState({});
  const [sensorThisMinuteCount, setSensorThisMinuteCount] = useState({});
  const [controllerStatus, setControllerStatus] = useState(null);
  const [commandPending, setCommandPending] = useState(null);
  const sensorTimestampsRef = useRef({});
  const lastMinuteUpdateTimeRef = useRef({});
  const currentMinuteRef = useRef({});
  const MAX_POINTS = 100;
  const wsRef = useRef(null);
  const readerRef = useRef(null);
  const serialReadingActive = useRef(false);
  const spirometerVerifiedRef = useRef(false);
  const latestSpirometerTimestampRef = useRef(0);
  const isRecordingRef = useRef(false);
  const spirometerStartTimeRef = useRef(null);
  const serialBufferRef = useRef("");
  const unknownSpirometerLineCountRef = useRef(0);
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
  }, [selectedDevice]);

  useEffect(() => {
    recordingDataRef.current = recordingData;
  }, [recordingData]);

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

  // Connect to Serial Port
  const connectSerial = async () => {
    try {
      if (!navigator.serial) {
        alert("Web Serial API not supported in this browser. Use Chrome or Edge.");
        return;
      }

      const port = await navigator.serial.requestPort();
      await port.open({ baudRate: 115200 });
      
      setSerialPort(port);
      setSpirometerVerified(false);
      setConnectionStatus("Serial Open - Waiting for Spirometer Data");

      const syncTime = syncStartTime || Date.now();
      if (!syncStartTime) {
        setSyncStartTime(syncTime);
      }
      spirometerStartTimeRef.current = syncTime;
      serialBufferRef.current = "";

      const newReader = port.readable.getReader();
      setReader(newReader);
      readerRef.current = newReader;

      // Start reading data
      readSerialData(newReader);

    } catch (error) {
      console.error("Serial error:", error);
      setConnectionStatus("Serial Error");
    }
  };

  const buildSpirometerEntry = (line, baseStartTime) => {
    if (!line || !line.trim() || !baseStartTime) return null;

    const cleanLine = line.replace(/\0/g, "").trim();
    if (!cleanLine) return null;

    const fallbackElapsed = Math.max(0, Date.now() - baseStartTime);

    try {
      // Format example: "<value>,<elapsedTime>" (elapsed time may be missing)
      if (cleanLine.includes(',')) {
        const parts = cleanLine.split(',').map(p => p.trim());
        if (parts.length >= 1) {
          const parsedValue = parseFloat(parts[0]);
          const parsedElapsedTime = parts.length >= 2 ? parseFloat(parts[1]) : fallbackElapsed;
          if (!isNaN(parsedValue) && !isNaN(parsedElapsedTime)) {
            return {
              value: parsedValue,
              elapsedTime: parsedElapsedTime,
              timestamp: baseStartTime + parsedElapsedTime
            };
          }
        }
      } else {
        // Format example: JSON payload from MCU or bridge service
        if (cleanLine.startsWith('{') || cleanLine.startsWith('[')) {
          const parsed = JSON.parse(cleanLine);

          if (parsed?.spirometer) {
            const spirometerValue = Number(parsed.spirometer.value ?? parsed.spirometer.flow ?? parsed.spirometer.spirometerValue);
            const et = Number(parsed.spirometer.elapsedTime ?? parsed.spirometer.elapsed ?? parsed.spirometer.time ?? fallbackElapsed);
            if (!isNaN(spirometerValue) && !isNaN(et)) {
              return { value: spirometerValue, elapsedTime: et, timestamp: baseStartTime + et };
            }
          }

          const rootValue = Number(parsed?.value ?? parsed?.flow ?? parsed?.spirometerValue);
          const rootElapsed = Number(parsed?.elapsedTime ?? parsed?.elapsed ?? parsed?.time ?? fallbackElapsed);
          if (!isNaN(rootValue) && !isNaN(rootElapsed)) {
            return { value: rootValue, elapsedTime: rootElapsed, timestamp: baseStartTime + rootElapsed };
          }
        }

        // Format example: plain numeric line "0.8421"
        const numericValue = parseFloat(cleanLine);
        if (!isNaN(numericValue)) {
          return { value: numericValue, elapsedTime: fallbackElapsed, timestamp: baseStartTime + fallbackElapsed };
        }
      }
    } catch (e) {
      // Silent fail for non-spirometer data
    }
    return null;
  };

  const readSerialData = async (reader) => {
    serialReadingActive.current = true;
    
    try {
      while (serialReadingActive.current && reader) {
        try {
          const { value, done } = await reader.read();
          if (done) break;
          
          const text = new TextDecoder().decode(value);
          serialBufferRef.current += text;
          const lines = serialBufferRef.current.split('\n');
          serialBufferRef.current = lines.pop() || "";
          
          for (const line of lines) {
            if (line.trim()) {
              try {
                const spirometerEntry = buildSpirometerEntry(line.trim(), spirometerStartTimeRef.current);

                if (spirometerEntry) {
                  latestSpirometerTimestampRef.current = Date.now();

                  if (!spirometerVerifiedRef.current) {
                    setSpirometerVerified(true);
                    console.log("✅ Spirometer verified - valid data received");
                  }

                  setSpirometerData(prev => [...prev, spirometerEntry].slice(-MAX_POINTS * 2));
                  setLatestSpirometer(spirometerEntry);

                  if (isRecordingRef.current) {
                    setRecordingData(prev => {
                      const next = {
                        ...prev,
                        spirometer: [...prev.spirometer, spirometerEntry]
                      };
                      recordingDataRef.current = next;
                      return next;
                    });
                  }
                } else if (unknownSpirometerLineCountRef.current < 5) {
                  unknownSpirometerLineCountRef.current += 1;
                  console.warn("Unrecognized spirometer payload:", line.trim());
                }
              } catch (e) {
                console.log("Error processing spirometer line:", line.trim());
              }
            }
          }
        } catch (readError) {
          console.error("Read error:", readError);
          break;
        }
      }
    } catch (error) {
      console.error("Serial reading error:", error);
    } finally {
      if (reader) reader.releaseLock();
    }
  };

  const disconnectSerial = async () => {
    serialReadingActive.current = false;
    
    if (reader) {
      await reader.cancel();
      setReader(null);
      readerRef.current = null;
    }
    if (serialPort) {
      await serialPort.close();
      setSerialPort(null);
    }
    serialBufferRef.current = "";
    spirometerStartTimeRef.current = null;
    setSpirometerVerified(false);
    setConnectionStatus("Disconnected");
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
    setRecordingData(emptyRecording);
    setConnectionStatus("Starting sensor session...");
    latestSpirometerTimestampRef.current = Date.now();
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
          try {
            const parsed = JSON.parse(event.data);

            if (parsed.type === "controllerStatus") {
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
            
            if (parsed.type === "sensorSample" && parsed.accel && parsed.gyro && parsed.mag &&
                parsed.sensorId !== undefined && parsed.mac && parsed.moduleId) {

              const deviceId = `${parsed.moduleId}_${parsed.sensorId}_${parsed.mac}`;
              const elapsedTime = Number(parsed.timestampUs) / 1000;

              if (sensorSessionIdRef.current !== parsed.sessionId) {
                sensorSessionIdRef.current = parsed.sessionId;
                sensorSessionEpochRef.current = Date.now() - elapsedTime;
              }
              const wallTimestamp = (sensorSessionEpochRef.current || Date.now()) + elapsedTime;

              setAvailableDevices(prev => {
                if (!prev.includes(deviceId)) {
                  return [...prev, deviceId];
                }
                return prev;
              });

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

              setSensorStreamReady(true);

              setAllData(prev => {
                const oldData = prev[deviceId] || [];
                const newData = [...oldData, newEntry].slice(-MAX_POINTS * 20);
                return { ...prev, [deviceId]: newData };
              });

              // Track last-minute and this-minute counts per device
              const now = Date.now();
              const currentMinute = Math.floor(elapsedTime / 60000);
              
              // Initialize tracking for this device if needed
              if (!sensorTimestampsRef.current[deviceId]) {
                sensorTimestampsRef.current[deviceId] = [];
                lastMinuteUpdateTimeRef.current[deviceId] = elapsedTime;
                currentMinuteRef.current[deviceId] = currentMinute;
              }
              
              // Check if minute boundary crossed (reset this-minute count)
              if (currentMinuteRef.current[deviceId] !== currentMinute) {
                currentMinuteRef.current[deviceId] = currentMinute;
                setSensorThisMinuteCount(prev => ({
                  ...prev,
                  [deviceId]: 1
                }));
              } else {
                // Same minute, increment this-minute count
                setSensorThisMinuteCount(prev => ({
                  ...prev,
                  [deviceId]: (prev[deviceId] || 0) + 1
                }));
              }
              
              // Update last-minute count only if 60000ms (60 seconds) of elapsed time has passed since last update
              sensorTimestampsRef.current[deviceId].push(now);
              sensorTimestampsRef.current[deviceId] = sensorTimestampsRef.current[deviceId].filter(ts => now - ts < 60000);
              
              if (elapsedTime - (lastMinuteUpdateTimeRef.current[deviceId] || elapsedTime) >= 60000) {
                setSensorLastMinuteCount(prev => ({
                  ...prev,
                  [deviceId]: sensorTimestampsRef.current[deviceId].length
                }));
                lastMinuteUpdateTimeRef.current[deviceId] = elapsedTime;
              }

              // Store in recording data if recording is active
              if (isRecordingRef.current) {
                setRecordingData(prev => {
                  const next = {
                    ...prev,
                    sensor: {
                      ...prev.sensor,
                      [deviceId]: [...(prev.sensor[deviceId] || []), newEntry]
                    }
                  };
                  recordingDataRef.current = next;
                  return next;
                });
              }
              
              if (!selectedDeviceRef.current || deviceId === selectedDeviceRef.current) {
                setLatest(newEntry);
              }
            }
          } catch (e) {
            console.error("WebSocket parse error:", e);
          }
        };

        ws.onerror = (error) => {
          setSensorStreamReady(false);
          setConnectionStatus("WebSocket Error");
        };

        ws.onclose = () => {
          setSensorStreamReady(false);
          setConnectionStatus("WebSocket Closed");
        };

        return () => {
          if (ws.readyState === WebSocket.OPEN) {
            ws.close();
          }
        };
      } catch (error) {
        console.error("WebSocket connection failed:", error);
        setConnectionStatus("WebSocket Failed");
      }
    };

    connectWebSocket();

    return () => {
      if (wsRef.current) {
        wsRef.current.close();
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
  const currentSpirometerData = spirometerData.slice(-MAX_POINTS);
  const latestSensorElapsedMs = Object.values(allData).reduce((latestElapsed, deviceData) => {
    const lastEntry = deviceData[deviceData.length - 1];
    return Math.max(latestElapsed, Number(lastEntry?.elapsedTime) || 0);
  }, 0);
  const sessionElapsedMs = spirometerData.length > 0
    ? Number(spirometerData[spirometerData.length - 1]?.elapsedTime) || 0
    : latestSensorElapsedMs;

  // Combined data for spirometer chart with sensor data
  const combinedChartData = currentData.map(sensorEntry => {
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
        </section>

        <section className="control-card device-select">
          <h2 className="control-card-title">Sensor device</h2>
          <label htmlFor="sensor-device-select">
            Select live source
            <select id="sensor-device-select" className="select-control" value={selectedDevice || ""} onChange={(e) => setSelectedDevice(e.target.value)}>
              <option value="">-- Select a device --</option>
              {availableDevices.map(deviceId => (
                <option key={deviceId} value={deviceId}>{deviceId}</option>
              ))}
            </select>
          </label>
        </section>

        <section className="control-card">
          <h2 className="control-card-title">Session overview</h2>
          <div className="metrics-grid">
            <div className="metric-card"><strong>{availableDevices.length}</strong><span>Detected devices</span></div>
            <div className="metric-card"><strong>{spirometerData.length}</strong><span>Spirometer readings</span></div>
            <div className="metric-card"><strong>{Object.entries(allData).reduce((sum, [_, data]) => sum + data.length, 0)}</strong><span>Sensor data points</span></div>
            <div className="metric-card"><strong>{`${(sessionElapsedMs / 1000).toFixed(1)}s`}</strong><span>Elapsed time</span></div>
            <div className="metric-card"><strong>{sensorStreamReady ? "Ready" : "Waiting"}</strong><span>Sensor stream</span></div>
            <div className="metric-card"><strong>{spirometerVerified ? "Ready" : "Optional"}</strong><span>Spirometer stream</span></div>
            <div className="metric-card"><strong>{controllerStatus?.state || "Waiting"}</strong><span>ESP32 controller</span></div>
            <div className="metric-card"><strong>{controllerStatus?.sensorsOnline ?? 0}</strong><span>Sensors online</span></div>
          </div>
        </section>

        {latestSpirometer && (
          <section className="control-card">
            <h2 className="control-card-title">Latest spirometer</h2>
            <div className="reading-list">
              <div className="reading-row"><span>Value</span><strong>{latestSpirometer.value.toFixed(4)}</strong></div>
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
              <div className="reading-row"><span>Elapsed</span><strong>{(latest.elapsedTime / 1000).toFixed(2)}s</strong></div>
              <div className="reading-row"><span>This minute</span><strong>{selectedDevice ? (sensorThisMinuteCount[selectedDevice] || 0) : 0}</strong></div>
              <div className="reading-row"><span>Last minute</span><strong>{selectedDevice ? (sensorLastMinuteCount[selectedDevice] || 0) : 0}</strong></div>
            </div>
          </section>
        )}

        <section className="control-card">
          <h2 className="control-card-title">Export data</h2>
          <div className="download-stack">
            <button type="button" className="btn btn--primary btn--block" onClick={() => downloadCombinedValuesCSV(allData, spirometerData)} disabled={Object.values(allData).flat().length === 0 && spirometerData.length === 0}>
              Download combined CSV
            </button>
            <button type="button" className="btn btn--secondary btn--block" onClick={() => downloadCSV(allData[selectedDevice] || [])} disabled={!selectedDevice || !allData[selectedDevice] || allData[selectedDevice].length === 0}>
              Download sensor CSV
            </button>
            <button type="button" className="btn btn--secondary btn--block" onClick={() => downloadCSV(spirometerData)} disabled={spirometerData.length === 0}>
              Download spirometer CSV
            </button>
          </div>
        </section>
      </aside>

      <section className="sensor-main" aria-label="Live charts">
        {currentSpirometerData.length > 0 && (
          <section className="chart-section">
            <header className="chart-section-header">
              <h2>Spirometer signal</h2>
              <span>{currentSpirometerData.length} visible readings</span>
            </header>
            <Chart data={currentSpirometerData} keys={["value"]} title="Spirometer values" yAxisDomain={['auto', 'auto']} />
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
                {!selectedDevice ? "Start the sensor stream to populate the live charts. A spirometer is optional." :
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
