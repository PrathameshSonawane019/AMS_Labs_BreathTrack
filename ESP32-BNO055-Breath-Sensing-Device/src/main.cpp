#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BNO055.h>
#include <utility/imumaths.h>
#include <WiFi.h>
#include <WebSocketsClient.h>

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef BT_LEGACY_WIFI_SSID
#define BT_LEGACY_WIFI_SSID ""
#endif
#ifndef BT_LEGACY_WIFI_PASSWORD
#define BT_LEGACY_WIFI_PASSWORD ""
#endif
#ifndef BT_LEGACY_WEBSOCKET_HOST
#define BT_LEGACY_WEBSOCKET_HOST ""
#endif

// First PCA9548A I2C Multiplexer Configuration
#define PCA9548A_ADDRESS_1 0x70  // First multiplexer address
#define SDA_PIN_1 23              // First mux: Connected to D23
#define SCL_PIN_1 21             // First mux: Connected to D21

// Second PCA9548A I2C Multiplexer Configuration
#define PCA9548A_ADDRESS_2 0x70  // Second multiplexer address (same as first, but on different bus)
#define SDA_PIN_2 19             // Second mux: Connected to D19
#define SCL_PIN_2 18             // Second mux: Connected to D18

#define NUM_SENSORS 12         // Total BNO055 sensors (6 per multiplexer)

// Second I2C bus instance
TwoWire Wire2 = TwoWire(1);

// BNO055 sensor array (0-7 on first mux, 8-15 on second mux)
Adafruit_BNO055 bno[NUM_SENSORS] = {
  Adafruit_BNO055(55, 0x28, &Wire),  // Channel 0 - Wire
  Adafruit_BNO055(56, 0x28, &Wire),  // Channel 1 - Wire
  Adafruit_BNO055(57, 0x28, &Wire),  // Channel 2 - Wire
  Adafruit_BNO055(58, 0x28, &Wire),  // Channel 3 - Wire
  Adafruit_BNO055(59, 0x28, &Wire),  // Channel 4 - Wire
  Adafruit_BNO055(60, 0x28, &Wire),  // Channel 5 - Wire
  Adafruit_BNO055(61, 0x28, &Wire),  // Channel 6 - Wire
  Adafruit_BNO055(62, 0x28, &Wire),  // Channel 7 - Wire
  Adafruit_BNO055(63, 0x28, &Wire2), // Channel 8 - Wire2
  Adafruit_BNO055(64, 0x28, &Wire2), // Channel 9 - Wire2
  Adafruit_BNO055(65, 0x28, &Wire2), // Channel 10 - Wire2
  Adafruit_BNO055(66, 0x28, &Wire2), // Channel 11 - Wire2
  // Adafruit_BNO055(67, 0x28, &Wire2), // Channel 12 - Wire2
  // Adafruit_BNO055(68, 0x28, &Wire2), // Channel 13 - Wire2
  // Adafruit_BNO055(69, 0x28, &Wire2), // Channel 14 - Wire2
  // Adafruit_BNO055(70, 0x28, &Wire2)  // Channel 15 - Wire2
};

// Track which sensors are connected
bool sensorConnected[NUM_SENSORS] = {false};

// Track consecutive errors for each sensor (skip sensor after 3 consecutive errors)
uint8_t consecutiveErrors[NUM_SENSORS] = {0};
bool sensorSkipped[NUM_SENSORS] = {true};

// Enable/disable skip logic (set to false for continuous retry on errors)
bool ENABLE_SKIP_LOGIC = true;

unsigned long lastUploadMillis[NUM_SENSORS] = {0};

// Performance monitoring variables
unsigned long channelSwitchTime = 0;
unsigned long i2cReadTime = 0;
unsigned long serialPrintTime = 0;
unsigned long totalReadTime = 0;
unsigned long loopCycleTime = 0;

// Network configuration
const char* WIFI_SSID = BT_LEGACY_WIFI_SSID;
const char* WIFI_PASSWORD = BT_LEGACY_WIFI_PASSWORD;
const char* WEBSOCKET_HOST = BT_LEGACY_WEBSOCKET_HOST;
const uint16_t WEBSOCKET_PORT = 8000;
const char* WEBSOCKET_PATH = "/ws/device";
const char* MODULE_ID = "ESP32-BNO055";

const unsigned long WIFI_RETRY_INTERVAL_MS = 5000;
const unsigned long UPLOAD_INTERVAL_MS = 100;
const unsigned long WEBSOCKET_RECONNECT_INTERVAL_MS = 5000;
unsigned long lastWiFiRetryMs = 0;
unsigned long lastWebSocketReconnectMs = 0;
String deviceMac = "";

// WebSocket client
WebSocketsClient webSocket;
bool webSocketConnected = false;

// WebSocket event handler
void webSocketEvent(WStype_t type, uint8_t * payload, size_t length) {
  switch(type) {
    case WStype_DISCONNECTED:
      webSocketConnected = false;
      Serial.println("[WS] Disconnected from server");
      break;
      
    case WStype_CONNECTED: {
      webSocketConnected = true;
      Serial.print("[WS] Connected to server: ");
      Serial.println((char*)payload);
      // Send initial handshake with device info
      String handshake = "{\"type\":\"handshake\",\"module\":\"" + String(MODULE_ID) + "\",\"mac\":\"" + deviceMac + "\"}";
      webSocket.sendTXT(handshake);
      break;
    }
      
    case WStype_TEXT:
      Serial.print("[WS] Received text: ");
      Serial.println((char*)payload);
      break;
      
    case WStype_BIN:
      Serial.print("[WS] Received binary length: ");
      Serial.println(length);
      break;
      
    case WStype_ERROR:
      Serial.println("[WS] Error occurred");
      webSocketConnected = false;
      break;
      
    case WStype_PING:
      Serial.println("[WS] Received ping");
      break;
      
    case WStype_PONG:
      Serial.println("[WS] Received pong");
      break;
  }
}

void connectToWebSocket() {
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }
  
  if (!webSocketConnected) {
    Serial.print("[WS] Connecting to WebSocket server: ");
    Serial.print(WEBSOCKET_HOST);
    Serial.print(":");
    Serial.print(WEBSOCKET_PORT);
    Serial.println(WEBSOCKET_PATH);
    
    webSocket.begin(WEBSOCKET_HOST, WEBSOCKET_PORT, WEBSOCKET_PATH);
    webSocket.onEvent(webSocketEvent);
    webSocket.setReconnectInterval(WEBSOCKET_RECONNECT_INTERVAL_MS);
    webSocket.enableHeartbeat(15000, 3000, 2);  // Ping every 15s, timeout 3s, 2 retries
  }
}

void connectToWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  Serial.print("Connecting to WiFi SSID: ");
  Serial.println(WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long startMs = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - startMs) < 15000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    deviceMac = WiFi.macAddress();
    Serial.print("✓ WiFi connected. IP: ");
    Serial.println(WiFi.localIP());
    Serial.print("✓ Device MAC: ");
    Serial.println(deviceMac);
  } else {
    Serial.println("WARNING: WiFi connection failed. Will retry in background.");
  }
}

void ensureWiFiConnected() {
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  unsigned long now = millis();
  if (now - lastWiFiRetryMs >= WIFI_RETRY_INTERVAL_MS) {
    lastWiFiRetryMs = now;
    connectToWiFi();
  }
}

void ensureWebSocketConnected() {
  if (!webSocketConnected && WiFi.status() == WL_CONNECTED) {
    unsigned long now = millis();
    if (now - lastWebSocketReconnectMs >= WEBSOCKET_RECONNECT_INTERVAL_MS) {
      lastWebSocketReconnectMs = now;
      connectToWebSocket();
    }
  }
}

bool sendSensorDataToBackend(uint8_t channel, const imu::Vector<3>& accel, const imu::Vector<3>& gyro, const imu::Vector<3>& mag) {
  if (!webSocketConnected) {
    return false;
  }

  // Create binary payload: [channel (1 byte)] + [9 floats (36 bytes)] = 37 bytes total
  uint8_t payload[37];
  payload[0] = channel;  // First byte is the sensor channel ID
  
  // Copy float data into payload (bytes 1-36)
  float* floatData = (float*)&payload[1];
  floatData[0] = static_cast<float>(accel.x());
  floatData[1] = static_cast<float>(accel.y());
  floatData[2] = static_cast<float>(accel.z());
  floatData[3] = static_cast<float>(gyro.x());
  floatData[4] = static_cast<float>(gyro.y());
  floatData[5] = static_cast<float>(gyro.z());
  floatData[6] = static_cast<float>(mag.x());
  floatData[7] = static_cast<float>(mag.y());
  floatData[8] = static_cast<float>(mag.z());

  // Send binary data via WebSocket
  bool success = webSocket.sendBIN(payload, sizeof(payload));
  
  return success;
}

// Function to select a channel on the first PCA9548A (0-7)
// Pass 255 to disable all channels
void selectMuxChannel1(uint8_t channel) {
  if (channel > 7 && channel != 255) {
    Serial.println("Invalid channel! Use 0-7 or 255 to disable all.");
    return;
  }
  
  Wire.beginTransmission(PCA9548A_ADDRESS_1);
  if (channel == 255) {
    Wire.write(0);  // Disable all channels
  } else {
    Wire.write(1 << channel);  // Enable the selected channel
  }
  Wire.endTransmission();
  delay(100);  // 2ms delay for channel switching stability
}

// Function to select a channel on the second PCA9548A (0-7)
// Pass 255 to disable all channels
void selectMuxChannel2(uint8_t channel) {
  if (channel > 7 && channel != 255) {
    Serial.println("Invalid channel! Use 0-7 or 255 to disable all.");
    return;
  }
  
  Wire2.beginTransmission(PCA9548A_ADDRESS_2);
  if (channel == 255) {
    Wire2.write(0);  // Disable all channels
  } else {
    Wire2.write(1 << channel);  // Enable the selected channel
  }
  Wire2.endTransmission();
  delay(100);  // 2ms delay for channel switching stability
}

// Function to scan for I2C devices on the current channel
void scanI2CChannel() {
  byte error, address;
  int deviceCount = 0;

  Serial.println("Scanning I2C devices...");
  
  for(address = 1; address < 127; address++) {
    Wire.beginTransmission(address);
    error = Wire.endTransmission();
    
    if (error == 0) {
      Serial.print("I2C device found at address 0x");
      if (address < 16) Serial.print("0");
      Serial.println(address, HEX);
      deviceCount++;
    }
  }
  
  if (deviceCount == 0) {
    Serial.println("No I2C devices found on this channel");
  } else {
    Serial.print("Found ");
    Serial.print(deviceCount);
    Serial.println(" device(s)");
  }
}

// Function to scan all 8 channels of both multiplexers
void scanAllChannels() {
  Serial.println("\n=== Scanning First Multiplexer (Channels 0-7) ===");
  
  for (uint8_t channel = 0; channel < 8; channel++) {
    Serial.print("\n--- Mux1 Channel ");
    Serial.print(channel);
    Serial.println(" ---");
    
    selectMuxChannel1(channel);
    scanI2CChannel();
  }
  
  // Disable all channels after scanning
  selectMuxChannel1(255);
  
  Serial.println("\n=== Scanning Second Multiplexer (Channels 8-15) ===");
  
  for (uint8_t channel = 0; channel < 8; channel++) {
    Serial.print("\n--- Mux2 Channel ");
    Serial.print(channel);
    Serial.print(" (Global: ");
    Serial.print(channel + 8);
    Serial.println(") ---");
    
    selectMuxChannel2(channel);
    // Note: scanI2CChannel uses Wire, we'd need a separate function for Wire2
    // For now, just disable channels
  }
  
  selectMuxChannel2(255);
  Serial.println("\n=== Scan complete ===\n");
}

// Initialize BNO055 sensors on specified channels (0-15)
// Channels 0-7: First multiplexer
// Channels 8-15: Second multiplexer
bool initializeBNO055(uint8_t channel) {
  if (channel < 8) {
    // First multiplexer
    selectMuxChannel1(channel);
  } else {
    // Second multiplexer
    selectMuxChannel2(channel - 8);
  }
  
  if (!bno[channel].begin()) {
    Serial.print("No BNO055 detected on channel ");
    Serial.println(channel);
    sensorConnected[channel] = false;
    return false;
  }
  
  Serial.print("BNO055 initialized on channel ");
  Serial.println(channel);
  
  delay(1000);
  bno[channel].setExtCrystalUse(true);
  sensorConnected[channel] = true;
  return true;
}

// Read all sensor data from a specific BNO055 sensor
void readBNO055Data(uint8_t channel) {
  // Skip sensor if it has too many consecutive errors
  if (sensorSkipped[channel]) {
    return;
  }
  
  unsigned long startTime = micros();
  unsigned long switchStart, i2cStart, printStart;
  
  // Channel switching
  switchStart = micros();
  if (channel < 8) {
    // First multiplexer
    selectMuxChannel1(channel);
  } else {
    // Second multiplexer
    selectMuxChannel2(channel - 8);
  }
  channelSwitchTime = micros() - switchStart;
  
  // Get timestamp
  unsigned long timestamp = millis();
  
  // I2C Reading with error detection (check after each read)
  i2cStart = micros();
  
  // Get gyroscope data
  unsigned long readStart = micros();
  imu::Vector<3> gyro = bno[channel].getVector(Adafruit_BNO055::VECTOR_GYROSCOPE);
  if ((micros() - readStart) > 100000) {
    consecutiveErrors[channel]++;
    if (ENABLE_SKIP_LOGIC && consecutiveErrors[channel] >= 3) {
      sensorSkipped[channel] = true;
      Serial.print("⚠️ Skipping channel ");
      Serial.print(channel);
      Serial.println(" due to repeated I2C errors");
    }
    return;
  }
  
  // Get accelerometer data
  readStart = micros();
  imu::Vector<3> accel = bno[channel].getVector(Adafruit_BNO055::VECTOR_ACCELEROMETER);
  if ((micros() - readStart) > 100000) {
    consecutiveErrors[channel]++;
    if (ENABLE_SKIP_LOGIC && consecutiveErrors[channel] >= 3) {
      sensorSkipped[channel] = true;
      Serial.print("⚠️ Skipping channel ");
      Serial.print(channel);
      Serial.println(" due to repeated I2C errors");
    }
    return;
  }

  // Get magnetometer data
  imu::Vector<3> mag = bno[channel].getVector(Adafruit_BNO055::VECTOR_MAGNETOMETER);
  if ((micros() - readStart) > 100000) {
    consecutiveErrors[channel]++;
    if (ENABLE_SKIP_LOGIC && consecutiveErrors[channel] >= 3) {
      sensorSkipped[channel] = true;
      Serial.print("⚠️ Skipping channel ");
      Serial.print(channel);
      Serial.println(" due to repeated I2C errors");
    }
    return;
  }
  
  i2cReadTime = micros() - i2cStart;
  
  // Reset error counter on successful read
  consecutiveErrors[channel] = 0;

  if ((timestamp - lastUploadMillis[channel]) >= UPLOAD_INTERVAL_MS) {
    sendSensorDataToBackend(channel, accel, gyro, mag);
    lastUploadMillis[channel] = timestamp;
  }
  
  // Serial Printing
  printStart = micros();

  totalReadTime = micros() - startTime;
  
}

// Read all sensor data (orientation, gyro, accel, etc.)
void readBNO055AllData(uint8_t channel) {
  if (channel < 8) {
    // First multiplexer
    selectMuxChannel1(channel);
  } else {
    // Second multiplexer
    selectMuxChannel2(channel - 8);
  }
  
  // Euler angles
  imu::Vector<3> euler = bno[channel].getVector(Adafruit_BNO055::VECTOR_EULER);
  
  // Gyroscope
  imu::Vector<3> gyro = bno[channel].getVector(Adafruit_BNO055::VECTOR_GYROSCOPE);
  
  // Accelerometer
  imu::Vector<3> accel = bno[channel].getVector(Adafruit_BNO055::VECTOR_ACCELEROMETER);
  
  Serial.println("\n--- Sensor Channel " + String(channel) + " ---");
  Serial.print("Orientation (deg) - X: ");
  Serial.print(euler.x());
  Serial.print(" Y: ");
  Serial.print(euler.y());
  Serial.print(" Z: ");
  Serial.println(euler.z());
  
  Serial.print("Gyroscope (rad/s) - X: ");
  Serial.print(gyro.x());
  Serial.print(" Y: ");
  Serial.print(gyro.y());
  Serial.print(" Z: ");
  Serial.println(gyro.z());
  
  Serial.print("Acceleration (m/s²) - X: ");
  Serial.print(accel.x());
  Serial.print(" Y: ");
  Serial.print(accel.y());
  Serial.print(" Z: ");
  Serial.println(accel.z());
  
  // Calibration status
  uint8_t system, gyroC, accelC, mag;
  bno[channel].getCalibration(&system, &gyroC, &accelC, &mag);
  Serial.print("Calibration - Sys:");
  Serial.print(system);
  Serial.print(" Gyro:");
  Serial.print(gyroC);
  Serial.print(" Accel:");
  Serial.print(accelC);
  Serial.print(" Mag:");
  Serial.println(mag);
}

void setup() {
  // Suppress ALL ESP32 error messages FIRST (before Serial.begin)
  esp_log_level_set("*", ESP_LOG_NONE);
  esp_log_level_set("Wire", ESP_LOG_NONE);
  
  // Initialize serial communication
  Serial.begin(115200);
  delay(1000);
  Serial.println("\nDual PCA9548A Multiplexer with ESP32");
  Serial.println("=====================================");

  // Connect WiFi for backend data ingest
  connectToWiFi();
  
  // Initialize WebSocket connection
  if (WiFi.status() == WL_CONNECTED) {
    connectToWebSocket();
  }
  
  // Initialize first I2C bus (Wire)
  Wire.begin(SDA_PIN_1, SCL_PIN_1);
  Wire.setClock(100000);  // Set I2C clock to 400kHz (Fast mode for high-speed reading)
  Wire.setTimeOut(50);  // Timeout disabled to prevent long waits on failed sensors
  
  // Initialize second I2C bus (Wire2)
  Wire2.begin(SDA_PIN_2, SCL_PIN_2);
  Wire2.setClock(100000);  // Set I2C clock to 400kHz (Fast mode for high-speed reading)
  Wire2.setTimeOut(50);  // Timeout disabled to prevent long waits on failed sensors
  
  // Check if first PCA9548A is connected
  Wire.beginTransmission(PCA9548A_ADDRESS_1);
  byte error1 = Wire.endTransmission();
  
  if (error1 == 0) {
    Serial.println("First PCA9548A multiplexer detected on GPIO 22/23!");
  } else {
    Serial.println("ERROR: First PCA9548A not found!");
    Serial.println("Check connections on GPIO 22 (SCL) and GPIO 23 (SDA).");
    while(1) delay(1000);  // Halt if first multiplexer not found
  }
  
  // Check if second PCA9548A is connected
  Wire2.beginTransmission(PCA9548A_ADDRESS_2);
  byte error2 = Wire2.endTransmission();
  
  if (error2 == 0) {
    Serial.println("Second PCA9548A multiplexer detected on GPIO 18/19!");
  } else {
    Serial.println("WARNING: Second PCA9548A not found!");
    Serial.println("Check connections on GPIO 18 (SCL) and GPIO 19 (SDA).");
    Serial.println("Continuing with first multiplexer only...");
  }
  
  // Perform initial scan of all channels
  delay(1000);
  scanAllChannels();
  
  // Initialize BNO055 sensors on all channels (both multiplexers)
  Serial.println("\n=== Initializing BNO055 Sensors ===");
  for (uint8_t i = 0; i < NUM_SENSORS; i++) {
    if (i < 8) {
      Serial.print("Checking first multiplexer channel ");
      Serial.println(i);
    } else {
      Serial.print("Checking second multiplexer channel ");
      Serial.println(i - 8);
    }
    
    if (initializeBNO055(i)) {
      delay(100);
    }
  }
  Serial.println("=== Initialization complete ===\n");
}

void loop() {
  unsigned long loopStart = micros();
  
  // Handle WebSocket events (MUST be called in loop)
  webSocket.loop();
  
  // Ensure WiFi and WebSocket connections
  ensureWiFiConnected();
  ensureWebSocketConnected();
  
  // Read data from all connected BNO055 sensors continuously
  for (uint8_t channel = 0; channel < NUM_SENSORS; channel++) {
    if (sensorConnected[channel]) {
      // Simple reading (orientation only)
      readBNO055Data(channel);
      
      // For detailed reading, use:
      // readBNO055AllData(channel);
    }
  }
  
  // loopCycleTime = micros() - loopStart;
  // Serial.println("===========================================");
  // Serial.print("🔄 LOOP CYCLE TIME: ");
  // Serial.print(loopCycleTime / 1000.0, 2);
  // Serial.println(" ms\n");
}
