#!/usr/bin/env python3

import csv  # Writes one ground-station measurement per CSV row.
import sys  # Reads command-line arguments such as serial port and baud rate.
import time  # Creates elapsed timestamps and controls the receive-loop rate.

try:
    import serial  # Provides access to the Pico's USB CDC serial port.
except ImportError:
    print("Missing dependency: install with 'python3 -m pip install pyserial'")
    raise


CSV_HEADER = [
    "sequence",  # Incrementing record number.
    "time_ms",  # Laptop-relative elapsed time.
    "roll_deg",  # Filtered roll angle.
    "pitch_deg",  # Filtered pitch angle.
    "ax_g",  # X-axis acceleration in g.
    "ay_g",  # Y-axis acceleration in g.
    "az_g",  # Z-axis acceleration in g.
    "gx_dps",  # X-axis angular velocity.
    "gy_dps",  # Y-axis angular velocity.
    "gz_dps",  # Z-axis angular velocity.
    "status",  # Last recognized Pico activity.
]


def run(port: str, baud: int, output: str) -> None:
    sequence = 0  # Start the CSV sequence at zero.
    start = time.monotonic()  # Capture the laptop clock origin.
    status = "READY"  # Start without a sensor or button event.
    roll = 0.0  # Use a neutral angle until ATTITUDE arrives.
    pitch = 0.0  # Use a neutral angle until ATTITUDE arrives.
    # Keep axis values at zero until the Pico provides real readings.
    ax_g = ay_g = az_g = gx_dps = gy_dps = gz_dps = 0.0

    # Opening serial and CSV together ensures both resources close safely.
    with serial.Serial(port, baud, timeout=0.1) as pico, open(output, "w", newline="") as csv_file:
        writer = csv.writer(csv_file)  # Create a CSV row writer.
        writer.writerow(CSV_HEADER)  # Write the field names once at the start.

        print(f"Reading {port} at {baud} baud; logging to {output}")

        while True:
            elapsed_s = time.monotonic() - start  # Calculate elapsed laptop time.
            elapsed_ms = int(elapsed_s * 1000)  # Convert it to milliseconds.
            raw = pico.readline()  # Read one line if USB serial provides it.
            if raw:
                try:
                    line = raw.decode("utf-8", errors="replace").strip()  # Convert bytes to a text line.
                except UnicodeDecodeError:
                    line = ""  # Ignore an invalid line instead of crashing.
                if line:
                    print(line)  # Show Pico status and sensor lines immediately.
                    # Button events update status until the next heartbeat.
                    if line.startswith("BUTTON_PRESSED"):
                        status = "BUTTON"
                    elif line.startswith("HEARTBEAT"):
                        status = "READY"
                    elif line.startswith("MPU_READY"):
                        status = "MPU_READY"
                    elif line.startswith("MPU_ERROR"):
                        status = "MPU_ERROR"
                    elif line.startswith("ATTITUDE"):  # Parse one real attitude record.
                        fields = line.split(",")
                        # The record must contain label, roll, pitch, 6 axes, for 9 fields.
                        if len(fields) == 9:
                            roll = float(fields[1])
                            pitch = float(fields[2])
                            ax_g = float(fields[3])
                            ay_g = float(fields[4])
                            az_g = float(fields[5])
                            gx_dps = float(fields[6])
                            gy_dps = float(fields[7])
                            gz_dps = float(fields[8])
                            status = "LIVE"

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
            time.sleep(0.05)


def main() -> None:
    if len(sys.argv) < 2:
        print("Usage: python3 attitude_trainer/ground_station.py PORT [BAUD] [CSV]")
        print("Example: python3 attitude_trainer/ground_station.py /dev/cu.usbmodem1234")
        raise SystemExit(2)

    port = sys.argv[1]
    baud = int(sys.argv[2]) if len(sys.argv) > 2 else 115200
    output = sys.argv[3] if len(sys.argv) > 3 else "attitude.csv"
    run(port, baud, output)


if __name__ == "__main__":
    main()
