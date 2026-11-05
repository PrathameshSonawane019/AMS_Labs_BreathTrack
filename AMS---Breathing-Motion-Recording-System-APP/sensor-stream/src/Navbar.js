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

  const navClass = (path) =>
    `nav-link${location.pathname === path ? " nav-link--active" : ""}`;

  return (
    <>
      <nav className="app-nav" aria-label="Primary navigation">
        <div className="nav-inner">
          <div className="nav-brand">
            <img src="/logo.png" alt="Breathsens logo" />
            <span>
              Breathsens
              <small>Motion lab</small>
            </span>
          </div>

          <div className="nav-links">
            <button type="button" className="nav-link" onClick={() => setShowAbout(true)}>
              About
            </button>
            <Link to="/patientinfo" className={navClass("/patientinfo")}>
              Patient
            </Link>
            <Link to="/main" className={navClass("/main")}>
              Live monitor
            </Link>
            <Link to="/setup" className={navClass("/setup")}>
              Wi-Fi setup
            </Link>
            <button type="button" className="logout-btn" onClick={handleLogout} aria-label="Log out" title="Log out">
              <svg
                xmlns="http://www.w3.org/2000/svg"
                width="19"
                height="19"
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="2"
                strokeLinecap="round"
                strokeLinejoin="round"
                aria-hidden="true"
              >
                <path d="M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4" />
                <polyline points="16 17 21 12 16 7" />
                <line x1="21" y1="12" x2="9" y2="12" />
              </svg>
            </button>
          </div>
        </div>
      </nav>

      {showAbout && (
        <div className="modal-backdrop" onClick={() => setShowAbout(false)} role="presentation">
          <div className="modal-card" onClick={(e) => e.stopPropagation()} role="dialog" aria-modal="true" aria-labelledby="about-title">
            <div className="modal-icon" aria-hidden="true">◎</div>
            <h2 id="about-title">About Breathsens</h2>
            <p>
              Breathsens provides real-time respiratory sensor monitoring,
              patient data tracking, and health insights using intelligent IoT
              technologies.
            </p>
            <button type="button" className="btn btn--primary btn--block" onClick={() => setShowAbout(false)}>
              Close
            </button>
          </div>
        </div>
      )}
    </>
  );
}

export default Navbar;
