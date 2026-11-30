#!/usr/bin/env python3

import csv
import sys
import time
from collections import deque
from datetime import datetime

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    print("Missing dependency: install with 'python3 -m pip install pyserial'")
    raise

try:
    import matplotlib.pyplot as plt
except ImportError:
    print("Missing dependency: install with 'python3 -m pip install matplotlib'")
    raise


CSV_HEADER = [
    "sequence",
    "time_ms",
    "roll_deg",
    "pitch_deg",
    "ax_g",
    "ay_g",
    "az_g",
    "gx_dps",
    "gy_dps",
    "gz_dps",
    "status",
]


def find_pico_port() -> str:
    ports = list(list_ports.comports())
    pico_ports = [
        port for port in ports
        if port.vid == 0x2E8A
        or "pico" in (port.description or "").lower()
        or "raspberry pi" in (port.description or "").lower()
        or "pico" in (port.manufacturer or "").lower()
        or "raspberry pi" in (port.manufacturer or "").lower()
    ]

    if len(pico_ports) == 1:
        return pico_ports[0].device
    if len(pico_ports) > 1:
        matches = "\n".join(f"  {port.device}: {port.description}" for port in pico_ports)
        raise SystemExit(
            "More than one Pico-like serial device was found. Disconnect extras or "
            f"specify a port explicitly:\n{matches}"
        )

    detected = "\n".join(f"  {port.device}: {port.description}" for port in ports)
    if not detected:
        detected = "  No serial ports detected."
    raise SystemExit(
        "No Pico serial device found. Connect the Pico and stop VS Code's Serial "
        f"Monitor, then try again.\nDetected ports:\n{detected}"
    )


def run(port: str, baud: int, output: str, window_seconds: float) -> None:
    sequence = 0
    start = time.monotonic()
    status = "READY"
    recording = False
    roll = pitch = 0.0
    ax_g = ay_g = az_g = gx_dps = gy_dps = gz_dps = 0.0

    plt.ion()
    figure, axes = plt.subplots(3, 1, figsize=(10, 8), sharex=True)

    live_time = deque()
    live_roll = deque()
    live_pitch = deque()
    live_ax = deque()
    live_ay = deque()
    live_az = deque()
    live_gx = deque()
    live_gy = deque()
    live_gz = deque()

    axes[0].set_title("Aircraft Attitude")
    axes[0].set_ylabel("Degrees")
    axes[0].grid(True)
    roll_line, = axes[0].plot([], [], label="Roll")
    pitch_line, = axes[0].plot([], [], label="Pitch")
    axes[0].legend(loc="upper right")

    axes[1].set_title("Angular Velocity")
    axes[1].set_ylabel("Degrees/s")
    axes[1].grid(True)
    gx_line, = axes[1].plot([], [], label="Gyro X")
    gy_line, = axes[1].plot([], [], label="Gyro Y")
    gz_line, = axes[1].plot([], [], label="Gyro Z")
    axes[1].legend(loc="upper right")

    axes[2].set_title("Acceleration")
    axes[2].set_ylabel("g")
    axes[2].set_xlabel("Time (seconds)")
    axes[2].grid(True)
    ax_line, = axes[2].plot([], [], label="Accel X")
    ay_line, = axes[2].plot([], [], label="Accel Y")
    az_line, = axes[2].plot([], [], label="Accel Z")
    axes[2].legend(loc="upper right")
    figure.tight_layout()

    with serial.Serial(port, baud, timeout=0.1) as pico, open(output, "w", newline="") as csv_file:
        writer = csv.writer(csv_file)
        writer.writerow(CSV_HEADER)
        print(f"Reading {port} at {baud} baud")
        print(f"Live plot window: {window_seconds:g} seconds")
        print(f"Full session CSV: {output}")

        while plt.get_fignums():
            elapsed_s = time.monotonic() - start
            elapsed_ms = int(elapsed_s * 1000)
            raw = pico.readline()

            if raw:
                line = raw.decode("utf-8", errors="replace").strip()
                if line:
                    print(line)
                    if line.startswith("BUTTON_PRESSED"):
                        status = "BUTTON"
                    elif line.startswith("RECORDING,"):
                        recording = line.partition(",")[2] == "ON"
                        status = "RECORDING" if recording else "LIVE"
                    elif line.startswith("CALIBRATED"):
                        status = "CALIBRATED"
                    elif line.startswith("HEARTBEAT"):
                        status = "RECORDING" if recording else "READY"
                    elif line.startswith("MPU_READY"):
                        status = "MPU_READY"
                    elif line.startswith("MPU_ERROR"):
                        status = "MPU_ERROR"
                    elif line.startswith("ATTITUDE"):
                        fields = line.split(",")
                        if len(fields) == 9:
                            try:
                                roll = float(fields[1])
                                pitch = float(fields[2])
                                ax_g = float(fields[3])
                                ay_g = float(fields[4])
                                az_g = float(fields[5])
                                gx_dps = float(fields[6])
                                gy_dps = float(fields[7])
                                gz_dps = float(fields[8])
                            except ValueError:
                                print("IGNORED_MALFORMED_ATTITUDE")
                            else:
                                status = "RECORDING" if recording else "LIVE"
                                live_time.append(elapsed_s)
                                live_roll.append(roll)
                                live_pitch.append(pitch)
                                live_ax.append(ax_g)
                                live_ay.append(ay_g)
                                live_az.append(az_g)
                                live_gx.append(gx_dps)
                                live_gy.append(gy_dps)
                                live_gz.append(gz_dps)

            sequence += 1
            writer.writerow([
                sequence,
                elapsed_ms,
                f"{roll:.1f}",
                f"{pitch:.1f}",
                f"{ax_g:.3f}",
                f"{ay_g:.3f}",
                f"{az_g:.3f}",
                f"{gx_dps:.2f}",
                f"{gy_dps:.2f}",
                f"{gz_dps:.2f}",
                status,
            ])
            csv_file.flush()

            cutoff = elapsed_s - window_seconds
            while live_time and live_time[0] < cutoff:
                live_time.popleft()
                live_roll.popleft()
                live_pitch.popleft()
                live_ax.popleft()
                live_ay.popleft()
                live_az.popleft()
                live_gx.popleft()
                live_gy.popleft()
                live_gz.popleft()

            roll_line.set_data(live_time, live_roll)
            pitch_line.set_data(live_time, live_pitch)
            gx_line.set_data(live_time, live_gx)
            gy_line.set_data(live_time, live_gy)
            gz_line.set_data(live_time, live_gz)
            ax_line.set_data(live_time, live_ax)
            ay_line.set_data(live_time, live_ay)
            az_line.set_data(live_time, live_az)

            left = max(0.0, elapsed_s - window_seconds)
            right = max(window_seconds, elapsed_s)
            for axis in axes:
                axis.set_xlim(left, right)
                axis.relim()
                axis.autoscale_view(scalex=False)

            plt.pause(0.05)

    plt.ioff()


def main() -> None:
    args = sys.argv[1:]
    port = args[0] if args else find_pico_port()
    baud = int(args[1]) if len(args) > 1 else 115200
    output = args[2] if len(args) > 2 else (
        f"attitude_{datetime.now().strftime('%Y%m%d_%H%M%S')}.csv"
    )
    window_seconds = float(args[3]) if len(args) > 3 else 20.0
    if window_seconds < 1:
        raise SystemExit("WINDOW_SECONDS must be at least 1")
    run(port, baud, output, window_seconds)


if __name__ == "__main__":
    main()
