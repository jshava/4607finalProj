# attitude_trainer

For a source map and a walkthrough of the sensor-to-dashboard data flow, see
[DEVELOPER_NOTES.md](DEVELOPER_NOTES.md).

## Circuit

Disconnect USB power before wiring. Use the ADM1602K-NSW-FBS datasheet's pin
numbers; with the LCD facing you and its connector along the top, pin 1 is on the
left. The LCD and Pico GPIO use 3.3 V. Do not connect any LCD signal pin to 5 V.

| Pico pin | Connection |
|---|---|
| GP16 | Calibration button; other switched side to GND |
| GP17 | Recording-marker button; other switched side to GND |
| GP18 | 330 Ω resistor, then red reset-indicator LED anode; LED cathode to GND |
| GP19 | 330 Ω resistor, then status LED anode; LED cathode to GND |
| GP6 | MPU-6050 SDA |
| GP7 | MPU-6050 SCL |
| GP8 | LCD pin 4, RS |
| GP9 | LCD pin 6, E |
| GP10 | LCD pin 11, DB4 |
| GP11 | LCD pin 12, DB5 |
| GP12 | LCD pin 13, DB6 |
| GP13 | LCD pin 14, DB7 |
| 3V3(OUT) | LCD pin 2, VDD; MPU-6050 VCC |
| GND | LCD pin 1, VSS; LCD pin 5, R/W; MPU-6050 GND; common ground |

With GP0 at breadboard line 1, the alternate Pico header bank places GP16 at
line 20, GP17 at line 19, GP18 at line 17, and GP19 at line 16. Use these pins
for the buttons and LEDs grouped on that side of the breadboard.

For the LCD, connect pin 3 (VO) to the wiper/middle terminal of a 10 kΩ
contrast potentiometer; connect the pot's two outer terminals to 3V3(OUT) and
GND. Leave LCD pins 7–10 (DB0–DB3) unconnected. Connect LCD pin 15 (LED+) to
3V3(OUT) through a 100 Ω series resistor, and pin 16 (LED−) to GND. The
ADM1602K-NSW-FBS/3.3V datasheet characterizes the backlight at 3.3 V with a
100 Ω resistor; do not reduce the resistance or connect the backlight directly
to a Pico GPIO without verifying the exact module's maximum LED current.
See the [LCD datasheet](https://components101.com/sites/default/files/component_datasheet/16x2%20LCD%20Datasheet.pdf).

The MPU-6050's AD0 should be connected to GND for address 0x68. Leave INT, XDA,
and XCL unconnected. All grounds must be common.

Both button inputs use the Pico's internal pull-ups, so each button simply
connects its GPIO to GND when pressed. A four-leg button should bridge the
breadboard center gap. For a separate physical reset button, connect a normally
open button between the Pico's RUN pin and GND; this resets the Pico directly
and does not use a GPIO.

GP19 blinks while waiting for a laptop connection over USB or Wi-Fi, then stays
lit while a host is connected. GP18 lights for about one second after
power-up/reset and each time the calibration button is pressed.

## Build

Open this directory with the Pico VS Code extension and configure for board
`Pico 2 W (pico2_w)`. Enable USB serial output.

From a shell with `PICO_SDK_PATH` set:

```sh
cmake -S attitude_trainer -B build-attitude-trainer -DPICO_BOARD=pico2_w
cmake --build build-attitude-trainer
```

Copy `build-attitude-trainer/attitude_trainer.uf2` to the Pico while it is in
BOOTSEL mode. This target uses the ADM1602K 16x2 character LCD.

### Optional GME12864-12 OLED

The GME12864-12 variant described by the manufacturer as an SSD1306 I2C OLED
uses a separate I2C bus on the character LCD's former control pins. Verify the
exact module's controller and 3.3 V compatibility before wiring. Disconnect
the character LCD and connect OLED GND to common GND, VCC to 3V3(OUT), SDA to
GP8 (physical pin 11), and SCL to GP9 (physical pin 12). The MPU remains on its
own bus at GP6/GP7. The OLED needs no backlight resistor or contrast
potentiometer.

Build the alternate firmware with:

```sh
cmake --build build-attitude-trainer --target attitude_trainer_oled
```

Flash `build-attitude-trainer/attitude_trainer_oled.uf2`. This uses the
SSD1306 OLED on I2C addresses 0x3C or 0x3D and leaves the original
`attitude_trainer.uf2` target unchanged as the character-LCD fallback. To
revert, reconnect the character LCD and flash `attitude_trainer.uf2`.

## Peripheral bench test

The standalone `peripheral_test` firmware checks the LCD, two buttons, and two
LEDs without initializing the MPU or Wi-Fi. It uses the same shared LCD driver,
button debounce code, and pin mapping as the integrated attitude-trainer
firmware.

Build it with:

```sh
cmake --build build-attitude-trainer --target peripheral_test
```

Flash `build-attitude-trainer/peripheral_test.uf2` to a Pico 2 W. Pressing GP16
toggles the GP19 LED; pressing GP17 toggles the GP18 LED. The LCD shows both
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
20-second rolling plot, and saves the full session to a timestamped CSV under
`~/Documents/AttitudeTrainer`, outside the repository. Stop VS Code's Serial
Monitor first if it is connected to the Pico.

If handheld telemetry stops for three seconds, the plot clears stale values
and shows `HANDHELD DISCONNECTED`; it resumes with fresh samples when telemetry
returns. The CSV remains open and marks the gap as `DISCONNECTED`.

To run from a terminal or override the defaults, use:

```sh
python3 attitude_trainer/ground_station.py /dev/cu.usbmodem1234
```

To use a 30-second window or choose a CSV name:

```sh
python3 attitude_trainer/ground_station.py /dev/cu.usbmodem1234 115200 flight_session.csv 30
```

For an automatically timestamped file with a recognizable test label, use:

```sh
python3 attitude_trainer/ground_station.py --label bench_test_01
```

In direct Wi-Fi mode, add the same option:

```sh
python3 attitude_trainer/ground_station.py --wifi --label bench_test_01
```

These default files are saved under `~/Documents/AttitudeTrainer` with names
such as `attitude_bench_test_01_20261217_103245.csv`. An explicitly supplied
CSV path takes precedence over `--label`.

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
timestamped CSV under `~/Documents/AttitudeTrainer`. To override the defaults:

```sh
python3 attitude_trainer/ground_station.py --wifi 192.168.4.1 4242 flight_session.csv 30
```

The USB receiver remains available as a fallback. The access-point and TCP
implementation is isolated in `wifi_module.c` and `wifi_module.h`.

### Two-Pico wireless bridge

Use this setup to keep the laptop off the Pico's access point:

1. Flash `attitude_trainer_oled.uf2` (or `attitude_trainer.uf2` with the LCD)
   to the handheld Pico 2 W and power it from the portable charger.
2. Build the receiver firmware with
   `cmake --build build-attitude-trainer --target attitude_receiver`, then flash
   `build-attitude-trainer/attitude_receiver.uf2` to the second Pico 2 W.
3. Connect the receiver Pico to the laptop with a USB data cable. Keep the
   handheld Pico off the laptop's USB so the ground station sees only the
   receiver's serial port.
4. Start the handheld Pico, then run `python3 attitude_trainer/ground_station.py`
   or launch `Launch Ground Station.command`. Use the normal USB mode, not
   `--wifi`.

The receiver joins the handheld's open `AttitudeTrainer` network with static
address `192.168.4.2`, connects to `192.168.4.1:4242`, and forwards the
telemetry stream to the laptop over USB. The static address avoids depending on
the handheld's DHCP service. It retries the Wi-Fi and TCP connections if either
Pico starts late or a link drops. The laptop can stay on its usual Wi-Fi
network. Do not also connect the laptop directly to `AttitudeTrainer`; the
handheld accepts one TCP client.

With the MPU connected, press GP16 to capture the current roll/pitch as the
zero-reference orientation; keep the model still while doing this. Press GP17
to toggle the `RECORDING` marker. The ground station continues to save the full
session CSV, and its `status` column marks which samples were captured while
recording was on. While running, the firmware also prints
`HEARTBEAT,<time_ms>,<REC state>` once per second. The heartbeat repeats the
recording state so the ground station can recover if a single toggle event is
missed.

The display shows relative roll and pitch and the recording/MPU state. If it
says `Waiting for MPU`, check power, common ground, SDA on GP6, SCL on GP7, and AD0.
The GP19 LED blinks while waiting for a telemetry client and stays lit when
either the laptop or receiver Pico is connected. GP18 turns off about one
second after startup or calibration.

The OLED presents labeled roll/pitch values with sensor, recording, and link
states. The ground-station plots show a marker and numeric readout for the
latest sample in each measurement group.

Without command-line arguments, the receiver automatically selects the Pico and
creates `~/Documents/AttitudeTrainer/attitude_YYYYMMDD_HHMMSS.csv`. When a CSV
path is explicitly supplied, that path is used instead.

```text
sequence,time_ms,device_time_ms,roll_deg,pitch_deg,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,status
```

`time_ms` is when the laptop received/logged a line, so several buffered
samples can share the same millisecond. `device_time_ms` is the Pico uptime
when each `ATTITUDE` sample was taken and distinguishes those samples.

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
