# attitude_trainer

## Circuit

Disconnect USB power before wiring. Use the ADM1602K-NSW-FBS datasheet's pin
numbers; with the LCD facing you and its connector along the top, pin 1 is on the
left. The LCD and Pico GPIO use 3.3 V. Do not connect any LCD signal pin to 5 V.

| Pico pin | Connection |
|---|---|
| GP3 | Calibration button; other switched side to GND |
| GP4 | 330 Ω resistor, then status LED anode; LED cathode to GND |
| GP5 | 330 Ω resistor, then red reset-indicator LED anode; LED cathode to GND |
| GP6 | MPU-6050 SDA |
| GP7 | MPU-6050 SCL |
| GP8 | LCD pin 4, RS |
| GP9 | LCD pin 6, E |
| GP10 | LCD pin 11, DB4 |
| GP11 | LCD pin 12, DB5 |
| GP12 | LCD pin 13, DB6 |
| GP13 | LCD pin 14, DB7 |
| GP14 | Recording-marker button; other switched side to GND |
| 3V3(OUT) | LCD pin 2, VDD; MPU-6050 VCC |
| GND | LCD pin 1, VSS; LCD pin 5, R/W; MPU-6050 GND; common ground |

For the LCD, connect pin 3 (VO) to the wiper/middle terminal of a 10 kΩ
contrast potentiometer; connect the pot's two outer terminals to 3V3(OUT) and
GND. Leave LCD pins 7–10 (DB0–DB3) unconnected. Connect LCD pin 15 (LED+) to
3V3(OUT) through a 25–33 Ω resistor, and pin 16 (LED−) to GND. The resistor
limits backlight current; do not connect the backlight directly to a Pico GPIO.

The MPU-6050's AD0 should be connected to GND for address 0x68. Leave INT, XDA,
and XCL unconnected. All grounds must be common.

Both button inputs use the Pico's internal pull-ups, so each button simply
connects its GPIO to GND when pressed. A four-leg button should bridge the
breadboard center gap. For a separate physical reset button, connect a normally
open button between the Pico's RUN pin and GND; this resets the Pico directly
and does not use a GPIO.

GP4 blinks while a laptop is connected over USB or Wi-Fi and fresh MPU readings
are being sent. GP5 lights for about one second after power-up or reset.

## Build

Open this directory with the Pico VS Code extension and configure for board
`Pico 2 W (pico2_w)`. Enable USB serial output.

From a shell with `PICO_SDK_PATH` set:

```sh
cmake -S attitude_trainer -B build-attitude-trainer -DPICO_BOARD=pico2_w
cmake --build build-attitude-trainer
```

Copy `build-attitude-trainer/attitude_trainer.uf2` to the Pico while it is in
BOOTSEL mode.

## Peripheral bench test

The standalone `peripheral_test` firmware checks the LCD, two buttons, and two
LEDs without initializing the MPU or Wi-Fi. It uses the same shared LCD driver,
button debounce code, and pin mapping as the integrated attitude-trainer
firmware.

Build it with:

```sh
cmake --build build-attitude-trainer --target peripheral_test
```

Flash `build-attitude-trainer/peripheral_test.uf2` to a Pico 2 W. Pressing GP3
toggles the GP4 LED; pressing GP14 toggles the GP5 LED. The LCD shows both
button-to-LED states, and USB serial reports each press. The circuit uses the
pin mapping above; disconnect power before wiring, and verify the LCD's
electrical requirements against its ADM1602K-NSW-FBS datasheet.

To return to the integrated sensor firmware, flash
`build-attitude-trainer/attitude_trainer.uf2`.

## Ground-station test

Install the Python dependencies once:

```sh
python3 -m pip install -r attitude_trainer/requirements.txt
```

For USB, connect and power the Pico, then double-click `Launch Ground
Station.command` in the repository folder. It finds the Pico, opens a live
20-second rolling plot, and saves the full session to a timestamped CSV in the
repository folder. Stop VS Code's Serial Monitor first if it is connected to
the Pico.

To run from a terminal or override the defaults, use:

```sh
python3 attitude_trainer/ground_station.py /dev/cu.usbmodem1234
```

To use a 30-second window or choose a CSV name:

```sh
python3 attitude_trainer/ground_station.py /dev/cu.usbmodem1234 115200 flight_session.csv 30
```

### Wi-Fi demo

The Pico 2 W starts an open, local access point named `AttitudeTrainer`, assigns
the laptop a local IP address, and hosts a TCP telemetry server at
`192.168.4.1:4242`. The access point does not provide internet access; use it
only for this local demo. It has no password, so nearby devices can join; do not
send private data over it. Connect the laptop to `AttitudeTrainer`, then
double-click `Launch Wi-Fi Ground Station.command` in the repository folder.
Alternatively, run:

```sh
python3 attitude_trainer/ground_station.py --wifi
```

The Wi-Fi receiver also opens the live plot and saves the full session to a
timestamped CSV. To override the defaults:

```sh
python3 attitude_trainer/ground_station.py --wifi 192.168.4.1 4242 flight_session.csv 30
```

The USB receiver remains available as a fallback. The access-point and TCP
implementation is isolated in `wifi_module.c` and `wifi_module.h`.

With the MPU connected, press GP3 to capture the current roll/pitch as the
zero-reference orientation; keep the model still while doing this. Press GP14
to toggle the `RECORDING` marker. The ground station continues to save the full
session CSV, and its `status` column marks which samples were captured while
recording was on. While running, the firmware also prints
`HEARTBEAT,<time_ms>` once per second.

The LCD shows relative roll and pitch and the recording/MPU state. If it says
`Waiting for MPU`, check power, common ground, SDA on GP6, SCL on GP7, and AD0.
The GP4 LED should blink only when a live MPU stream is reaching the laptop;
GP5 should turn off about one second after startup.

Without command-line arguments, the receiver automatically selects the Pico and
creates `attitude_YYYYMMDD_HHMMSS.csv`.

```text
sequence,time_ms,roll_deg,pitch_deg,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,status
```

## Plot the recorded data

Install both ground-station dependencies:

```sh
python3 -m pip install -r attitude_trainer/requirements.txt
```

After the ground station has created a session CSV, open a second terminal and
plot the saved measurements:

```sh
python3 attitude_trainer/plot_ground_station.py flight_session.csv
```

The plot window shows roll and pitch, angular velocity, and acceleration. Before
the MPU-6050 is connected, these attitude and sensor values remain zero rather
than representing real measurements.
