import React, { useState } from "react";
import { useNavigate } from "react-router-dom";

const Login = () => {
  const navigate = useNavigate();

  const [formData, setFormData] = useState({
    PatientId: "",
    Password: ""
  });

  const [errors, setErrors] = useState({});

  const validate = () => {
    const newErrors = {};
    if (!formData.PatientId || isNaN(formData.PatientId)) newErrors.PatientId = "Patient ID must be a number.";
    if (!formData.Password) newErrors.Password = "Password is required.";
    setErrors(newErrors);
    return Object.keys(newErrors).length === 0;
  };

  const handleInputChange = (e) => {
    setFormData({ ...formData, [e.target.name]: e.target.value });
  };

  const handleLogin = async () => {
  if (!validate()) return;

  const response = await fetch("http://localhost:8000/login", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(formData)
  });

  const data = await response.json();

  if (!response.ok) {
    alert(data.detail || "Login failed");
    return;
  }

  localStorage.setItem("userInfo", JSON.stringify(data));
  navigate("/patientinfo");
};

  return (
    <main className="auth-page">
      <section className="auth-shell" aria-label="Breathsens login">
        <aside className="auth-brand">
          <div className="brand-lockup">
            <img src="/logo.png" alt="Breathsens logo" />
            <span>Breathsens</span>
          </div>

          <div className="auth-brand-copy">
            <p className="eyebrow">Respiratory intelligence</p>
            <h1>Every breath, made visible.</h1>
            <p>
              A focused workspace for real-time respiratory motion monitoring,
              synchronized sensor capture, and patient-centered analysis.
            </p>
          </div>

          <div className="auth-feature-list" aria-label="Platform features">
            <span>Live monitoring</span>
            <span>Sensor sync</span>
            <span>Secure records</span>
          </div>
        </aside>

        <div className="auth-panel">
          <div className="auth-card">
            <div className="auth-icon" aria-hidden="true">↗</div>
            <header className="auth-header">
              <p className="eyebrow">Welcome back</p>
              <h2>Sign in to your workspace</h2>
              <p>Enter your patient credentials to continue to the monitoring dashboard.</p>
            </header>

            <div className="auth-form">
              <div className="field">
                <label htmlFor="login-patient-id">Patient ID</label>
                <input
                  id="login-patient-id"
                  type="text"
                  name="PatientId"
                  value={formData.PatientId}
                  onChange={handleInputChange}
                  inputMode="numeric"
                />
                {errors.PatientId && <p className="field-error">{errors.PatientId}</p>}
              </div>

              <div className="field">
                <label htmlFor="login-password">Password</label>
                <input
                  id="login-password"
                  type="password"
                  name="Password"
                  value={formData.Password}
                  onChange={handleInputChange}
                  autoComplete="current-password"
                />
                {errors.Password && <p className="field-error">{errors.Password}</p>}
              </div>

              <button type="button" className="btn btn--primary btn--block" onClick={handleLogin}>
                Sign in
                <span aria-hidden="true">→</span>
              </button>
            </div>

            <p className="auth-footer">
              New to Breathsens? <a href="/register">Create a patient profile</a>
            </p>
          </div>
        </div>
      </section>
    </main>
  );
};

export default Login;
