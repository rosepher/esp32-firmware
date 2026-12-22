import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

from support import PC_DIR

sys.path.insert(0, str(PC_DIR))
import metrics  # noqa: E402


class MetricsUnitTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="musicd-metrics-")
        self.addCleanup(self._tmp.cleanup)
        root = Path(self._tmp.name)
        self.proc = root / "proc"
        self.sys = root / "sys"
        self.proc.mkdir()
        self.sys.mkdir()

    def write(self, path: Path, text: str) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def collector(self, disk_path="/"):
        return metrics.MetricsCollector(
            proc_root=str(self.proc), sys_root=str(self.sys), disk_path=disk_path
        )

    def write_basic(self):
        self.write(
            self.proc / "meminfo",
            "MemTotal:       33554432 kB\n"
            "MemFree:         1048576 kB\n"
            "MemAvailable:   25165824 kB\n",
        )
        self.write(self.proc / "uptime", "12345.67 100.00\n")
        self.write(self.sys / "class/thermal/thermal_zone0/temp", "48500\n")

    def test_collects_cpu_delta_temp_ram_disk_and_uptime(self):
        self.write_basic()
        self.write(self.proc / "stat", "cpu  100 0 100 800 0 0 0 0 0 0\n")
        vfs = SimpleNamespace(
            f_frsize=4096,
            f_blocks=256000,
            f_bavail=128000,
        )
        with mock.patch.object(metrics.os, "statvfs", return_value=vfs):
            m = self.collector()
            first = m.collect()
            self.assertIsNone(first["cpu"])
            self.assertEqual(first["temp"], 48.5)
            self.assertEqual(first["ram_used"], 8192)
            self.assertEqual(first["ram_total"], 32768)
            self.assertEqual(first["disk_used"], 500)
            self.assertEqual(first["disk_total"], 1000)
            self.assertEqual(first["uptime"], 12345)

            self.write(self.proc / "stat", "cpu  200 0 200 1200 0 0 0 0 0 0\n")
            second = m.collect()
            self.assertAlmostEqual(second["cpu"], 33.3, places=1)
            self.assertEqual(second["ram_used"], 8192)

    def test_missing_sources_become_none(self):
        with mock.patch.object(metrics.os, "statvfs", side_effect=OSError("no disk")):
            data = self.collector().collect()
        self.assertEqual(
            set(data),
            {"cpu", "temp", "ram_used", "ram_total", "disk_used", "disk_total", "uptime"},
        )
        for value in data.values():
            self.assertIsNone(value)

    def test_bad_thermal_sensor_and_meminfo_fallback(self):
        self.write(self.proc / "meminfo", "MemTotal: 2048 kB\nMemFree: 1024 kB\n")
        self.write(self.sys / "class/thermal/thermal_zone0/temp", "garbage\n")
        self.write(self.sys / "class/thermal/thermal_zone1/temp", "51000\n")
        data = self.collector().collect()
        self.assertEqual(data["temp"], 51.0)
        self.assertEqual(data["ram_total"], 2)
        self.assertEqual(data["ram_used"], 1)

    def test_cpu_no_delta_and_tiny_delta(self):
        self.write(self.proc / "stat", "cpu  10 0 10 80 0 0 0 0 0 0\n")
        m = self.collector()
        self.assertIsNone(m.collect()["cpu"])
        self.write(self.proc / "stat", "cpu  10 0 10 80 0 0 0 0 0 0\n")
        self.assertIsNone(m.collect()["cpu"])
        self.write(self.proc / "stat", "cpu  11 0 10 81 0 0 0 0 0 0\n")
        self.assertEqual(m.collect()["cpu"], 50.0)


if __name__ == "__main__":
    unittest.main()
