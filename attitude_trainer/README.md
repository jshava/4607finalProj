# attitude_trainer

## Circuit

Unplug the Pico before wiring.

| Pico pin | Connection |
|---|---|
| GP3 | One side of the pushbutton |
| GND | Opposite switched side of the pushbutton |
| GP4 | 330 Ω resistor, then LED anode |
| GND | LED cathode |
| GP6 | MPU-6050 SDA |
| GP7 | MPU-6050 SCL |
| 3V3 | MPU-6050 VCC |
| GND | MPU-6050 GND |

The Pico enables its internal pull-up on GP3. A four-leg pushbutton should bridge
the breadboard center gap. GP4 drives the external LED. GP6 and GP7 are the I2C
bus for the MPU-6050. The sensor's AD0 pin should remain disconnected or ground it
for the default I2C address of 0x68.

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

## Serial test

Install the Python dependency:

```sh
python3 -m pip install -r attitude_trainer/requirements.txt
```

Find the Pico serial port and run:

```sh
python3 attitude_trainer/ground_station.py /dev/cu.usbmodem1234
```

Press the button. The LED should toggle and the terminal/CSV logger should show
`BUTTON_PRESSED,1`. While running, the firmware also prints `HEARTBEAT,<time_ms>`
once per second.

The receiver writes `attitude.csv` with real MPU-6050 values when the sensor is
connected:

```text
sequence,time_ms,roll_deg,pitch_deg,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,status
```

## Plot the recorded data

Install both ground-station dependencies:

```sh
python3 -m pip install -r attitude_trainer/requirements.txt
```

After the ground station has created `attitude.csv`, open a second terminal and
plot the saved measurements:

```sh
python3 attitude_trainer/plot_ground_station.py attitude.csv
```

The plot window shows roll and pitch, angular velocity, and acceleration. Before
the MPU-6050 is connected, these attitude and sensor values remain zero rather
than representing real measurements.
