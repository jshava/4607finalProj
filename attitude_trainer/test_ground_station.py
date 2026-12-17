"""Host-side tests for telemetry stream framing and ground-station CLI setup."""

import socket
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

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
