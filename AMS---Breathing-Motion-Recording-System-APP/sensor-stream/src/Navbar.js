import { Link, useNavigate, useLocation } from "react-router-dom";
import { useState, useEffect } from "react";

function Navbar() {
  const navigate = useNavigate();
  const location = useLocation();
  const [showAbout, setShowAbout] = useState(false);

  // Remove unwanted margins
  useEffect(() => {
    document.body.style.margin = "0";
    document.body.style.padding = "0";
  }, []);

  const handleLogout = () => {
    localStorage.removeItem("token");
    localStorage.removeItem("user");
    navigate("/login");
  };

  // Returns style for active/inactive nav tabs
  const getNavItemStyle = (path) => ({
    padding: "6px 12px",
    borderRadius: "6px",
    cursor: "pointer",
    transition: "0.2s",
    textDecoration: "none",
    color: "white",
    fontWeight: "500",
    fontSize: "20px",
    letterSpacing: "0.5px",
    backgroundColor:
      location.pathname === path ? "rgba(255,255,255,0.3)" : "transparent",
  });

  return (
    <>
      {/* NAVBAR */}
      <nav
        style={{
          width: "100%",
          backgroundColor: "#005bbb",
          padding: "12px 0",
          boxShadow: "0 2px 6px rgba(0,0,0,0.2)",
          display: "flex",
          justifyContent: "center",
          alignItems: "center",
          boxSizing: "border-box",
        }}
      >
        <div
          style={{
            width: "100%",
            display: "flex",
            justifyContent: "space-between",
            alignItems: "center",
            padding: "0 20px",
          }}
        >
          {/* Left: Logo + Title */}
          <div style={{ display: "flex", alignItems: "center", gap: "12px" }}>
            <img
              src="/logo.png"
              alt="logo"
              style={{
                height: "42px",
                width: "42px",
                borderRadius: "6px",
                objectFit: "contain",
                backgroundColor: "white",
                padding: "4px",
              }}
            />
            <span
              style={{
                fontSize: "22px",
                fontWeight: "700",
                letterSpacing: "0.5px",
                color: "white",
              }}
            >
              Breathsens
            </span>
          </div>

          {/* Right: NAV ITEMS */}
          <div
            style={{
              display: "flex",
              alignItems: "center",
              gap: "20px",
            }}
          >
            {/* About Tab */}
            <div
              onClick={() => setShowAbout(true)}
              style={getNavItemStyle("/about")}
            >
              About
            </div>

            {/* Patient Info Tab */}
            <Link to="/patientinfo" style={getNavItemStyle("/patientinfo")}>
              Patient Info
            </Link>

            {/* Sensor Page Tab */}
            <Link to="/main" style={getNavItemStyle("/main")}>
              Sensor Page
            </Link>

            {/* Logout Icon */}
            <div
            onClick={handleLogout}
            style={{
                cursor: "pointer",
                padding: "6px",
                borderRadius: "6px",
                display: "flex",
                alignItems: "center",
                justifyContent: "center",
                transition: "0.2s",
                backgroundColor:
                location.pathname === "/logout" ? "rgba(255,255,255,0.3)" : "transparent",
            }}
            onMouseEnter={(e) =>
                (e.currentTarget.style.backgroundColor = "rgba(255,255,255,0.2)")
            }
            onMouseLeave={(e) =>
                (e.currentTarget.style.backgroundColor = "transparent")
            }
            >
            {/* Logout SVG Icon */}
            <svg
                xmlns="http://www.w3.org/2000/svg"
                width="28"
                height="28"
                viewBox="0 0 24 24"
                fill="none"
                stroke="white"
                strokeWidth="2"
                strokeLinecap="round"
                strokeLinejoin="round"
            >
                <path d="M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4" />
                <polyline points="16 17 21 12 16 7" />
                <line x1="21" y1="12" x2="9" y2="12" />
            </svg>
            </div>

          </div>
        </div>
      </nav>

      {/* ABOUT MODAL */}
      {showAbout && (
        <div
          onClick={() => setShowAbout(false)}
          style={{
            position: "fixed",
            top: 0,
            left: 0,
            height: "100vh",
            width: "100vw",
            backgroundColor: "rgba(0,0,0,0.5)",
            display: "flex",
            justifyContent: "center",
            alignItems: "center",
            zIndex: 9999,
          }}
        >
          <div
            onClick={(e) => e.stopPropagation()}
            style={{
              backgroundColor: "white",
              width: "360px",
              padding: "25px",
              borderRadius: "12px",
              boxShadow: "0 4px 10px rgba(0,0,0,0.3)",
              textAlign: "center",
            }}
          >
            <h2 style={{ marginBottom: "10px" }}>About Breathsens</h2>
            <p style={{ fontSize: "15px", lineHeight: "22px", color: "#444" }}>
              Breathsens provides real-time respiratory sensor monitoring,
              patient data tracking, and health insights using intelligent IoT
              technologies.
            </p>

            <button
              onClick={() => setShowAbout(false)}
              style={{
                marginTop: "15px",
                backgroundColor: "#4a90e2",
                color: "white",
                padding: "8px 16px",
                borderRadius: "8px",
                border: "none",
                cursor: "pointer",
                fontWeight: "500",
              }}
            >
              Close
            </button>
          </div>
        </div>
      )}
    </>
  );
}

export default Navbar;
