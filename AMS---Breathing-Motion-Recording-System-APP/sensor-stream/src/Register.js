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
    <>
      {/* FULL SCREEN BACKGROUND */}
      <div
        style={{
          position: "fixed",
          inset: 0,
          backgroundImage: "url('/bg_img.jpg')",
          backgroundSize: "cover",
          backgroundPosition: "center",
          backgroundRepeat: "no-repeat",
          zIndex: -1
        }}
      />

      {/* CENTERING LAYER */}
      <div
        style={{
          position: "fixed",
          inset: 0,
          display: "grid",
          placeItems: "center",
          padding: "40px 0",   // 👈 top & bottom space
          overflowY: "auto"
        }}
      >

        <div style={{ padding: "50px", fontFamily: "Arial", backgroundColor: "#f2f8ff", borderRadius: "10px", width: "325px", boxShadow: "0px 0px 10px rgba(0,0,0,0.1)"}}>
          <h2 style={{ textAlign: "center", marginBottom: "30px", color: "#333" }}>🩺 Breathsens control</h2>
          <h3 style={{ textAlign: "center", marginBottom: "20px", color: "#333" }}>Register</h3>

          <div style={{ marginBottom: "15px" }}>
            <label>Patient ID</label>
            <input
              type="number"
              name="PatientId"
              value={formData.PatientId}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
            />
            {errors.PatientId && <div style={{ color: "red", fontSize: "12px" }}>{errors.PatientId}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Weight (Kg)</label>
            <input
              type="number"
              name="Weight"
              value={formData.Weight}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
            />
            {errors.Weight && <div style={{ color: "red", fontSize: "12px" }}>{errors.Weight}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Height (cm)</label>
            <input
              type="number"
              name="Height"
              value={formData.Height}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
            />
            {errors.Height && <div style={{ color: "red", fontSize: "12px" }}>{errors.Height}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Waist circumference (cm)</label>
            <input
              type="number"
              name="Waist_circumference"
              value={formData.Waist_circumference}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
            />
            {errors.Waist_circumference && <div style={{ color: "red", fontSize: "12px" }}>{errors.Waist_circumference}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Chest circumference (cm)</label>
            <input
              type="number"
              name="Chest_circumference"
              value={formData.Chest_circumference}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
            />
            {errors.Chest_circumference && <div style={{ color: "red", fontSize: "12px" }}>{errors.Chest_circumference}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Date of Birth</label>
            <input type="date" name="dob" value={formData.dob}
              max={new Date().toISOString().split("T")[0]}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }} 
            />
            {errors.dob && <div style={{ color: "red", fontSize: "12px" }}>{errors.dob}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Gender</label>
            <select
              name="gender"
              value={formData.gender}
              onChange={handleInputChange}
              style={{ width: "325px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
            >
              <option value="">Select gender</option>
              <option value="Mann">Male</option>
              <option value="Frau">Female</option>
              <option value="Andere">Other</option>
            </select>
            {errors.gender && <div style={{ color: "red", fontSize: "12px" }}>{errors.gender}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Password</label>
            <input
              type="password"
              name="password"
              value={formData.password}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
              autoComplete="new-password"
            />
            {errors.password && <div style={{ color: "red", fontSize: "12px" }}>{errors.password}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Confirm Password</label>
            <input
              type="password"
              name="confirmPassword"
              value={formData.confirmPassword}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
              autoComplete="new-password"
            />
            {errors.confirmPassword && <div style={{ color: "red", fontSize: "12px" }}>{errors.confirmPassword}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Already a user? Click&nbsp;
              <a href="/login">here</a>
            </label>
          </div>

          <button onClick={handleSignup} style={{ backgroundColor: "#007bff", color: "#fff", padding: "10px", width: "325px", marginTop: "10px", border: "none", borderRadius: "4px" }}>
            Register User
          </button>
        </div>
      </div>
    </>
  );
};

export default Register;