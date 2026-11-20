# attitude_trainer

## Circuit

Unplug the Pico before wiring.

| Pico pin | Connection |
|---|---|
| GP3 | One side of the pushbutton |
| GND | Opposite switched side of the pushbutton |
| GP4 | 330 Ω resistor, then LED anode |
| GND | LED cathode |

The Pico enables its internal pull-up on GP3. A four-leg pushbutton should bridge
the breadboard center gap. GP4 drives the external LED.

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

The receiver initially generates simulated roll and pitch values and writes
`attitude.csv` with:

```text
sequence,time_ms,roll_deg,pitch_deg,status
```
