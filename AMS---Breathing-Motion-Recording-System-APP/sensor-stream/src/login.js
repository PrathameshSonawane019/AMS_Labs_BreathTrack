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
    <>
      {/* FULL-SCREEN BACKGROUND */}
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

      {/* FULL-SCREEN CENTERING LAYER */}
      <div
        style={{
          position: "fixed",
          inset: 0,
          display: "grid",
          placeItems: "center"
        }}
      >

        <div style={{ padding: "50px", fontFamily: "Arial", backgroundColor: "#f2f8ff", borderRadius: "10px", width: "325px", boxShadow: "0px 0px 10px rgba(0,0,0,0.1)"}}>
          <h2 style={{ textAlign: "center", marginBottom: "30px", color: "#333" }}>🩺 Breathsens control</h2>
          <h3 style={{ textAlign: "center", marginBottom: "20px", color: "#333" }}>Login</h3>

          <div style={{ marginBottom: "15px" }}>
            <label>Patient ID</label>
            <input
              type="text"
              name="PatientId"
              value={formData.PatientId}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
            />
            {errors.PatientId && <div style={{ color: "red", fontSize: "12px" }}>{errors.PatientId}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <label>Password</label>
            <input
              type="password"
              name="Password"
              value={formData.Password}
              onChange={handleInputChange}
              style={{ width: "305px", padding: "10px", borderRadius: "4px", border: "1px solid #ccc", marginTop: "5px" }}
            />
            {errors.Password && <div style={{ color: "red", fontSize: "12px" }}>{errors.Password}</div>}
          </div>

          <div style={{ marginBottom: "15px" }}>
            <lable>New user? Register&nbsp;
                <a href="/register">here</a>
            </lable>
            
          </div>

          <button onClick={handleLogin} style={{ backgroundColor: "#007bff", color: "#fff", padding: "10px", width: "325px", marginTop: "10px", border: "none", borderRadius: "4px" }}>Login</button>
        </div>
      </div>  
    </>
  );
};

export default Login;