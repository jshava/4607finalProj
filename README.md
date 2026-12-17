# Aircraft Attitude Trainer

A handheld aircraft attitude trainer built around a Raspberry Pi Pico 2 W and
an MPU-6050 IMU. The handheld estimates roll and pitch, shows status locally,
and streams measurements to a Python ground station for live plotting and CSV
logging.

## System overview

```text
MPU-6050 -> Handheld Pico 2 W -> Wi-Fi/TCP -> Receiver Pico 2 W -> USB -> Laptop
                                      \---------------- USB/direct Wi-Fi ------/
```

In the two-Pico setup, the handheld hosts the `AttitudeTrainer` access point and
TCP server. The receiver joins as a Wi-Fi client and forwards telemetry to the
laptop over USB serial. The laptop runs the ground station; no wire connects
the two Pico boards.

## Repository layout

```text
.
├── README.md                         # Project overview and quick start
├── Launch Ground Station.command     # Launch laptop receiver over USB
├── Launch Wi-Fi Ground Station.command
└── attitude_trainer/
    ├── main.c                        # Handheld sensor and application loop
    ├── wifi_module.c                 # Handheld access point and TCP server
    ├── wifi_receiver.c               # Second-Pico Wi-Fi-to-USB bridge
    ├── oled_display.c / lcd_display.c
    ├── ground_station.py             # Live plotting and CSV recording
    ├── plot_ground_station.py        # Plot an existing CSV
    ├── test_ground_station.py        # Host-side tests
    ├── demo_guide.md                 # Presentation walkthrough
    ├── DEVELOPER_NOTES.md            # Architecture and code walkthrough
    └── README.md                     # Wiring, build, and operating details
```

Generated Pico builds, local CSV sessions, and machine-specific files are kept
out of source control. See `.gitignore` for the ignored paths.

## Quick start

### Build Pico firmware

Install the Raspberry Pi Pico SDK and configure the project for a Pico 2 W.
From the repository root:

```sh
cmake -S attitude_trainer -B build-attitude-trainer -DPICO_BOARD=pico2_w
cmake --build build-attitude-trainer --target attitude_trainer_oled attitude_receiver
```

Flash `build-attitude-trainer/attitude_trainer_oled.uf2` to the handheld Pico.
Flash `build-attitude-trainer/attitude_receiver.uf2` to the second Pico. Use
`attitude_trainer.uf2` instead if the handheld is wired to the character LCD.

### Run the ground station

Install the Python dependencies:

```sh
python3 -m pip install -r attitude_trainer/requirements.txt
```

For the two-Pico setup, connect only the receiver Pico to the laptop, then run:

```sh
python3 attitude_trainer/ground_station.py --label bench_test_01
```

Or double-click `Launch Ground Station.command`. Stop any serial monitor that
has the receiver's USB port open.

The ground station saves a full-session CSV under
`~/Documents/AttitudeTrainer/`, for example
`attitude_bench_test_01_20261217_103245.csv`. `time_ms` is laptop receive time;
`device_time_ms` is the handheld's sample time. REC marks rows in the CSV's
`status` column; it does not stop sampling or create a separate file.

## Hardware and limitations

- GP16 calibrates the current roll/pitch reference; GP17 toggles the REC marker.
- GP18 briefly lights at startup and after calibration. GP19 indicates host
  connectivity.
- The MPU-6050 has no magnetometer. Its gyro provides Z-axis rotation rate, but
  yaw integrated from that rate drifts, so this project does not report a
  reliable absolute yaw angle.
- The handheld access point is an open, local demo network and does not provide
  internet access. Do not send private data over it.

## Documentation

- [Wiring, build targets, and operating instructions](attitude_trainer/README.md)
- [Developer architecture and code walkthrough](attitude_trainer/DEVELOPER_NOTES.md)
- [Demo presentation guide](attitude_trainer/demo_guide.md)

## Branch and review workflow

Keep `main` as the reviewed, demo-ready branch. For new work, create a focused
branch such as `feature/csv-timing`, `fix/receiver-reconnect`, or
`docs/demo-guide`; push that branch and open a pull request targeting `main`.
Use small commits with one clear purpose, and keep build output, local captures,
and credentials out of commits.
