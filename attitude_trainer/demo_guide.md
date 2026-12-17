# Aircraft Attitude Trainer - Demo Guide

Target duration: approximately 12-15 minutes

## Team opening

**Joaquin:** "Today we will demonstrate the bring-up and integration milestone of our handheld aircraft attitude trainer."

**Nick:** "Our system uses a Raspberry Pi Pico 2 W, an MPU-6050 inertial measurement unit, a button and LED, USB or Wi-Fi communication, and a laptop ground station."

## 1. State the completed system

**Joaquin:** "The completed bring-up path starts with GP16, the user button. The Pico reads GP16 with its internal pull-up, debounces the mechanical switch, and toggles an LED on GP19. It then sends button and heartbeat messages to the laptop over USB serial."

**Nick:** "The ground-station program reads those USB messages, prints them for the operator, and writes timestamped measurements to a CSV file."

Use this diagram:

```text
MPU-6050
    |
I2C
    |
Pico 2 W
    |
USB serial now, Wi-Fi later
    |
Python ground station -> CSV and display
```

## 2. Explain the development environment

**Joaquin:** "We created a Pico 2 W C/C++ project in VS Code using the Pico SDK and CMake. The project board setting is pico2_w, USB stdio is enabled, and UART stdio is disabled."

**Joaquin:** "The build generates an ELF file and a UF2 file. BOOTSEL mode copies the UF2 onto the Pico."

Point to `main.c` and `CMakeLists.txt`.

## 3. Explain the GPIO circuit

| Function | Pico pin | External connection |
|---|---:|---|
| Button input | GP16 | One side of button |
| Button return | GND | Opposite button side |
| LED output | GP19 | LED anode through 330 ohm resistor |
| LED return | GND | LED cathode |

**Joaquin:** "GP16 is configured as an input with an internal pull-up. Released, GP16 reads HIGH. Pressed, the switch connects GP16 to GND and it reads LOW."

**Nick:** "The 330 ohm resistor limits current through the red LED. For this circuit, the approximate LED current is (3.3 V minus 2 V LED drop) divided by 330 ohms, or about 4 milliamps."

Say that the exact red LED forward voltage should be confirmed from its datasheet or measured during testing.

## 4. Demonstrate button, LED, and serial

Press the button several times, first slowly and then quickly.

**Joaquin:** "The firmware polls GP16 every five milliseconds. A state change starts a 30 millisecond debounce window. Only a stable press is accepted, so one button press toggles the LED once."

Show:

```text
BUTTON_PRESSED,1
HEARTBEAT,1000,OFF
HEARTBEAT,2000,OFF
```

**Nick:** "The button event toggles GP19 and sends a serial line. The heartbeat confirms that the firmware is still running once per second."

## 5. Demonstrate the laptop ground station

**Joaquin:** "The Python ground station opens the Pico USB serial device at 115200 baud. It reads text lines and recognizes button, heartbeat, sensor-ready, sensor-error, and attitude messages."

Run the ground station and press the button.

**Nick:** "It writes a sequence number, laptop-relative time, roll, pitch, three acceleration values, three angular velocities, and status to a CSV file."

Show the CSV header:

```text
sequence,time_ms,roll_deg,pitch_deg,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,status
```

## 6. Present the completed sensor stage

Only demonstrate live sensor readings if the MPU-6050 is physically connected and the firmware reports `MPU_READY,address=0x68`.

**Nick:** "The sensor build is already implemented and compiled. GP6 is SDA and GP7 is SCL. The MPU-6050 will use 3V3 and GND. The Pico uses I2C1 for this mapping."

Sensor wiring:

| GY-521 pin | Pico pin |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SDA | GP6 |
| SCL | GP7 |
| AD0 | Leave disconnected or ground |

**Joaquin:** "The firmware verifies the WHO_AM_I register, wakes the sensor, configures filtering, and reads six acceleration bytes and six gyroscope bytes."

**Nick:** "The raw axis values are converted to g and degrees per second. Roll and pitch use a complementary filter: gyroscope integration provides a fast response and accelerometer angles slowly correct drift."

## 7. Present the display and handheld expansion

**Joaquin:** "The final handheld section will be organized as a second breadboard if the circuit becomes crowded. An I2C 16x2 LCD can display roll and pitch slowly, while LEDs show status and limits."

**Nick:** "The laptop will continue to provide detailed numeric display and CSV recording. Wi-Fi will allow handheld motion without a USB cable."

Suggested final display:

```text
Roll: +12.4
Pitch: -3.1
```

Or:

```text
R +12.4  P -3.1
LIVE
```

The kit can provide the red LED, RGB LED, additional LEDs, resistors, buttons, potentiometer, breadboard, and RedBoard. The RedBoard is not required as the handheld processor.

## 8. Closing

**Joaquin:** "We have proved Pico flashing, VS Code and SDK setup, GPIO, pull-up behavior, LED current limiting, button debounce, USB serial, laptop parsing, and CSV logging."

**Nick:** "The remaining tested milestones are real I2C sensor detection, six-axis data, calibration, roll/pitch validation, Wi-Fi transport, and final display integration."

## Potential questions and answers

**Why is GP16 configured with a pull-up?**

The pull-up holds the open circuit HIGH. Pressing the switch pulls the input to GND.

**Why use 330 ohms?**

It limits LED current to protect the GPIO. The demonstration should use the exact LED forward voltage for a precise calculation.

**Why might edge counts differ?**

Mechanical switch bouncing can create multiple rising and falling edges. Debounce changes are not perfectly symmetric.

**Polling or interrupt?**

Polling checks GP16 repeatedly. An interrupt responds to an edge and executes handler code. Both are valid. Our current implementation uses polling plus a debounce deadline.

**How does the MPU-6050 communicate?**

It uses I2C. GP6 is SDA and GP7 is SCL. The sensor is normally found at I2C address 0x68.

**Does it measure yaw?**

It provides Z-axis angular velocity, but integrating it accumulates drift. Reliable yaw would require a magnetometer or another absolute reference.

**What is a complementary filter?**

It combines responsive gyroscope integration with slower accelerometer correction.

**What is calibration?**

We measure stationary sensor bias and remove offsets from later readings.

**How will Wi-Fi work?**

The Pico 2 W can join Wi-Fi and send UDP/TCP packets to the laptop. It can also run as a local access point for a portable demo.

**How do you create and flash firmware?**

Open the project in VS Code, configure the Pico 2 W board, build with CMake and the Pico SDK, enter BOOTSEL, and copy the UF2 file.

**What is the next measurable milestone?**

The first sensor milestone is `MPU_READY,address=0x68`, followed by changing real `ATTITUDE` lines while known roll and pitch positions are tested.

**What could fail?**

Potential failures include wrong pins, wrong supply voltage, an incorrect I2C address, loose breadboard wires, or noisy sensor readings. Test and isolate each stage.

**How is this more than Homework 1?**

Homework 1 establishes GPIO and serial. This project adds I2C sensing, signal conversion, sensor fusion, timestamped laptop logging, wireless transport, and local display integration.

## Do not claim

Do not call displayed attitude "live" if the MPU-6050 is not wired and producing `ATTITUDE` lines. Do not claim that Wi-Fi is working until packets arrive on the laptop. Do not claim calibrated accuracy until known angles are tested.
