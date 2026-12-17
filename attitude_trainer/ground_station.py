#!/usr/bin/env python3
"""Receive Pico telemetry, plot recent samples, and log the full session."""

# Standard-library modules handle CSV files, command-line options, timing, and
# the rolling buffers used to keep only recent samples in the live plots.
import csv
import re
import select
import socket
import sys
import time
from contextlib import contextmanager
from collections import deque
from datetime import datetime
from pathlib import Path
from typing import Callable, ContextManager, Iterator, Optional, Tuple

# pyserial reads the Pico's USB serial stream. Keep the error explicit so a
# missing install is not mistaken for a disconnected or broken Pico.
try:
    import serial
    from serial.tools import list_ports
except ImportError:
    print("Missing dependency: install with 'python3 -m pip install pyserial'")
    raise

# Matplotlib is used both for the live, interactive plots and for the window's
# event loop. The CSV logger still needs it because the live plot is integrated.
try:
    import matplotlib.pyplot as plt
    from matplotlib.ticker import MaxNLocator
except ImportError:
    print("Missing dependency: install with 'python3 -m pip install matplotlib'")
    raise


# The CSV stores laptop-relative time and SI-style engineering units:
# angles in degrees, acceleration in g, and gyro rates in degrees per second.
# "status" marks events such as sensor errors and the user's recording interval.
CSV_HEADER = [
    "sequence",  # Monotonically increasing row number for this receiver session.
    "time_ms",  # Elapsed milliseconds measured by the laptop, not the Pico clock.
    "roll_deg",  # Filtered roll angle reported by the Pico.
    "pitch_deg",  # Filtered pitch angle reported by the Pico.
    "ax_g",  # Acceleration along the sensor X axis, in g.
    "ay_g",  # Acceleration along the sensor Y axis, in g.
    "az_g",  # Acceleration along the sensor Z axis, in g.
    "gx_dps",  # Angular velocity around the sensor X axis, in degrees/second.
    "gy_dps",  # Angular velocity around the sensor Y axis, in degrees/second.
    "gz_dps",  # Angular velocity around the sensor Z axis, in degrees/second.
    "status",  # Latest parsed state/event; RECORDING marks the button-selected interval.
]


def sanitize_session_label(label: str) -> str:
    """Make a short, readable filename component from a user-supplied label."""
    safe_label = re.sub(r"[^A-Za-z0-9_-]+", "_", label.strip()).strip("_-")
    if not safe_label:
        raise SystemExit("--label must include a letter or number")
    return safe_label[:48]


def default_csv_path(label: Optional[str] = None) -> str:
    """Create a timestamped session log, optionally labeled, under Documents."""
    output_dir = Path.home() / "Documents" / "AttitudeTrainer"
    output_dir.mkdir(parents=True, exist_ok=True)
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    label_part = f"{sanitize_session_label(label)}_" if label else ""
    filename = f"attitude_{label_part}{timestamp}.csv"
    return str(output_dir / filename)


def extract_session_label(
    args: list[str],
) -> Tuple[list[str], Optional[str]]:
    """Remove and validate the optional --label value before mode parsing."""
    if "--label" not in args:
        return args, None
    if args.count("--label") != 1:
        raise SystemExit("Specify --label only once")

    label_index = args.index("--label")
    if label_index + 1 >= len(args) or args[label_index + 1].startswith("--"):
        raise SystemExit("--label requires a test name")

    label = sanitize_session_label(args[label_index + 1])

    remaining_args = args[:label_index] + args[label_index + 2:]
    return remaining_args, label


def find_pico_port() -> str:
    """Return the only detected Pico port, or stop with a useful diagnostic."""
    ports = list(list_ports.comports())

    # Raspberry Pi's USB vendor ID is the strongest match. Descriptions and
    # manufacturer names are fallbacks for OS/driver combinations that omit it.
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

    # Choosing arbitrarily when several devices match could log data from the
    # wrong board, so ask the user to disconnect extras or name a port explicitly.
    if len(pico_ports) > 1:
        matches = "\n".join(f"  {port.device}: {port.description}" for port in pico_ports)
        raise SystemExit(
            "More than one Pico-like serial device was found. Disconnect extras or "
            f"specify a port explicitly:\n{matches}"
        )

    detected = "\n".join(f"  {port.device}: {port.description}" for port in ports)
    if not detected:
        detected = "  No serial ports detected."

    # Include the ports that were seen so connection and port-selection issues
    # can be diagnosed without opening a separate device-listing tool.
    raise SystemExit(
        "No Pico serial device found. Connect the Pico and stop VS Code's Serial "
        f"Monitor, then try again.\nDetected ports:\n{detected}"
    )


class SocketLineReader:
    """Turn a non-blocking TCP byte stream into newline-terminated messages."""

    def __init__(self, connection: socket.socket) -> None:
        self.connection = connection
        self.buffer = bytearray()

    def readline(self) -> bytes:
        while True:
            newline = self.buffer.find(b"\n")
            if newline >= 0:
                if newline > 1024:
                    raise ValueError("Wi-Fi telemetry line exceeded 1024 bytes")
                line = bytes(self.buffer[:newline + 1])
                del self.buffer[:newline + 1]
                return line
            if len(self.buffer) > 1024:
                raise ValueError("Wi-Fi telemetry line exceeded 1024 bytes")

            readable, _, _ = select.select([self.connection], [], [], 0.1)
            if not readable:
                return b""

            data = self.connection.recv(4096)
            if not data:
                raise ConnectionError("Pico closed the Wi-Fi telemetry connection")
            self.buffer.extend(data)


@contextmanager
def serial_reader(port: str, baud: int) -> Iterator[Callable[[], bytes]]:
    """Open the existing USB serial source and expose its line reader."""
    with serial.Serial(port, baud, timeout=0.1) as pico:
        yield pico.readline


@contextmanager
def wifi_reader(host: str, port: int) -> Iterator[Callable[[], bytes]]:
    """Connect to the Pico access point's TCP telemetry stream."""
    try:
        connection = socket.create_connection((host, port), timeout=10)
    except OSError as error:
        raise SystemExit(
            f"Unable to connect to Pico Wi-Fi telemetry at {host}:{port}: {error}"
        ) from error

    with connection:
        connection.setblocking(False)
        yield SocketLineReader(connection).readline


def run(
    reader_context: ContextManager[Callable[[], bytes]],
    source_description: str,
    output: str,
    window_seconds: float,
) -> None:
    """Receive Pico telemetry, continuously log it, and draw a rolling plot."""
    sequence = 0
    start = time.monotonic()  # Monotonic time avoids wall-clock jumps in elapsed time.
    status = "READY"  # Initial state before any startup or sensor message arrives.
    recording = False  # The button marks a segment; the CSV itself logs the full session.

    # Keep the latest measurements available between ATTITUDE packets. Status,
    # heartbeat, and button messages do not contain new sensor values.
    roll = pitch = 0.0
    ax_g = ay_g = az_g = gx_dps = gy_dps = gz_dps = 0.0
    have_sample = False

    # Interactive mode lets us update the plot from the same loop that reads
    # telemetry, instead of blocking on a separate plot window.
    plt.style.use("dark_background")
    plt.ion()
    figure, axes = plt.subplots(
        3, 1, figsize=(11, 8), sharex=True, gridspec_kw={"hspace": 0.34}
    )
    figure.patch.set_facecolor("#0b1220")
    figure.suptitle(
        "ATTITUDE TRAINER  |  LIVE TELEMETRY",
        fontsize=14,
        fontweight="bold",
        color="#e2e8f0",
    )

    # Deques are efficient for appending new samples and dropping old samples
    # from the left. The CSV is independent and retains the complete session.
    live_time = deque()
    live_roll = deque()
    live_pitch = deque()
    live_ax = deque()
    live_ay = deque()
    live_az = deque()
    live_gx = deque()
    live_gy = deque()
    live_gz = deque()

    palette = {
        "roll": "#60a5fa",
        "pitch": "#f472b6",
        "gx": "#f87171",
        "gy": "#fbbf24",
        "gz": "#34d399",
        "ax": "#a78bfa",
        "ay": "#22d3ee",
        "az": "#facc15",
    }

    for axis in axes:
        axis.set_facecolor("#111827")
        axis.grid(True, which="major", color="#64748b", alpha=0.34, linewidth=0.7)
        axis.minorticks_on()
        axis.grid(True, which="minor", color="#475569", alpha=0.13, linewidth=0.5)
        axis.yaxis.set_major_locator(MaxNLocator(nbins=5))
        axis.tick_params(colors="#cbd5e1", labelsize=8)
        axis.set_axisbelow(True)
        for spine in axis.spines.values():
            spine.set_color("#334155")

    axes[0].set_title("ATTITUDE", loc="left", fontsize=10, color="#e2e8f0")
    axes[0].set_ylabel("Degrees")
    roll_line, = axes[0].plot(
        [], [], label="Roll", color=palette["roll"], linewidth=1.7,
        marker="o", markersize=4, markevery=[-1]
    )
    pitch_line, = axes[0].plot(
        [], [], label="Pitch", color=palette["pitch"], linewidth=1.7,
        marker="o", markersize=4, markevery=[-1]
    )
    axes[0].axhline(0, color="#94a3b8", linestyle="--", linewidth=0.7, alpha=0.45)
    axes[0].legend(loc="upper left", fontsize=8, framealpha=0.75)

    axes[1].set_title("ANGULAR VELOCITY", loc="left", fontsize=10, color="#e2e8f0")
    axes[1].set_ylabel("Degrees/s")
    gx_line, = axes[1].plot(
        [], [], label="Gyro X", color=palette["gx"], linewidth=1.5,
        marker="o", markersize=3.5, markevery=[-1]
    )
    gy_line, = axes[1].plot(
        [], [], label="Gyro Y", color=palette["gy"], linewidth=1.5,
        marker="o", markersize=3.5, markevery=[-1]
    )
    gz_line, = axes[1].plot(
        [], [], label="Gyro Z", color=palette["gz"], linewidth=1.5,
        marker="o", markersize=3.5, markevery=[-1]
    )
    axes[1].axhline(0, color="#94a3b8", linestyle="--", linewidth=0.7, alpha=0.45)
    axes[1].legend(loc="upper left", fontsize=8, ncol=3, framealpha=0.75)

    axes[2].set_title("ACCELERATION", loc="left", fontsize=10, color="#e2e8f0")
    axes[2].set_ylabel("g")
    axes[2].set_xlabel("Time (seconds)")
    ax_line, = axes[2].plot(
        [], [], label="Accel X", color=palette["ax"], linewidth=1.5,
        marker="o", markersize=3.5, markevery=[-1]
    )
    ay_line, = axes[2].plot(
        [], [], label="Accel Y", color=palette["ay"], linewidth=1.5,
        marker="o", markersize=3.5, markevery=[-1]
    )
    az_line, = axes[2].plot(
        [], [], label="Accel Z", color=palette["az"], linewidth=1.5,
        marker="o", markersize=3.5, markevery=[-1]
    )
    axes[2].legend(loc="upper left", fontsize=8, ncol=3, framealpha=0.75)

    value_readouts = [
        axis.text(
            0.99, 0.94, "WAITING FOR DATA",
            transform=axis.transAxes,
            ha="right",
            va="top",
            fontsize=8,
            family="monospace",
            color="#f8fafc",
            bbox={
                "boxstyle": "round,pad=0.35",
                "facecolor": "#0f172a",
                "edgecolor": "#475569",
                "alpha": 0.94,
            },
        )
        for axis in axes
    ]
    stream_status = figure.text(
        0.01, 0.012, "WAITING FOR TELEMETRY",
        color="#94a3b8", fontsize=8, family="monospace"
    )
    figure.subplots_adjust(
        left=0.1, right=0.98, top=0.92, bottom=0.08, hspace=0.42
    )

    # The serial timeout lets the loop regain control regularly to update the
    # plot even when the Pico has not sent a complete line yet. The context
    # managers close the serial port and CSV cleanly when the window is closed.
    with reader_context as read_line, open(output, "w", newline="") as csv_file:
        writer = csv.writer(csv_file)
        writer.writerow(CSV_HEADER)  # Write the column names once, before samples.
        print(f"Reading {source_description}")
        print(f"Live plot window: {window_seconds:g} seconds")
        print(f"Full session CSV: {output}")

        # Closing the plot window ends the session. Each pass reads at most one
        # serial line, writes one time-stamped row, and refreshes the visible data.
        while plt.get_fignums():
            elapsed_s = time.monotonic() - start
            elapsed_ms = int(elapsed_s * 1000)
            raw = read_line()

            if raw:
                # Replace invalid UTF-8 rather than letting one malformed line
                # terminate the receiver and lose the rest of the session.
                line = raw.decode("utf-8", errors="replace").strip()
                if line:
                    print(line)

                    # These short text messages update the CSV status field.
                    # RECORDING is an annotation only: samples continue to be
                    # written before, during, and after the marked interval.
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
                        # The wire format is the label plus eight numeric values:
                        # roll, pitch, three accelerations, and three gyro rates.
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
                                # Keep the receiver alive but do not append this
                                # incomplete/invalid sample to the live plot.
                                print("IGNORED_MALFORMED_ATTITUDE")
                            else:
                                have_sample = True
                                status = "RECORDING" if recording else "LIVE"

                                # Only valid sensor packets enter the plot buffers;
                                # their x coordinate uses the laptop's elapsed time.
                                live_time.append(elapsed_s)
                                live_roll.append(roll)
                                live_pitch.append(pitch)
                                live_ax.append(ax_g)
                                live_ay.append(ay_g)
                                live_az.append(az_g)
                                live_gx.append(gx_dps)
                                live_gy.append(gy_dps)
                                live_gz.append(gz_dps)

            # Write one row on every pass, including passes that received only a
            # heartbeat or no line. In that case the measurement columns repeat
            # the most recently parsed sample while time and sequence advance.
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
            csv_file.flush()  # Keep recent samples on disk if the session stops unexpectedly.

            # Trim each plot buffer to the requested moving time window. The
            # synchronized deques always contain one entry per valid ATTITUDE.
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

            # Update existing Matplotlib lines instead of creating new ones on
            # every packet; relim/autoscale refreshes vertical ranges as needed.
            roll_line.set_data(live_time, live_roll)
            pitch_line.set_data(live_time, live_pitch)
            gx_line.set_data(live_time, live_gx)
            gy_line.set_data(live_time, live_gy)
            gz_line.set_data(live_time, live_gz)
            ax_line.set_data(live_time, live_ax)
            ay_line.set_data(live_time, live_ay)
            az_line.set_data(live_time, live_az)

            if have_sample:
                value_readouts[0].set_text(
                    f"ROLL  {roll:+.2f} deg\nPITCH {pitch:+.2f} deg"
                )
                value_readouts[1].set_text(
                    f"GX {gx_dps:+.2f} dps\n"
                    f"GY {gy_dps:+.2f} dps\n"
                    f"GZ {gz_dps:+.2f} dps"
                )
                value_readouts[2].set_text(
                    f"AX {ax_g:+.3f} g\n"
                    f"AY {ay_g:+.3f} g\n"
                    f"AZ {az_g:+.3f} g"
                )
                stream_status.set_text(
                    f"{status}  |  SAMPLES {len(live_time)}  |  WINDOW {window_seconds:g}s"
                )
                stream_status.set_color("#34d399" if recording else "#60a5fa")
            else:
                stream_status.set_text("WAITING FOR TELEMETRY")
                stream_status.set_color("#fbbf24")

            left = max(0.0, elapsed_s - window_seconds)
            right = max(window_seconds, elapsed_s)
            for axis in axes:
                axis.set_xlim(left, right)
                axis.relim()
                axis.autoscale_view(scalex=False)

            # Process GUI events and pause briefly so the laptop remains
            # responsive while telemetry input and the live plot are active.
            plt.pause(0.05)

    # Restore non-interactive plotting behavior after the receiver closes.
    plt.ioff()


def main() -> None:
    """Select USB serial or Wi-Fi telemetry, then start the receiver."""
    args, session_label = extract_session_label(sys.argv[1:])

    if args and args[0] == "--wifi":
        wifi_args = args[1:]
        if len(wifi_args) > 4:
            raise SystemExit(
                "Usage: ground_station.py --wifi [HOST] [PORT] [CSV_PATH] "
                "[WINDOW_SECONDS] [--label TEST_NAME]"
            )
        host = wifi_args[0] if wifi_args else "192.168.4.1"
        port = int(wifi_args[1]) if len(wifi_args) > 1 else 4242
        output = (
            wifi_args[2] if len(wifi_args) > 2
            else default_csv_path(session_label)
        )
        window_seconds = float(wifi_args[3]) if len(wifi_args) > 3 else 20.0
        reader_context = wifi_reader(host, port)
        source_description = f"Wi-Fi {host}:{port}"
    else:
        # Usage: ground_station.py [PORT] [BAUD] [CSV_PATH] [WINDOW_SECONDS].
        # With no PORT, use USB identification to find exactly one connected Pico.
        if len(args) > 4:
            raise SystemExit(
                "Usage: ground_station.py [PORT] [BAUD] [CSV_PATH] "
                "[WINDOW_SECONDS] [--label TEST_NAME]"
            )
        port = args[0] if args else find_pico_port()
        baud = int(args[1]) if len(args) > 1 else 115200
        output = args[2] if len(args) > 2 else default_csv_path(session_label)
        window_seconds = float(args[3]) if len(args) > 3 else 20.0
        reader_context = serial_reader(port, baud)
        source_description = f"USB serial {port} at {baud} baud"

    # A non-positive or tiny window is not useful for a scrolling plot.
    if window_seconds < 1:
        raise SystemExit("WINDOW_SECONDS must be at least 1")
    run(reader_context, source_description, output, window_seconds)


if __name__ == "__main__":
    main()
