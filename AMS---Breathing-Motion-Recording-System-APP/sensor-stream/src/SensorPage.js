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

function prepareCombinedData(allData, spirometerData) {
  const allEntries = [];

  Object.values(allData).forEach(deviceData => {
    deviceData.forEach(entry => {
      allEntries.push({
        ...entry,
        dataType: "sensor"
      });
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
      gyroY: "",
      magX: "",
      magY: "",
      magZ: ""
    });
  });

  allEntries.sort((a, b) => a.timestamp - b.timestamp);
  return allEntries;
}



// --------------------------------
// SEND TO FASTAPI
// --------------------------------
async function saveRecordedInfoToDB(sheetData) {
  try {
    const userInfo = JSON.parse(localStorage.getItem("userInfo"));

    // ⚠️ VALIDATION: Check required fields exist
    if (!userInfo?.PatientId) {
      console.error("❌ ERROR: PatientId not found in localStorage. User must be logged in.");
      alert("ERROR: User information missing. Please log in again.");
      return false;
    }

    if (!userInfo?.TestId) {
      console.error("❌ ERROR: TestId not found. Cannot save without test_id.");
      alert("ERROR: Test ID missing. Please initialize recording properly.");
      return false;
    }

    // ⚠️ VALIDATION: Check data exists
    if (!sheetData || sheetData.length === 0) {
      console.error("❌ ERROR: No data to save.");
      alert("ERROR: No sensor data collected.");
      return false;
    }

    // Separate sensor and spirometer data
    const sensorData = sheetData.filter(row => row.dataType === "sensor");
    const spirometerData = sheetData.filter(row => row.dataType === "spirometer");

    console.log(`📊 Attempting to save: ${sensorData.length} sensor readings, ${spirometerData.length} spirometer readings`);

    const payload = sheetData.map(row => ({
      patient_id: userInfo.PatientId || "",
      test_id: userInfo.TestId || "",
      weight: userInfo.Weight || "",
      height: userInfo.Height || "",
      waist_circumference: userInfo.Waist_circumference || "",
      chest_circumference: userInfo.Chest_circumference || "",
      gender: userInfo.gender || "",
      age: userInfo.age || "",

      moduleID: row.ModuleID || "",
      sensorID: row.SensorID || "",
      dataType: row.dataType || "",
      timestamp: row.timestamp || "",
      elapsedTime: row.elapsedTime || "",

      accelX: row.accelX || 0,
      accelY: row.accelY || 0,
      accelZ: row.accelZ || 0,
      gyroX: row.gyroX || 0,
      gyroY: row.gyroY || 0,
      gyroZ: row.gyroZ || 0,
      magX: row.magX || 0,
      magY: row.magY || 0,
      magZ: row.magZ || 0,

      value: row.value || 0,
      spirometerValue: row.value || 0
    }));

    // Determine backend host
    const backendHost = process.env.REACT_APP_BACKEND_HOST || window.location.hostname || "localhost";
    const backendURL = `http://${backendHost}:8000/recorded-data`;
    
    console.log(`📤 Sending to: ${backendURL}`);
    console.log(`📦 Payload size: ${payload.length} rows`);

    const response = await fetch(backendURL, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(payload)
    });

    const result = await response.json();

    if (!response.ok) {
      console.error("❌ API Error Response:", result);
      console.error("❌ Status:", response.status);
      alert(`Database Save Failed: ${result.detail || result.msg || "Unknown error"}`);
      return false;
    }

    console.log("✅ SUCCESS - ADDED TO DATABASE:", result);
    alert(`✅ Successfully saved ${result.stored} records to database!`);
    return true;

  } catch (err) {
    console.error("❌ DB Save Error:", err);
    console.error("Stack:", err.stack);
    alert(`❌ Error saving to database: ${err.message}`);
    return false;
  }
}



// ---------------- Combined CSV (unchanged, only shifted to after DB save)
// ----------------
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

// ---------------- Chart Component ----------------
function Chart({ data, keys, title, yAxisDomain }) {
  const colors = ["#8884d8", "#82ca9d", "#ff7300", "#0088FE", "#00C49F", "#FFBB28"];

  return (
    <div style={{ marginBottom: "30px", padding: "15px", backgroundColor: "#f8f9fa", borderRadius: "5px" }}>
      <h3 style={{ color: "#495057", marginBottom: "15px" }}>{title}</h3>
      <ResponsiveContainer width="100%" height={250}>
        <LineChart data={data}>
          <CartesianGrid strokeDasharray="3 3" />
          <XAxis
            dataKey="elapsedTime"
            tickFormatter={(ms) => `${(ms / 1000).toFixed(1)}s`}
            label={{ value: "Time (s)", position: "insideBottomRight", offset: -5 }}
          />
          <YAxis domain={yAxisDomain} />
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
  const downloadTracker = useRef({});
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

  useEffect(() => {
    isRecordingRef.current = isRecording;
  }, [isRecording]);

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
                    setRecordingData(prev => ({
                      ...prev,
                      spirometer: [...prev.spirometer, spirometerEntry]
                    }));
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
    if (!spirometerVerified || !sensorStreamReady) {
      alert("Cannot start recording: both spirometer and sensor streams must be verified first.");
      return;
    }
    setIsRecording(true);
    setRecordingData({ sensor: {}, spirometer: [] });
    setConnectionStatus("Recording...");
    latestSpirometerTimestampRef.current = Date.now();
  };

  const stopRecording = async () => {
    setIsRecording(false);
    setConnectionStatus(spirometerVerified ? "Spirometer Verified" : "Disconnected");

    if (Object.keys(recordingData.sensor).length === 0 && recordingData.spirometer.length === 0) return;

    const hasSensorData = Object.values(recordingData.sensor).some(deviceRows => deviceRows.length > 0);
    const hasSpirometerData = recordingData.spirometer.length > 0;

    if (!hasSensorData || !hasSpirometerData) {
      alert("Invalid recording: both sensor and spirometer readings are required for a valid result.");
      return;
    }

    const timestamp = new Date().toISOString().replace(/[:.]/g, "-");

    // STEP 1: Merge Sensor + Spirometer
    const preparedData = prepareCombinedData(recordingData.sensor, recordingData.spirometer);

    // STEP 2: Store in backend DB
    const dbSaved = await saveRecordedInfoToDB(preparedData);

    // STEP 3: Download CSV only if DB success
    if (dbSaved) {
      downloadCombinedValuesCSV(recordingData.sensor, recordingData.spirometer, `recording_${timestamp}.csv`);
    } else {
      alert("❌ Data NOT saved to database. CSV not downloaded.");
    }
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
            setConnectionStatus("Connected to Sensor + Spirometer");
          } else {
            setConnectionStatus("Sensor Connected - Waiting for Spirometer");
          }
          ws.send(JSON.stringify({ deviceId: "viewer" }));
        };

        ws.onmessage = (event) => {
          try {
            const parsed = JSON.parse(event.data);
            
            if (parsed.accel && parsed.gyro && parsed.mag && 
                parsed.sensorId && parsed.mac && parsed.moduleId) {

              const deviceId = `${parsed.moduleId}_${parsed.sensorId}_${parsed.mac}`;
              const elapsedTime = Date.now() - syncStartTime;

              setAvailableDevices(prev => {
                if (!prev.includes(deviceId)) {
                  return [...prev, deviceId];
                }
                return prev;
              });

              const newEntry = {
                ModuleID: parsed.moduleId,
                SensorID: parsed.sensorId,
                timestamp: syncStartTime + elapsedTime,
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
                const newData = [...oldData, newEntry];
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
              if (isRecording) {
                setRecordingData(prev => ({
                  ...prev,
                  sensor: {
                    ...prev.sensor,
                    [deviceId]: [...(prev.sensor[deviceId] || []), newEntry]
                  }
                }));
              }
              
              if (!selectedDevice || deviceId === selectedDevice) {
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
      setConnectionStatus("Sensor Ready - Waiting for Spirometer");
    } else if (!sensorStreamReady && spirometerVerified) {
      setConnectionStatus("Spirometer Ready - Waiting for Sensor");
    }
  }, [sensorStreamReady, spirometerVerified, isRecording]);

  const currentData = (allData[selectedDevice] || []).slice(-MAX_POINTS);
  const currentSpirometerData = spirometerData.slice(-MAX_POINTS);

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

  return (
    <div style={{ display: "flex", height: "100vh", fontFamily: 'Arial, sans-serif' }}>
      {/* Left Panel */}
      <div style={{ width: "30%", padding: "20px", borderRight: "1px solid #ccc", overflowY: "auto", backgroundColor: "#f8f9fa" }}>
        <h1 style={{ color: "#333", marginBottom: "20px" }}>Spirometer + Sensor Data</h1>

        {/* Connection Status */}
        <div style={{ marginBottom: "20px", padding: "10px", borderRadius: "5px", 
                     backgroundColor: connectionStatus.includes("Connected") || connectionStatus.includes("Recording") ? 
                     (connectionStatus.includes("Recording") ? "#fff3cd" : "#d4edda") : "#f8d7da",
                     color: connectionStatus.includes("Connected") || connectionStatus.includes("Recording") ? 
                     (connectionStatus.includes("Recording") ? "#856404" : "#155724") : "#721c24" }}>
          <strong>Status:</strong> {connectionStatus}
          {isRecording && <div style={{color: "#ff6b00", fontWeight: "bold"}}>● RECORDING</div>}
          {syncStartTime && <div><strong>Sync Time:</strong> {new Date(syncStartTime).toLocaleTimeString()}</div>}
        </div>

        {/* Recording Controls */}
        <div style={{ marginBottom: "20px", display: "flex", gap: "10px" }}>
          <button
            onClick={startRecording}
            disabled={isRecording || !syncStartTime || !spirometerVerified || !sensorStreamReady}
            style={{ 
              flex: 1, 
              padding: "12px", 
              backgroundColor: isRecording ? "#6c757d" : "#28a745", 
              color: "#fff", 
              border: "none", 
              borderRadius: "5px", 
              cursor: isRecording ? "not-allowed" : "pointer" 
            }}
          >
            ⏺️ Start Recording
          </button>
          <button
            onClick={stopRecording}
            disabled={!isRecording}
            style={{ 
              flex: 1, 
              padding: "12px", 
              backgroundColor: !isRecording ? "#6c757d" : "#dc3545", 
              color: "#fff", 
              border: "none", 
              borderRadius: "5px", 
              cursor: !isRecording ? "not-allowed" : "pointer" 
            }}
          >
            ⏹️ Stop Recording
          </button>
        </div>

        {/* Serial Connection Buttons */}
        <div style={{ marginBottom: "20px" }}>
          {!serialPort ? (
            <button
              onClick={connectSerial}
              disabled={isRecording}
              style={{ 
                width: "100%", 
                padding: "12px", 
                backgroundColor: isRecording ? "#6c757d" : "#17a2b8", 
                color: "#fff", 
                border: "none", 
                borderRadius: "5px", 
                cursor: isRecording ? "not-allowed" : "pointer" 
              }}
            >
              🔌 Connect to Spirometer (Serial)
            </button>
          ) : (
            <button
              onClick={disconnectSerial}
              disabled={isRecording}
              style={{ 
                width: "100%", 
                padding: "12px", 
                backgroundColor: isRecording ? "#6c757d" : "#dc3545", 
                color: "#fff", 
                border: "none", 
                borderRadius: "5px", 
                cursor: isRecording ? "not-allowed" : "pointer" 
              }}
            >
              🔌 Disconnect Spirometer
            </button>
          )}
        </div>

        {/* Device Selection */}
        <div style={{ marginBottom: "20px" }}>
          <label>
            <strong>Select Sensor Device:</strong>
            <select
              value={selectedDevice || ""}
              onChange={(e) => setSelectedDevice(e.target.value)}
              style={{ width: "100%", marginTop: "10px", padding: "8px", borderRadius: "4px", border: "1px solid #ccc" }}
            >
              <option value="">-- Select a device --</option>
              {availableDevices.map(deviceId => (
                <option key={deviceId} value={deviceId}>{deviceId}</option>
              ))}
            </select>
          </label>
        </div>

        {/* Statistics */}
        <div style={{ marginBottom: "20px", padding: "10px", backgroundColor: "#e9ecef", borderRadius: "5px" }}>
          <strong>Detected Devices:</strong> {availableDevices.length}
          <br />
          <strong>Sensor Stream:</strong> {sensorStreamReady ? "✅ Verified" : "⚠︎ Waiting"}
          <br />
          <strong>Spirometer Stream:</strong> {spirometerVerified ? "✅ Verified" : "⚠︎ Waiting"}
          <br />
          <strong>Spirometer Readings:</strong> {spirometerData.length}
          <br />
          <strong>Sensor Data Points:</strong>
          {Object.entries(allData).reduce((sum, [_, data]) => sum + data.length, 0)}
          <br />
          <strong>Recording Duration:</strong> {isRecording ? "Active" : "Inactive"}
          <br />
          <strong>Total Elapsed Time:</strong> {spirometerData.length > 0 ? (spirometerData[spirometerData.length - 1]?.elapsedTime / 1000).toFixed(1) + "s" : "0s"}
        </div>

        {/* Spirometer Data */}
        {latestSpirometer && (
          <>
            <h3 style={{ color: "#495057", borderBottom: "2px solid #dc3545", paddingBottom: "5px" }}>
              Spirometer Data
            </h3>
            <div style={{ marginBottom: "15px", padding: "10px", backgroundColor: "white", borderRadius: "5px", border: "1px solid #dee2e6" }}>
              <p><strong>Value:</strong> {latestSpirometer.value.toFixed(4)}</p>
              <p><strong>Elapsed Time:</strong> {(latestSpirometer.elapsedTime / 1000).toFixed(2)}s</p>
              <p><strong>Absolute Time:</strong> {new Date(latestSpirometer.timestamp).toLocaleTimeString()}</p>
            </div>
          </>
        )}

        {/* Sensor Data */}
        {latest && (
          <>
            <h3 style={{ color: "#495057", borderBottom: "2px solid #007bff", paddingBottom: "5px" }}>
              Sensor Data
            </h3>
            <div style={{ padding: "10px", backgroundColor: "white", borderRadius: "5px", border: "1px solid #dee2e6", marginBottom: "10px" }}>
              <p><strong>Device:</strong> {selectedDevice}</p>
              <p><strong>Elapsed Time:</strong> {(latest.elapsedTime / 1000).toFixed(2)}s</p>
              <p><strong>Absolute Time:</strong> {new Date(latest.timestamp).toLocaleTimeString()}</p>
              <p><strong>Sensor Values This Minute:</strong> {selectedDevice ? (sensorThisMinuteCount[selectedDevice] || 0) : 0}</p>
              <p><strong>Sensor Values (Last Minute):</strong> {selectedDevice ? (sensorLastMinuteCount[selectedDevice] || 0) : 0}</p>
            </div>
          </>
        )}

        {/* Action Buttons */}
        <div style={{ marginTop: "20px" }}>
          <button
            onClick={() => downloadCombinedValuesCSV(allData, spirometerData)}
            disabled={Object.values(allData).flat().length === 0 && spirometerData.length === 0}
            style={{ width: "100%", marginBottom: "10px", padding: "12px", backgroundColor: "#28a745", 
                     color: "#fff", border: "none", borderRadius: "5px", cursor: "pointer" }}
          >
            📥 Download Combined Data (CSV)
          </button>

          <button
            onClick={() => downloadCSV(allData[selectedDevice] || [])}
            disabled={!selectedDevice || !allData[selectedDevice] || allData[selectedDevice].length === 0}
            style={{ width: "100%", marginBottom: "10px", padding: "12px", backgroundColor: "#007bff", 
                     color: "#fff", border: "none", borderRadius: "5px", cursor: "pointer" }}
          >
            📊 Download Sensor Data (CSV)
          </button>

          <button
            onClick={() => downloadCSV(spirometerData)}
            disabled={spirometerData.length === 0}
            style={{ width: "100%", padding: "12px", backgroundColor: "#dc3545", 
                     color: "#fff", border: "none", borderRadius: "5px", cursor: "pointer" }}
          >
            💨 Download Spirometer Data (CSV)
          </button>
        </div>
      </div>

      {/* Right Panel - Charts */}
      <div style={{ width: "70%", padding: "20px", overflowY: "auto", backgroundColor: "white" }}>
        {/* Spirometer Chart */}
        {currentSpirometerData.length > 0 && (
          <>
            <h2 style={{ color: "#333", marginBottom: "20px" }}>Spirometer Data</h2>
            <Chart data={currentSpirometerData} keys={["value"]} title="Spirometer Values" yAxisDomain={['auto', 'auto']} />
          </>
        )}

        {/* Combined Spirometer + Sensor Chart */}
        {combinedChartData.length > 0 && currentSpirometerData.length > 0 && (
          <>
            <h2 style={{ color: "#333", marginBottom: "20px", marginTop: "40px" }}>Combined Data - {selectedDevice}</h2>
            <Chart data={combinedChartData} keys={["spirometerValue"]} title="Spirometer Values with Sensor Data" yAxisDomain={['auto', 'auto']} />
          </>
        )}

        {/* Sensor Charts */}
        {currentData.length > 0 && (
          <>
            <h2 style={{ color: "#333", marginBottom: "20px", marginTop: "40px" }}>Sensor Data - {selectedDevice}</h2>
            <Chart data={currentData} keys={["accelX", "accelY", "accelZ"]} title="Acceleration (m/s²)" yAxisDomain={['auto', 'auto']} />
            <Chart data={currentData} keys={["gyroX", "gyroY", "gyroZ"]} title="Gyroscope (rad/s)" yAxisDomain={['auto', 'auto']} />
            <Chart data={currentData} keys={["magX", "magY", "magZ"]} title="Magnetometer (μT)" yAxisDomain={['auto', 'auto']} />
          </>
        )}

        {currentSpirometerData.length === 0 && currentData.length === 0 && (
          <div style={{ textAlign: "center", padding: "40px", color: "#6c757d" }}>
            <h3>No data available</h3>
            <p>
              {!selectedDevice ? "⏳ Waiting for sensor data..." : 
               isRecording ? "Recording in progress..." : 
               "No sensor or spirometer data received yet"}
            </p>
          </div>
        )}
      </div>
    </div>
  );
};

export default SensorPage;
