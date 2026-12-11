# Aircraft Attitude Trainer - Resume Details

## Project Summary

Designed and implemented an embedded aircraft-attitude training system using a Raspberry Pi Pico 2 W and an MPU-6050 sensor. The system estimates roll and pitch, displays real-time status on an LCD, and sends telemetry over USB or a local Wi-Fi access point to a Python ground station.

## Suggested Resume Bullets

- Developed a C firmware application for a Raspberry Pi Pico 2 W to acquire MPU-6050 accelerometer and gyroscope data over I2C, estimate roll and pitch with a complementary filter, and expose debounced button controls and LCD feedback.
- Built a Wi-Fi telemetry link by configuring the Pico 2 W as a local access point with DHCP and a lwIP TCP server, providing a wireless fallback to USB serial communication.
- Created a Python ground station with PySerial and Matplotlib to receive live telemetry, plot roll, pitch, acceleration, and angular velocity in rolling windows, and preserve complete sessions as timestamped CSV files.
- Implemented sensor initialization checks, calibration/reference capture, recording markers, heartbeat messages, and malformed/failed telemetry handling to improve system diagnostics and data usability.
- Added a peripheral bench-test firmware and Python unit tests for Wi-Fi TCP stream parsing and command-line configuration.

## Technology Stack

- Embedded C/C11
- Raspberry Pi Pico SDK 2.3.1
- Pico 2 W RP2350
- MPU-6050 6-axis IMU
- I2C
- lwIP networking and Pico CYW43 Wi-Fi
- TCP telemetry
- USB serial
- Python 3
- PySerial
- Matplotlib
- CSV logging
- CMake/Ninja
- Unit testing with Python `unittest`

## Technical Highlights

- Sensor conversion and I2C communication for accelerometer and gyroscope readings
- 98/2 complementary filter for roll and pitch estimation
- Relative roll/pitch calibration using a user-captured reference orientation
- Automatic USB Pico detection and explicit Wi-Fi/USB receiver modes
- 20-second default live rolling plot, configurable to a custom window
- Full-session CSV logging independent of the live plot window
- ADM1602K-NSW-FBS 16x2 LCD status display
- Shared pin mapping and peripheral drivers between integrated and bench-test firmware
- Local TCP telemetry at `192.168.4.1:4242`

## Project Data and Evaluation

- Telemetry output includes elapsed time, roll, pitch, acceleration XYZ, angular velocity XYZ, and status.
- Roll and pitch are reported in degrees; acceleration in g; angular velocity in degrees per second.
- Existing Python tests cover split/coalesced TCP lines, closed connections, oversized lines, and Wi-Fi default CLI settings.

## Hardware and I/O

- GP3: calibration button
- GP4: live-transfer status LED
- GP5: startup/reset indicator LED
- GP6/GP7: MPU-6050 I2C SDA/SCL
- GP8-GP13: ADM1602K-NSW-FBS LCD control/data pins
- GP14: recording-marker button
