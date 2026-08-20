import React, { useState } from "react";
import { useNavigate } from "react-router-dom";

const Register = () => {
  const navigate = useNavigate();

  const [formData, setFormData] = useState({
    PatientId: "",
    Weight: "",
    Height: "",
    Waist_circumference: "",
    Chest_circumference: "",
    gender: "",
    dob: "",
    password: "",
    confirmPassword: "",
  });

  const [errors, setErrors] = useState({});

  const validate = () => {
    const newErrors = {};
    if (!formData.PatientId || isNaN(formData.PatientId)) newErrors.PatientId = "Patient ID must be a number.";
    if (!formData.Weight || isNaN(formData.Weight) || Number(formData.Weight) <= 0) newErrors.Weight = "Weight must be a positive number.";
    if (!formData.Height || isNaN(formData.Height) || Number(formData.Height) <= 0) newErrors.Height = "Height must be a positive number.";
    if (!formData.Waist_circumference || isNaN(formData.Waist_circumference) || Number(formData.Waist_circumference) <= 0) newErrors.Waist_circumference = "Waist circumference must be a positive number.";
    if (!formData.Chest_circumference || isNaN(formData.Chest_circumference) || Number(formData.Chest_circumference) <= 0) newErrors.Chest_circumference = "Chest circumference must be a positive number.";
    if (!formData.gender) newErrors.gender = "Gender is required.";
    if (!formData.dob) newErrors.dob = "DOB is required.";
    if (!formData.password || formData.password.length < 6) newErrors.password = "Password must be at least 6 characters long.";
    if (!formData.confirmPassword || formData.password !== formData.confirmPassword) newErrors.confirmPassword = "Passwords must match.";

    setErrors(newErrors);
    return Object.keys(newErrors).length === 0;
  };

  const handleInputChange = (e) => {
    setFormData({ ...formData, [e.target.name]: e.target.value });
  };

  // ---------- UPDATED: send to backend /signup ----------
  const handleSignup = async () => {
    if (!validate()) return;

    // Build payload matching PatientCreate pydantic model
    const payload = {
      PatientId: Number(formData.PatientId),
      Weight: Number(formData.Weight),
      Height: Number(formData.Height),
      Waist_circumference: Number(formData.Waist_circumference),
      Chest_circumference: Number(formData.Chest_circumference),
      gender: formData.gender,
      dob: formData.dob,
      password: formData.password,
    };

    try {
      const response = await fetch("http://localhost:8000/register", {
        method: "POST",
        headers: {
          "Content-Type": "application/json"
        },
        body: JSON.stringify(payload)
      });

      const result = await response.json();

      if (response.ok && result.status === "success") {
        alert("✅ Registered successfully!");
        // Optionally clear form or navigate
        navigate("/login");
      } else {
        const errMsg = result.detail || result.message || JSON.stringify(result);
        alert("❌ Error: " + errMsg);
      }
    } catch (error) {
      console.error("Signup failed:", error);
      alert("❌ Backend not reachable. Make sure FastAPI is running on port 8000.");
    }
  };
  // ------------------------------------------------------

  return (
    <main className="auth-page">
      <section className="auth-shell auth-shell--wide" aria-label="Create a Breathsens patient profile">
        <aside className="auth-brand">
          <div className="brand-lockup">
            <img src="/logo.png" alt="Breathsens logo" />
            <span>Breathsens</span>
          </div>

          <div className="auth-brand-copy">
            <p className="eyebrow">Patient onboarding</p>
            <h1>Begin with a better baseline.</h1>
            <p>
              Create a complete patient profile so every recording is paired
              with the context needed for meaningful respiratory analysis.
            </p>
          </div>

          <div className="auth-feature-list" aria-label="Profile benefits">
            <span>Personal profile</span>
            <span>Test history</span>
            <span>Measurement context</span>
          </div>
        </aside>

        <div className="auth-panel">
          <div className="auth-card auth-card--wide">
            <div className="auth-icon" aria-hidden="true">＋</div>
            <header className="auth-header">
              <p className="eyebrow">New patient</p>
              <h2>Create a patient profile</h2>
              <p>Enter the baseline details below. All fields are used exactly as before.</p>
            </header>

            <div className="auth-form">
              <div className="form-grid">
                <div className="field">
                  <label htmlFor="register-patient-id">Patient ID</label>
                  <input id="register-patient-id" type="number" name="PatientId" value={formData.PatientId} onChange={handleInputChange} />
                  {errors.PatientId && <p className="field-error">{errors.PatientId}</p>}
                </div>

                <div className="field">
                  <label htmlFor="register-dob">Date of birth</label>
                  <input id="register-dob" type="date" name="dob" value={formData.dob} max={new Date().toISOString().split("T")[0]} onChange={handleInputChange} />
                  {errors.dob && <p className="field-error">{errors.dob}</p>}
                </div>

                <div className="field">
                  <label htmlFor="register-weight">Weight (kg)</label>
                  <input id="register-weight" type="number" name="Weight" value={formData.Weight} onChange={handleInputChange} />
                  {errors.Weight && <p className="field-error">{errors.Weight}</p>}
                </div>

                <div className="field">
                  <label htmlFor="register-height">Height (cm)</label>
                  <input id="register-height" type="number" name="Height" value={formData.Height} onChange={handleInputChange} />
                  {errors.Height && <p className="field-error">{errors.Height}</p>}
                </div>

                <div className="field">
                  <label htmlFor="register-waist">Waist circumference (cm)</label>
                  <input id="register-waist" type="number" name="Waist_circumference" value={formData.Waist_circumference} onChange={handleInputChange} />
                  {errors.Waist_circumference && <p className="field-error">{errors.Waist_circumference}</p>}
                </div>

                <div className="field">
                  <label htmlFor="register-chest">Chest circumference (cm)</label>
                  <input id="register-chest" type="number" name="Chest_circumference" value={formData.Chest_circumference} onChange={handleInputChange} />
                  {errors.Chest_circumference && <p className="field-error">{errors.Chest_circumference}</p>}
                </div>

                <div className="field field--full">
                  <label htmlFor="register-gender">Gender</label>
                  <select id="register-gender" name="gender" value={formData.gender} onChange={handleInputChange}>
                    <option value="">Select gender</option>
                    <option value="Mann">Male</option>
                    <option value="Frau">Female</option>
                    <option value="Andere">Other</option>
                  </select>
                  {errors.gender && <p className="field-error">{errors.gender}</p>}
                </div>

                <div className="field">
                  <label htmlFor="register-password">Password</label>
                  <input id="register-password" type="password" name="password" value={formData.password} onChange={handleInputChange} autoComplete="new-password" />
                  {errors.password && <p className="field-error">{errors.password}</p>}
                </div>

                <div className="field">
                  <label htmlFor="register-confirm-password">Confirm password</label>
                  <input id="register-confirm-password" type="password" name="confirmPassword" value={formData.confirmPassword} onChange={handleInputChange} autoComplete="new-password" />
                  {errors.confirmPassword && <p className="field-error">{errors.confirmPassword}</p>}
                </div>
              </div>

              <button type="button" className="btn btn--primary btn--block" onClick={handleSignup}>
                Create patient profile
                <span aria-hidden="true">→</span>
              </button>
            </div>

            <p className="auth-footer">
              Already registered? <a href="/login">Return to sign in</a>
            </p>
          </div>
        </div>
      </section>
    </main>
  );
};

export default Register;
