"""Host-side tests for telemetry stream framing and ground-station CLI setup."""

import csv
import socket
import tempfile
import unittest
from contextlib import nullcontext
from pathlib import Path
from unittest.mock import patch

import matplotlib

matplotlib.use("Agg")

from attitude_trainer import ground_station
from attitude_trainer.ground_station import (
    SocketLineReader,
    default_csv_path,
    main,
)


class DefaultCsvPathTests(unittest.TestCase):
    def test_creates_default_log_directory_outside_repository(self) -> None:
        with tempfile.TemporaryDirectory() as home:
            with patch("attitude_trainer.ground_station.Path.home",
                       return_value=Path(home)):
                output = Path(default_csv_path())
                self.assertTrue(output.parent.is_dir())

        self.assertEqual(output.parent, Path(home) / "Documents" / "AttitudeTrainer")
        self.assertRegex(output.name, r"^attitude_\d{8}_\d{6}\.csv$")

    def test_includes_a_sanitized_label_in_the_default_filename(self) -> None:
        with tempfile.TemporaryDirectory() as home:
            with patch("attitude_trainer.ground_station.Path.home",
                       return_value=Path(home)):
                output = Path(default_csv_path("bench test #1"))

        self.assertRegex(
            output.name, r"^attitude_bench_test_1_\d{8}_\d{6}\.csv$"
        )


class SocketLineReaderTests(unittest.TestCase):
    def setUp(self) -> None:
        self.sender, self.receiver = socket.socketpair()
        self.reader = SocketLineReader(self.receiver)

    def tearDown(self) -> None:
        self.sender.close()
        self.receiver.close()

    def test_reads_split_and_coalesced_lines(self) -> None:
        self.sender.sendall(b"ATTITUDE,1,2")
        self.assertEqual(self.reader.readline(), b"")

        self.sender.sendall(b",3\nHEART")
        self.sender.sendall(b"BEAT,1000\n")
        self.assertEqual(self.reader.readline(), b"ATTITUDE,1,2,3\n")
        self.assertEqual(self.reader.readline(), b"HEARTBEAT,1000\n")

    def test_reports_closed_connection(self) -> None:
        self.sender.close()
        with self.assertRaises(ConnectionError):
            self.reader.readline()

    def test_rejects_oversized_line(self) -> None:
        self.sender.sendall(b"x" * 1025 + b"\n")
        with self.assertRaisesRegex(ValueError, "exceeded 1024 bytes"):
            self.reader.readline()


class SerialLineReaderTests(unittest.TestCase):
    class FakeSerial:
        def __init__(self) -> None:
            self.buffer = bytearray()

        @property
        def in_waiting(self) -> int:
            return len(self.buffer)

        def read(self, size: int) -> bytes:
            data = bytes(self.buffer[:size])
            del self.buffer[:size]
            return data

    def test_reads_complete_lines_and_keeps_partial_data_buffered(self) -> None:
        source = self.FakeSerial()
        reader = ground_station.SerialLineReader(source)
        self.assertEqual(reader.readline(), b"")

        source.buffer.extend(b"ATTITUDE,1,2\nHEART")
        self.assertEqual(reader.readline(), b"ATTITUDE,1,2\n")
        self.assertEqual(reader.readline(), b"")

        source.buffer.extend(b"BEAT,1000\n")
        self.assertEqual(reader.readline(), b"HEARTBEAT,1000\n")


class CalibrationPlotTests(unittest.TestCase):
    def test_calibration_clears_only_attitude_history_and_keeps_full_csv(self) -> None:
        telemetry = [
            b"ATTITUDE,12,-4,0.2,0.3,0.9,1.1,2.2,3.3\n",
            b"CALIBRATED,1\n",
            b"ATTITUDE,1,2,0.4,0.5,0.8,1.4,2.5,3.6\n",
        ]
        messages = iter(telemetry + [b""])
        read_count = 0
        plotted = []
        plotted_frames = 0

        def read_line() -> bytes:
            nonlocal read_count
            message = next(messages, b"")
            read_count += 1
            return message

        def figures_open():
            return [] if plotted_frames else [1]

        def capture_plot(*_args) -> None:
            nonlocal plotted_frames
            axes = ground_station.plt.gcf().axes
            plotted.append({
                "status": ground_station.plt.gcf().texts[-1].get_text(),
                "attitude": [
                    list(line.get_ydata()) for line in axes[0].lines[:2]
                ],
                "gyro": [
                    list(line.get_ydata()) for line in axes[1].lines[:3]
                ],
                "accel": [
                    list(line.get_ydata()) for line in axes[2].lines[:3]
                ],
            })
            plotted_frames += 1

        with tempfile.TemporaryDirectory() as directory:
            output = str(Path(directory) / "calibration.csv")
            with patch.object(
                ground_station.plt, "get_fignums", side_effect=figures_open
            ), patch.object(
                ground_station.plt, "pause", side_effect=capture_plot
            ):
                ground_station.run(
                    nullcontext(read_line), "calibration test", output, 20.0
                )
            ground_station.plt.close("all")

            with open(output, newline="", encoding="utf-8") as csv_file:
                rows = list(csv.DictReader(csv_file))

        self.assertEqual(len(plotted), 1)
        self.assertEqual(plotted[0]["attitude"], [[1.0], [2.0]])
        self.assertRegex(
            plotted[0]["status"],
            r"CAL RESET \d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}$",
        )
        self.assertEqual(plotted[0]["gyro"], [[1.1, 1.4], [2.2, 2.5], [3.3, 3.6]])
        self.assertEqual(plotted[0]["accel"], [
            [0.2, 0.4], [0.3, 0.5], [0.9, 0.8]
        ])
        self.assertEqual(len(rows), 3)
        self.assertEqual(rows[1]["status"], "CALIBRATED")
        self.assertEqual(rows[1]["roll_deg"], "12.0")


class TelemetryStatusTests(unittest.TestCase):
    def test_heartbeat_keeps_live_status_after_sensor_data_arrives(self) -> None:
        telemetry = [
            b"ATTITUDE,12,-4,0.2,0.3,0.9,1.1,2.2,3.3\n",
            b"HEARTBEAT,1000\n",
            b"",
        ]
        messages = iter(telemetry)
        plotted = []
        frames = 0

        def read_line() -> bytes:
            return next(messages)

        def figures_open():
            return [] if frames else [1]

        def capture_plot(*_args) -> None:
            nonlocal frames
            plotted.append(ground_station.plt.gcf().texts[-1].get_text())
            frames += 1

        with tempfile.TemporaryDirectory() as directory:
            output = str(Path(directory) / "status.csv")
            with patch.object(
                ground_station.plt, "get_fignums", side_effect=figures_open
            ), patch.object(
                ground_station.plt, "pause", side_effect=capture_plot
            ):
                ground_station.run(
                    nullcontext(read_line), "status test", output, 20.0
                )
            ground_station.plt.close("all")

            with open(output, newline="", encoding="utf-8") as csv_file:
                rows = list(csv.DictReader(csv_file))

        self.assertIn("LIVE", plotted[0])
        self.assertNotIn("READY", plotted[0])
        self.assertEqual(rows[1]["status"], "LIVE")

    def test_csv_keeps_pico_sample_time_when_receive_times_match(self) -> None:
        telemetry = [
            b"ATTITUDE,12,-4,0.2,0.3,0.9,1.1,2.2,3.3,1000\n",
            b"ATTITUDE,13,-3,0.4,0.5,0.8,1.4,2.5,3.6,1050\n",
            b"",
        ]
        messages = iter(telemetry)
        frames = 0
        plotted_sample_times = []

        def read_line() -> bytes:
            return next(messages)

        def figures_open():
            return [] if frames else [1]

        def capture_plot(*_args) -> None:
            nonlocal frames
            plotted_sample_times.append(
                list(ground_station.plt.gcf().axes[0].lines[0].get_xdata())
            )
            frames += 1

        clock = iter([100.0, 100.001, 100.0015, 100.002])
        with tempfile.TemporaryDirectory() as directory:
            output = str(Path(directory) / "sample-times.csv")
            with patch.object(
                ground_station.time, "monotonic", side_effect=clock
            ), patch.object(
                ground_station.plt, "get_fignums", side_effect=figures_open
            ), patch.object(
                ground_station.plt, "pause", side_effect=capture_plot
            ):
                ground_station.run(
                    nullcontext(read_line), "sample timing test", output, 20.0
                )
            ground_station.plt.close("all")

            with open(output, newline="", encoding="utf-8") as csv_file:
                rows = list(csv.DictReader(csv_file))

        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[0]["time_ms"], rows[1]["time_ms"])
        self.assertEqual(rows[0]["device_time_ms"], "1000")
        self.assertEqual(rows[1]["device_time_ms"], "1050")
        self.assertAlmostEqual(
            plotted_sample_times[0][1] - plotted_sample_times[0][0], 0.05
        )

    def test_heartbeat_recovers_recording_state_when_toggle_event_is_missing(self) -> None:
        telemetry = [
            b"ATTITUDE,12,-4,0.2,0.3,0.9,1.1,2.2,3.3\n",
            b"HEARTBEAT,1000,ON\n",
            b"",
        ]
        messages = iter(telemetry)
        plotted = []
        frames = 0

        def read_line() -> bytes:
            return next(messages)

        def figures_open():
            return [] if frames else [1]

        def capture_plot(*_args) -> None:
            nonlocal frames
            plotted.append(ground_station.plt.gcf().texts[-1].get_text())
            frames += 1

        with tempfile.TemporaryDirectory() as directory:
            output = str(Path(directory) / "recording-status.csv")
            with patch.object(
                ground_station.plt, "get_fignums", side_effect=figures_open
            ), patch.object(
                ground_station.plt, "pause", side_effect=capture_plot
            ):
                ground_station.run(
                    nullcontext(read_line), "recording status test", output, 20.0
                )
            ground_station.plt.close("all")

            with open(output, newline="", encoding="utf-8") as csv_file:
                rows = list(csv.DictReader(csv_file))

        self.assertIn("RECORDING", plotted[0])
        self.assertEqual(rows[1]["status"], "RECORDING")


class HandheldDisconnectPlotTests(unittest.TestCase):
    def test_disconnect_clears_stale_plot_and_reconnect_resumes(self) -> None:
        telemetry = [
            b"ATTITUDE,12,-4,0.2,0.3,0.9,1.1,2.2,3.3\n",
            b"",
            b"",
            b"HEARTBEAT,3100\n",
            b"ATTITUDE,2,3,0.4,0.5,0.8,1.4,2.5,3.6\n",
            b"",
        ]
        messages = iter(telemetry)
        plotted_frames = 0
        plotted = []

        def read_line() -> bytes:
            return next(messages, b"")

        def figures_open():
            return [] if plotted_frames == 3 else [1]

        def capture_plot(*_args) -> None:
            nonlocal plotted_frames
            figure = ground_station.plt.gcf()
            axes = figure.axes
            plotted.append({
                "status": figure.texts[-1].get_text(),
                "readout": axes[0].texts[0].get_text(),
                "roll": list(axes[0].lines[0].get_ydata()),
                "gyro": list(axes[1].lines[0].get_ydata()),
            })
            plotted_frames += 1

        monotonic_times = iter([
            100.0, 100.0, 100.0, 103.1, 103.2, 103.25, 103.3
        ])
        with tempfile.TemporaryDirectory() as directory:
            output = str(Path(directory) / "disconnect.csv")
            with patch.object(
                ground_station.time, "monotonic", side_effect=monotonic_times
            ), patch.object(
                ground_station.plt, "get_fignums", side_effect=figures_open
            ), patch.object(
                ground_station.plt, "pause", side_effect=capture_plot
            ):
                ground_station.run(
                    nullcontext(read_line), "disconnect test", output, 20.0
                )
            ground_station.plt.close("all")

            with open(output, newline="", encoding="utf-8") as csv_file:
                rows = list(csv.DictReader(csv_file))

        self.assertEqual(len(plotted), 3)
        self.assertEqual(plotted[0]["roll"], [12.0])
        self.assertEqual(plotted[1]["roll"], [])
        self.assertEqual(plotted[1]["gyro"], [])
        self.assertEqual(plotted[1]["readout"], "HANDHELD DISCONNECTED")
        self.assertEqual(plotted[1]["status"], "HANDHELD DISCONNECTED")
        self.assertEqual(plotted[2]["roll"], [2.0])
        self.assertEqual(rows[1]["status"], "DISCONNECTED")


class WifiCliTests(unittest.TestCase):
    def test_defaults_to_access_point_ip_when_host_is_omitted(self) -> None:
        with tempfile.TemporaryDirectory() as home:
            with patch("attitude_trainer.ground_station.Path.home",
                       return_value=Path(home)):
                with patch("sys.argv", ["ground_station.py", "--wifi"]):
                    with patch("attitude_trainer.ground_station.wifi_reader") as wifi_reader:
                        with patch("attitude_trainer.ground_station.run") as run:
                            main()

            wifi_reader.assert_called_once_with("192.168.4.1", 4242)
            self.assertEqual(run.call_args.args[1], "Wi-Fi 192.168.4.1:4242")
            self.assertEqual(
                Path(run.call_args.args[2]).parent,
                Path(home) / "Documents" / "AttitudeTrainer",
            )

    def test_uses_label_for_default_csv_name(self) -> None:
        with tempfile.TemporaryDirectory() as home:
            with patch("attitude_trainer.ground_station.Path.home",
                       return_value=Path(home)):
                with patch("sys.argv", [
                    "ground_station.py", "--wifi", "--label", "bench_02"
                ]):
                    with patch("attitude_trainer.ground_station.wifi_reader"):
                        with patch("attitude_trainer.ground_station.run") as run:
                            main()

            output = Path(run.call_args.args[2])

        self.assertRegex(output.name, r"^attitude_bench_02_\d{8}_\d{6}\.csv$")

    def test_preserves_explicit_csv_path(self) -> None:
        with patch("sys.argv", [
            "ground_station.py", "--wifi", "192.168.4.1", "4242", "demo.csv"
        ]):
            with patch("attitude_trainer.ground_station.wifi_reader"):
                with patch("attitude_trainer.ground_station.run") as run:
                    main()

        self.assertEqual(run.call_args.args[2], "demo.csv")


class UsbCliTests(unittest.TestCase):
    def test_preserves_explicit_csv_path(self) -> None:
        with patch("sys.argv", [
            "ground_station.py", "/dev/test", "115200", "demo.csv"
        ]):
            with patch("attitude_trainer.ground_station.serial_reader"):
                with patch("attitude_trainer.ground_station.run") as run:
                    main()

        self.assertEqual(run.call_args.args[2], "demo.csv")


if __name__ == "__main__":
    unittest.main()
