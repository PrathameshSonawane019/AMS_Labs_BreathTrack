import React from "react";

export default function LandingPage() {
  return (
    <div className="min-h-screen flex items-center justify-center bg-gray-100">
      <div className="flex items-center justify-between w-11/12 max-w-6xl">
        
        {/* Left Image */}
        <div className="flex-1 flex justify-center">
          <img
            src="/images/left-image.jpg"
            alt="Left"
            className="max-w-full h-auto rounded-2xl shadow-lg"
          />
        </div>

        {/* Center Signup Button */}
        <div className="flex-0 w-48 flex justify-center">
          <a
            href="/signup"
            className="bg-green-600 hover:bg-green-700 text-white px-6 py-3 rounded-xl text-lg font-semibold shadow-md transition duration-300"
          >
            Sign Up
          </a>
        </div>

        {/* Right Image */}
        <div className="flex-1 flex justify-center">
          <img
            src="/images/right-image.jpg"
            alt="Right"
            className="max-w-full h-auto rounded-2xl shadow-lg"
          />
        </div>
      </div>
    </div>
  );
}
