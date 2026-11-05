import React, { useEffect, useRef, useState } from "react";
import { Link } from "react-router-dom";

const DEFAULT_BACKEND_HOST = "192.168.135.69";
const WAIT_BETWEEN_CHECKS_MS = 1500;
const MAX_NETWORK_CHECKS = 20;

const sleep = (milliseconds) => new Promise(resolve => setTimeout(resolve, milliseconds));

function WifiSetupPage() {
  const [ssid, setSsid] = useState("");
  const [password, setPassword] = useState("");
  const [showPassword, setShowPassword] = useState(false);
  const [backendHost, setBackendHost] = useState(DEFAULT_BACKEND_HOST);
  const [backendPort, setBackendPort] = useState("8000");
  const [serialPort, setSerialPort] = useState(null);
  const [phase, setPhase] = useState("idle");
  const [statusText, setStatusText] = useState("Connect the ESP32 with its USB cable to begin.");
  const [deviceReply, setDeviceReply] = useState("");
  const [error, setError] = useState("");

  const readerRef = useRef(null);
  const serialPortRef = useRef(null);
  const readBufferRef = useRef("");
  const backendConnectedRef = useRef(false);
  const mountedRef = useRef(true);

  const serialSupported = typeof navigator !== "undefined" && "serial" in navigator;

  const setReply = (line) => {
    if (!line || /^(CTRL|WEB queued=)/.test(line)) return;
    setDeviceReply(prev => [...prev.split("\n").filter(Boolean).slice(-7), line].join("\n"));
  };

  const processDeviceLine = (rawLine) => {
    const line = Array.from(rawLine)
      .filter(character => character === "\t" || character.charCodeAt(0) >= 32)
      .join("")
      .trim();
    if (!line) return;

    if (/^(WIFI|SERVER|NETWORK|WEB socket)/.test(line)) {
      setReply(line);
    }

    if (line.includes("WIFI result=FAILED") || line.includes("WIFI result=INVALID")) {
      setPhase("error");
      setError("The ESP32 rejected the Wi-Fi settings.");
      setStatusText("Wi-Fi settings were not saved.");
    } else if (line.includes("WIFI result=OK")) {
      setPhase("credentials-saved");
      setStatusText("Credentials saved. Connecting the ESP32 to Wi-Fi...");
    } else if (line.includes("SERVER result=FAILED") || line.includes("SERVER result=INVALID")) {
      setPhase("error");
      setError("The ESP32 rejected the backend address.");
      setStatusText("Backend settings were not saved.");
    } else if (line.startsWith("NETWORK ")) {
      const hasIpAddress = !line.includes("ip=<disconnected>");
      const backendConnected = line.includes("connected=1");

      if (backendConnected) {
        backendConnectedRef.current = true;
        setPassword("");
        setPhase("complete");
        setStatusText("Setup complete. The ESP32 is connected to Wi-Fi and BreathTrack.");
      } else if (hasIpAddress) {
        setPhase("wifi-connected");
        setStatusText("Wi-Fi connected. Waiting for the BreathTrack backend...");
      }
    }
  };

  const readSerial = async (port) => {
    const decoder = new TextDecoder();
    const reader = port.readable.getReader();
    readerRef.current = reader;

    try {
      while (mountedRef.current) {
        const { value, done } = await reader.read();
        if (done) break;

        readBufferRef.current += decoder.decode(value, { stream: true });
        const lines = readBufferRef.current.split(/\r?\n/);
        readBufferRef.current = lines.pop() || "";
        lines.forEach(processDeviceLine);
      }
    } catch (readError) {
      if (mountedRef.current && readError?.name !== "NetworkError") {
        setError(`Serial read failed: ${readError.message}`);
        setPhase("error");
      }
    } finally {
      reader.releaseLock();
      if (readerRef.current === reader) readerRef.current = null;
    }
  };

  const writeCommand = async (port, command) => {
    const writer = port.writable.getWriter();
    try {
      await writer.write(new TextEncoder().encode(`${command}\n`));
    } finally {
      writer.releaseLock();
    }
  };

  const connectUsb = async () => {
    setError("");

    if (!serialSupported) {
      setPhase("error");
      setError("Web Serial is not available. Open this page in desktop Chrome or Edge.");
      return;
    }

    try {
      const port = await navigator.serial.requestPort();
      await port.open({ baudRate: 115200 });
      serialPortRef.current = port;
      setSerialPort(port);
      setPhase("usb-connected");
      setStatusText("USB connected. Enter the Wi-Fi settings below.");
      setDeviceReply("");
      readBufferRef.current = "";
      readSerial(port);

      // Opening an ESP32 serial port can reset the board. Let it finish booting.
      await sleep(1800);
      await writeCommand(port, "network");
    } catch (connectError) {
      if (connectError?.name === "NotFoundError") {
        setStatusText("No serial device was selected.");
        return;
      }
      setPhase("error");
      setError(`Could not open the ESP32 serial port: ${connectError.message}`);
    }
  };

  const disconnectUsb = async () => {
    try {
      if (readerRef.current) await readerRef.current.cancel();
      if (serialPort?.readable?.locked) await sleep(50);
      if (serialPort) await serialPort.close();
    } catch (disconnectError) {
      setError(`Could not close the serial port: ${disconnectError.message}`);
    } finally {
      serialPortRef.current = null;
      setSerialPort(null);
      backendConnectedRef.current = false;
      setPhase("idle");
      setStatusText("Connect the ESP32 with its USB cable to begin.");
    }
  };

  const saveAndConnect = async (event) => {
    event.preventDefault();
    setError("");

    const trimmedSsid = ssid.trim();
    const trimmedHost = backendHost.trim();
    const numericPort = Number(backendPort);

    if (!serialPort) {
      setError("Connect the ESP32 over USB first.");
      return;
    }
    if (!trimmedSsid) {
      setError("Enter the Wi-Fi name (SSID).");
      return;
    }
    if (!password) {
      setError("Enter the Wi-Fi password.");
      return;
    }
    if (trimmedSsid.includes("|")) {
      setError("The Wi-Fi name cannot contain the | character.");
      return;
    }
    if (!trimmedHost || /\s/.test(trimmedHost)) {
      setError("Enter a valid backend IP address or hostname.");
      return;
    }
    if (!Number.isInteger(numericPort) || numericPort < 1 || numericPort > 65535) {
      setError("Backend port must be between 1 and 65535.");
      return;
    }

    try {
      backendConnectedRef.current = false;
      setDeviceReply("");
      setPhase("sending");
      setStatusText("Sending settings directly to the ESP32...");

      await writeCommand(serialPort, `wifi ${trimmedSsid}|${password}`);
      await sleep(500);
      await writeCommand(serialPort, `server ${trimmedHost} ${numericPort}`);

      for (let attempt = 0; attempt < MAX_NETWORK_CHECKS; attempt += 1) {
        await sleep(WAIT_BETWEEN_CHECKS_MS);
        await writeCommand(serialPort, "network");
        if (backendConnectedRef.current) return;
      }

      setPhase("waiting");
      setStatusText("Settings are saved, but the backend has not connected yet. Check the Wi-Fi password, server address, and Windows firewall.");
    } catch (sendError) {
      setPhase("error");
      setError(`Could not send settings to the ESP32: ${sendError.message}`);
    }
  };

  useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
      if (readerRef.current) readerRef.current.cancel().catch(() => {});
      if (serialPortRef.current) serialPortRef.current.close().catch(() => {});
    };
  }, []);

  const stepState = (step) => {
    const order = ["idle", "usb-connected", "sending", "credentials-saved", "wifi-connected", "complete"];
    const currentIndex = order.indexOf(phase);
    const stepIndex = order.indexOf(step);
    if (phase === "error" || phase === "waiting") return stepIndex === 0 ? "done" : "";
    if (currentIndex > stepIndex) return "done";
    if (currentIndex === stepIndex) return "active";
    return "";
  };

  return (
    <main className="page-shell wifi-setup-page">
      <div className="page-container wifi-setup-container">
        <header className="page-header wifi-setup-header">
          <div>
            <p className="eyebrow">Device commissioning</p>
            <h1>Connect ESP32 to Wi-Fi</h1>
            <p>Test the credential flow over USB now. The mobile app will replace this USB step with Bluetooth later.</p>
          </div>
          <div className={`setup-state setup-state--${phase}`}>
            <span className="status-dot" aria-hidden="true" />
            {phase === "complete" ? "Connected" : serialPort ? "ESP32 on USB" : "USB not connected"}
          </div>
        </header>

        <div className="wifi-setup-grid">
          <section className="setup-card">
            <div className="setup-card-header">
              <div>
                <span className="setup-step-number">1</span>
                <h2>USB connection</h2>
                <p>Select the USB-SERIAL CH340 device connected as COM6.</p>
              </div>
              {!serialPort ? (
                <button type="button" className="btn btn--secondary" onClick={connectUsb}>Connect ESP32</button>
              ) : (
                <button type="button" className="btn btn--secondary" onClick={disconnectUsb}>Disconnect</button>
              )}
            </div>

            {!serialSupported && (
              <p className="setup-alert setup-alert--warning">Open this page in desktop Chrome or Edge to use USB provisioning.</p>
            )}

            <form className="setup-form" onSubmit={saveAndConnect}>
              <div className="setup-section-heading">
                <span className="setup-step-number">2</span>
                <div>
                  <h2>Wi-Fi credentials</h2>
                  <p>The password is sent only to the ESP32 and is not saved by this website.</p>
                </div>
              </div>

              <div className="field">
                <label htmlFor="wifi-ssid">Wi-Fi name (SSID)</label>
                <input
                  id="wifi-ssid"
                  type="text"
                  autoComplete="off"
                  value={ssid}
                  onChange={(event) => setSsid(event.target.value)}
                  placeholder="Example: Lab-WiFi"
                  maxLength="32"
                  disabled={!serialPort || phase === "sending"}
                />
              </div>

              <div className="field">
                <label htmlFor="wifi-password">Wi-Fi password</label>
                <div className="password-field">
                  <input
                    id="wifi-password"
                    type={showPassword ? "text" : "password"}
                    autoComplete="new-password"
                    value={password}
                    onChange={(event) => setPassword(event.target.value)}
                    placeholder="Enter the network password"
                    maxLength="64"
                    disabled={!serialPort || phase === "sending"}
                  />
                  <button type="button" onClick={() => setShowPassword(value => !value)} disabled={!serialPort}>
                    {showPassword ? "Hide" : "Show"}
                  </button>
                </div>
              </div>

              <div className="setup-section-heading setup-section-heading--server">
                <span className="setup-step-number">3</span>
                <div>
                  <h2>BreathTrack server</h2>
                  <p>For the current local test, use this computer's LAN address.</p>
                </div>
              </div>

              <div className="setup-host-grid">
                <div className="field">
                  <label htmlFor="backend-host">Backend IP or hostname</label>
                  <input
                    id="backend-host"
                    type="text"
                    value={backendHost}
                    onChange={(event) => setBackendHost(event.target.value)}
                    disabled={!serialPort || phase === "sending"}
                  />
                </div>
                <div className="field">
                  <label htmlFor="backend-port">Port</label>
                  <input
                    id="backend-port"
                    type="number"
                    min="1"
                    max="65535"
                    value={backendPort}
                    onChange={(event) => setBackendPort(event.target.value)}
                    disabled={!serialPort || phase === "sending"}
                  />
                </div>
              </div>

              {error && <p className="setup-alert setup-alert--error" role="alert">{error}</p>}

              <button type="submit" className="btn btn--primary btn--block" disabled={!serialPort || phase === "sending"}>
                {phase === "sending" ? "Sending settings..." : "Save and connect ESP32"}
              </button>
            </form>
          </section>

          <aside className="setup-card setup-progress-card">
            <p className="eyebrow">Connection check</p>
            <h2>{phase === "complete" ? "ESP32 is ready" : "Setup progress"}</h2>
            <p className="setup-status-copy">{statusText}</p>

            <ol className="setup-progress-list">
              <li className={stepState("usb-connected")}><span>1</span><div><strong>USB connected</strong><small>Browser can communicate with COM6</small></div></li>
              <li className={stepState("credentials-saved")}><span>2</span><div><strong>Credentials saved</strong><small>SSID and password stored in ESP32 NVS</small></div></li>
              <li className={stepState("wifi-connected")}><span>3</span><div><strong>Wi-Fi connected</strong><small>ESP32 received a network IP address</small></div></li>
              <li className={stepState("complete")}><span>4</span><div><strong>Backend connected</strong><small>Live WebSocket link is active</small></div></li>
            </ol>

            {deviceReply && (
              <div className="device-reply">
                <div><strong>ESP32 response</strong><span>Live</span></div>
                <pre>{deviceReply}</pre>
              </div>
            )}

            {phase === "complete" && (
              <Link to="/main" className="btn btn--primary btn--block setup-monitor-link">Open live monitor</Link>
            )}
          </aside>
        </div>
      </div>
    </main>
  );
}

export default WifiSetupPage;
