# ESP32 Dual PCA9548A Multiplexer with BNO055 Sensors

Breath sensing device using ESP32 with dual I2C multiplexers for reading multiple BNO055 9-DOF IMU sensors.

## Hardware

- **MCU**: ESP32-D0WD-V3 (240MHz dual-core)
- **Multiplexers**: 2x PCA9548A I2C multiplexers (16 channels total)
  - First multiplexer: GPIO22 (SCL), GPIO23 (SDA) - channels 0-7
  - Second multiplexer: GPIO18 (SCL), GPIO19 (SDA) - channels 8-15
- **Sensors**: Up to 16x BNO055 9-DOF IMU sensors at address 0x28
  - Currently configured: 9 sensors

## Features

- Dual I2C bus architecture for expanded sensor capacity
- Ultra-slow I2C (25kHz) for maximum reliability
- Extended timing delays for stable sensor readings
- Full sensor data output:
  - Orientation (Euler angles in degrees)
  - Gyroscope (rad/s)
  - Accelerometer (m/s²)
- Millisecond timestamps for all readings
- Formatted serial output for easy data monitoring

## Configuration

- **I2C Speed**: 25kHz (optimized for stability)
- **I2C Timeout**: 1000ms
- **Timing**:
  - Channel switch: 10ms
  - Post-switch stabilization: 200ms
  - Between sensors: 600ms
  - Main loop: 5000ms
- **Baud Rate**: 115200

## Dependencies

- PlatformIO with espressif32 platform @ 6.12.0
- Adafruit BNO055 library @ 1.6.4
- Adafruit Unified Sensor @ 1.1.14

## Development

Built with PlatformIO using Arduino framework for ESP32.

## Author

Prathamesh Sonawane (prathamesh.sonawane019@gmail.com)
