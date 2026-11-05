import React from "react";
import { Routes, Route, useLocation } from "react-router-dom";
import SensorPage from "./SensorPage";
import Login from "./login";
import Register from "./Register";
import PatientInfo from "./PatientInfo";
import Navbar from "./Navbar";
import WifiSetupPage from "./WifiSetupPage";

function App() {
  const location = useLocation();

  const hideNavbarRoutes = ["/", "/login", "/register"];
  const shouldHideNavbar = hideNavbarRoutes.includes(location.pathname);

  return (
    <>
      {!shouldHideNavbar && <Navbar />}

      <Routes>
        <Route path="/" element={<Login />} />

        <Route path="/login" element={<Login />} />

        <Route path="/register" element={<Register />} />

        <Route path="/patientinfo" element={<PatientInfo />} />

        <Route path="/main" element={<SensorPage />} />

        <Route path="/setup" element={<WifiSetupPage />} />
      </Routes>
    </>
  );
}

export default App;
