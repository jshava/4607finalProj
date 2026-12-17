#!/usr/bin/env python3
"""Plot an existing ground-station CSV; live serial/Wi-Fi input is elsewhere."""

import csv
import sys
from pathlib import Path

import matplotlib.pyplot as plt


def read_csv(path: str) -> dict[str, list[float]]:
    with open(path, "r", newline="", encoding="utf-8") as csv_file:
        reader = csv.DictReader(csv_file)
        columns = {
            "time_ms": [],
            "device_time_ms": [],
            "roll_deg": [],
            "pitch_deg": [],
            "ax_g": [],
            "ay_g": [],
            "az_g": [],
            "gx_dps": [],
            "gy_dps": [],
            "gz_dps": [],
        }

        for row in reader:
            receive_time = row.get("time_ms", "")
            device_time = row.get("device_time_ms", "")
            columns["time_ms"].append(
                float(device_time if device_time else receive_time or 0.0)
            )
            columns["device_time_ms"].append(
                float(device_time) if device_time else 0.0
            )
            for name in columns.keys() - {"time_ms", "device_time_ms"}:
                value = row.get(name, "")
                columns[name].append(float(value) if value else 0.0)
    return columns


def plot_file(path: str) -> None:
    data = read_csv(path)
    time_s = [value / 1000.0 for value in data["time_ms"]]

    figure, axes = plt.subplots(3, 1, figsize=(10, 8), sharex=True)

    axes[0].plot(time_s, data["roll_deg"], label="Roll")
    axes[0].plot(time_s, data["pitch_deg"], label="Pitch")
    axes[0].set_ylabel("Degrees")
    axes[0].set_title("Aircraft Attitude")
    axes[0].legend()
    axes[0].grid(True)

    axes[1].plot(time_s, data["gx_dps"], label="Gyro X")
    axes[1].plot(time_s, data["gy_dps"], label="Gyro Y")
    axes[1].plot(time_s, data["gz_dps"], label="Gyro Z")
    axes[1].set_ylabel("Degrees/s")
    axes[1].set_title("Angular Velocity")
    axes[1].legend()
    axes[1].grid(True)

    axes[2].plot(time_s, data["ax_g"], label="Accel X")
    axes[2].plot(time_s, data["ay_g"], label="Accel Y")
    axes[2].plot(time_s, data["az_g"], label="Accel Z")
    axes[2].set_ylabel("g")
    axes[2].set_xlabel("Time (seconds)")
    axes[2].set_title("Acceleration")
    axes[2].legend()
    axes[2].grid(True)

    figure.tight_layout()
    plt.show()


def main() -> None:
    csv_path = sys.argv[1] if len(sys.argv) > 1 else "attitude.csv"
    if not Path(csv_path).is_file():
        print(f"CSV file not found: {csv_path}")
        raise SystemExit(1)
    plot_file(csv_path)


if __name__ == "__main__":
    main()
