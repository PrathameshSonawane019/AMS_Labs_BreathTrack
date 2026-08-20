import React, { useState, useEffect } from "react";
import { useNavigate } from "react-router-dom";

// Fixed MAC addresses for ESP devices
const espMacMap = {
  ESP1: "8C:4F:00:27:F9:8C",
  ESP2: "8C:4F:00:28:13:18",
  ESP4: "8C:4F:00:28:42:14",
  ESP3: "8C:4F:00:29:1C:24"
};

const PatientInfo = () => {
  const navigate = useNavigate();

  const [formData, setFormData] = useState({
    PatientId: "",
    TestId: "",
    Weight: "",
    Height: "",
    Waist_circumference: "",
    Chest_circumference: "",
    gender: "",
    age: "",
  });

  const [errors, setErrors] = useState({});

  // Edit/update mode controls which inputs are editable
  const [editMode, setEditMode] = useState(false);
  // Track whether the user made changes while editing
  const [hasChanges, setHasChanges] = useState(false);
  // Snapshot of original form data when entering edit mode
  const [originalFormData, setOriginalFormData] = useState(null);

  // Track last-seen time for each MAC from live websocket messages
  const [macLastSeen, setMacLastSeen] = useState({});
  const [wsConnected, setWsConnected] = useState(false);
  const CONNECTION_TTL_MS = 5000;

  // Status for each ESP
  const [espStatuses, setEspStatuses] = useState({
    ESP1: "❌ Not checked",
    ESP2: "❌ Not checked",
    ESP3: "❌ Not checked",
    ESP4: "❌ Not checked",
  });

  const validate = () => {
    const newErrors = {};
    if (!formData.PatientId || isNaN(formData.PatientId)) newErrors.PatientId = "Patient ID must be a number.";
    if (!formData.TestId || isNaN(formData.TestId)) newErrors.TestId = "Test ID must be a number.";
    if (!formData.Weight || isNaN(formData.Weight) || Number(formData.Weight) <= 0) newErrors.Weight = "Weight must be a positive number.";
    if (!formData.Height || isNaN(formData.Height) || Number(formData.Height) <= 0) newErrors.Height = "Height must be a positive number.";
    if (!formData.Waist_circumference || isNaN(formData.Waist_circumference) || Number(formData.Waist_circumference) <= 0) newErrors.Waist_circumference = "Waist circumference must be a positive number.";
    if (!formData.Chest_circumference || isNaN(formData.Chest_circumference) || Number(formData.Chest_circumference) <= 0) newErrors.Chest_circumference = "Chest circumference must be a positive number.";
    if (!formData.gender) newErrors.gender = "Gender is required.";

    setErrors(newErrors);
    return Object.keys(newErrors).length === 0;
  };

  const handleInputChange = (e) => {
    const next = { ...formData, [e.target.name]: e.target.value };
    setFormData(next);
    // Only track changes while editing
    if (editMode && originalFormData) {
      const keysToTrack = ["Weight", "Height", "Waist_circumference", "Chest_circumference"];
      const changed = keysToTrack.some(k => String(next[k] ?? "") !== String(originalFormData[k] ?? ""));
      setHasChanges(changed);
    }
  };

  const handlePatientInfo = async () => {
  if (!validate()) return;

  const response = await fetch("http://localhost:8000/update-patient", {
    method: "PUT",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(formData)
  });

  const result = await response.json();

  if (!response.ok) {
    alert(result.detail || "Update failed");
    return;
  }

  alert("Patient details updated successfully!");
  setEditMode(false);
  setHasChanges(false);
};

  // Listen to WebSocket messages and store MAC addresses
    // Listen to WebSocket messages and store MAC addresses OR any valid sensor data
  useEffect(() => {

    // Prefill form data from API instead of localStorage
    (async () => {
      try {
        const patientId = window.localStorage.getItem("userInfo")
          ? JSON.parse(window.localStorage.getItem("userInfo")).PatientId
          : null;

        if (!patientId) return;

        // 1. Fetch patient details
        const patientRes = await fetch(`http://localhost:8000/get-patient/${patientId}`);
        if (!patientRes.ok) throw new Error("Failed to fetch patient");

        const patientData = await patientRes.json();

        // 2. Fetch latest test id for patient
        const testRes = await fetch(`http://localhost:8000/next-test-id/${patientId}`);
        if (!testRes.ok) throw new Error("Failed to fetch test id");

        const testData = await testRes.json();

        // 3. Set form values

        const updatedForm = {
          ...patientData,
          TestId: testData.nextTestId
        };

        setFormData(updatedForm);

        // Save updated user info
        localStorage.setItem("userInfo", JSON.stringify(updatedForm));

      } catch (err) {
        console.error("Error loading patient / test id", err);
      }
    })();


    const backendHost = process.env.REACT_APP_BACKEND_HOST || window.location.hostname || "localhost";
    const wsProtocol = window.location.protocol === "https:" ? "wss" : "ws";
    const ws = new WebSocket(`${wsProtocol}://${backendHost}:8000/ws`);

    ws.onopen = () => {
      setWsConnected(true);
      console.log("WebSocket connected, listening for data...");
      ws.send(JSON.stringify({ deviceId: "viewer" }));
    };

    ws.onmessage = (event) => {
      try {
        const data = JSON.parse(event.data);

        if (data.mac) {
          setMacLastSeen(prev => ({ ...prev, [data.mac]: Date.now() }));
        }

        if ((data.accel || data.gyro || data.mag) && !data.mac) {
          setMacLastSeen(prev => ({ ...prev, __sensor_fallback__: Date.now() }));
        }
      } catch (e) {
        console.error("Failed to parse WS message:", e);
      }
    };

    ws.onerror = () => {
      setWsConnected(false);
      console.error("WebSocket error");
    };

    ws.onclose = () => {
      setWsConnected(false);
      setMacLastSeen({});
      console.log("WebSocket closed");
    };

    return () => ws.close();
  }, []);

  // Check connection: only consider recent live messages while websocket is connected
  const checkConnection = (espId) => {
    if (!wsConnected) {
      setEspStatuses(prev => ({ ...prev, [espId]: "❌ Not responding" }));
      return;
    }

    const now = Date.now();
    const expectedMac = espMacMap[espId];
    const expectedSeenAt = macLastSeen[expectedMac];
    const fallbackSeenAt = macLastSeen.__sensor_fallback__;

    const expectedRecent = typeof expectedSeenAt === "number" && (now - expectedSeenAt) <= CONNECTION_TTL_MS;
    const fallbackRecent = typeof fallbackSeenAt === "number" && (now - fallbackSeenAt) <= CONNECTION_TTL_MS;

    if (expectedRecent || fallbackRecent) {
      setEspStatuses(prev => ({ ...prev, [espId]: "✅ Connected" }));
    } else {
      setEspStatuses(prev => ({ ...prev, [espId]: "❌ Not responding" }));
    }
  };

  // Handler for the edit button: enter edit mode and snapshot original values,
  // prevent leaving edit mode when unsaved changes exist
  const onEditClick = () => {
    if (!editMode) {
      setOriginalFormData(formData);
      setHasChanges(false);
      setEditMode(true);
      return;
    }
    // If already editing, allow exit only if there are no unsaved changes
    if (!hasChanges) {
      setEditMode(false);
      setOriginalFormData(null);
      setHasChanges(false);
    } else {
      window.alert("Please save your changes by clicking 'Update Info' before leaving edit mode.");
    }
  };

  return (
    <main className="page-shell">
      <div className="page-container">
        <header className="page-header">
          <p className="eyebrow">Patient workspace</p>
          <h1>Profile & measurement setup</h1>
          <p>
            Review the patient baseline before beginning a new synchronized
            breathing-motion recording.
          </p>
        </header>

        <section className="patient-card" aria-labelledby="patient-details-title">
          <header className="patient-card-header">
            <div>
              <h2 id="patient-details-title">Patient details</h2>
              <p>{editMode ? "Edit mode is active" : "Profile fields are locked for safe review"}</p>
            </div>
            <button
              type="button"
              onClick={onEditClick}
              aria-pressed={editMode}
              aria-label={editMode ? "Exit edit mode" : "Edit patient details"}
              title={editMode ? (hasChanges ? "Please save changes before leaving edit mode" : "Exit edit mode") : "Edit patient details"}
              className={`icon-btn${editMode ? " icon-btn--active" : ""}`}
            >
              <svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="18" height="18" fill="currentColor" aria-hidden="true">
                <path d="M3 17.25V21h3.75L17.81 9.94l-3.75-3.75L3 17.25zM21.7 7.04a1 1 0 000-1.41l-3.34-3.34a1 1 0 00-1.41 0l-1.83 1.83 4.75 4.75 1.83-1.83z" />
              </svg>
            </button>
          </header>

          <div className="patient-form">
            <div className="patient-grid">
              <div className="field">
                <label htmlFor="patient-id">Patient ID</label>
                <input id="patient-id" disabled type="number" name="PatientId" value={formData.PatientId} onChange={handleInputChange} />
                {errors.PatientId && <p className="field-error">{errors.PatientId}</p>}
              </div>

              <div className="field">
                <label htmlFor="test-id">Next test ID</label>
                <input id="test-id" disabled type="number" name="TestId" value={formData.TestId} onChange={handleInputChange} />
                {errors.TestId && <p className="field-error">{errors.TestId}</p>}
              </div>

              <div className="field">
                <label htmlFor="patient-weight">Weight (kg)</label>
                <input id="patient-weight" disabled={!editMode} type="number" name="Weight" value={formData.Weight} onChange={handleInputChange} />
                {errors.Weight && <p className="field-error">{errors.Weight}</p>}
              </div>

              <div className="field">
                <label htmlFor="patient-height">Height (cm)</label>
                <input id="patient-height" disabled={!editMode} type="number" name="Height" value={formData.Height} onChange={handleInputChange} />
                {errors.Height && <p className="field-error">{errors.Height}</p>}
              </div>

              <div className="field">
                <label htmlFor="patient-waist">Waist circumference (cm)</label>
                <input id="patient-waist" disabled={!editMode} type="number" name="Waist_circumference" value={formData.Waist_circumference} onChange={handleInputChange} />
                {errors.Waist_circumference && <p className="field-error">{errors.Waist_circumference}</p>}
              </div>

              <div className="field">
                <label htmlFor="patient-chest">Chest circumference (cm)</label>
                <input id="patient-chest" disabled={!editMode} type="number" name="Chest_circumference" value={formData.Chest_circumference} onChange={handleInputChange} />
                {errors.Chest_circumference && <p className="field-error">{errors.Chest_circumference}</p>}
              </div>

              <div className="field">
                <label htmlFor="patient-age">Age</label>
                <input id="patient-age" disabled type="number" name="age" value={formData.age} onChange={handleInputChange} />
                {errors.age && <p className="field-error">{errors.age}</p>}
              </div>

              <div className="field">
                <label htmlFor="patient-gender">Gender</label>
                <select id="patient-gender" disabled name="gender" value={formData.gender} onChange={handleInputChange}>
                  <option value="">Select gender</option>
                  <option value="Mann">Male</option>
                  <option value="Frau">Female</option>
                  <option value="Andere">Other</option>
                </select>
                {errors.gender && <p className="field-error">{errors.gender}</p>}
              </div>
            </div>

            <div className="patient-actions">
              <button type="button" className="btn btn--primary" onClick={handlePatientInfo} disabled={!editMode || !hasChanges}>
                Save patient updates
              </button>
            </div>
          </div>
        </section>

        <section className="patient-next">
          <div>
            <h3>Ready for a new measurement?</h3>
            <p>Continue to connect the spirometer and live sensor stream.</p>
          </div>
          <button type="button" className="btn btn--warning" onClick={() => navigate("/main")} disabled={editMode} title={editMode ? "Save changes to continue" : "Start to measure"}>
            Start measurement
            <span aria-hidden="true">→</span>
          </button>
        </section>
      </div>
    </main>
  );
};

export default PatientInfo;
