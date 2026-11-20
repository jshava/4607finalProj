#!/usr/bin/env python3

import csv
import math
import sys
import time

try:
    import serial
except ImportError:
    print("Missing dependency: install with 'python3 -m pip install pyserial'")
    raise


CSV_HEADER = ["sequence", "time_ms", "roll_deg", "pitch_deg", "status"]


def run(port: str, baud: int, output: str) -> None:
    sequence = 0
    start = time.monotonic()
    status = "READY"

    with serial.Serial(port, baud, timeout=0.1) as pico, open(output, "w", newline="") as csv_file:
        writer = csv.writer(csv_file)
        writer.writerow(CSV_HEADER)

        print(f"Reading {port} at {baud} baud; logging to {output}")

        while True:
            elapsed_s = time.monotonic() - start
            elapsed_ms = int(elapsed_s * 1000)
            roll = 12.0 * math.sin(elapsed_s * 0.7)
            pitch = -4.5 + 3.0 * math.cos(elapsed_s * 0.5)

            raw = pico.readline()
            if raw:
                try:
                    line = raw.decode("utf-8", errors="replace").strip()
                except UnicodeDecodeError:
                    line = ""
                if line:
                    print(line)
                    # Button events update status until the next heartbeat.
                    if line.startswith("BUTTON_PRESSED"):
                        status = "BUTTON"
                    elif line.startswith("HEARTBEAT"):
                        status = "READY"

            sequence += 1
            writer.writerow([
                sequence,
                elapsed_ms,
                f"{roll:.1f}",
                f"{pitch:.1f}",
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
