import json
import os
import sys
import tempfile
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import aiohttp

from support import MusicdInstance, PC_DIR, player, state
from test_token import TOKEN, TokenMusicd

sys.path.insert(0, str(PC_DIR))
import metrics  # noqa: E402
import musicd  # noqa: E402


MIB = 1024 * 1024
CLK_TCK = os.sysconf("SC_CLK_TCK")
PAGE_SIZE = os.sysconf("SC_PAGE_SIZE")


def process_stat(pid: int, name: str, utime: int, stime: int, rss_pages: int) -> str:
    rest = ["S"] + ["0"] * 10 + [str(utime), str(stime)] + ["0"] * 8 + [str(rss_pages)]
    return f"{pid} ({name}) " + " ".join(rest) + "\n"


class FakeClock:
    def __init__(self, value: float = 10.0):
        self.value = value

    def __call__(self) -> float:
        return self.value


class ExtendedMetricsUnitTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="musicd-extra-")
        self.addCleanup(self._tmp.cleanup)
        root = Path(self._tmp.name)
        self.proc = root / "proc"
        self.sys = root / "sys"
        self.proc.mkdir()
        self.sys.mkdir()
        self.clock = FakeClock()

    def write(self, path: Path, text: str) -> None:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def collector(self, disk_path="/"):
        return metrics.MetricsCollector(
            proc_root=str(self.proc),
            sys_root=str(self.sys),
            disk_path=disk_path,
            clock=self.clock,
        )

    def test_gpu_sysfs_metrics_and_missing_gpu(self):
        card = self.sys / "class/drm/card0/device"
        self.write(card / "gpu_busy_percent", "42\n")
        self.write(card / "mem_info_vram_used", str(2 * 1024 * MIB))
        self.write(card / "mem_info_vram_total", str(8 * 1024 * MIB))
        self.write(card / "hwmon/hwmon0/temp1_input", "51000\n")

        gpu = self.collector().collect_extras()["gpu"]
        self.assertEqual(gpu["load"], 42.0)
        self.assertEqual(gpu["temp"], 51.0)
        self.assertEqual(gpu["vram_used"], 2048)
        self.assertEqual(gpu["vram_total"], 8192)

        empty = self.proc.parent / "empty-sys"
        empty.mkdir()
        collector = metrics.MetricsCollector(
            proc_root=str(self.proc), sys_root=str(empty), clock=self.clock
        )
        self.assertIsNone(collector.collect_extras()["gpu"])

    def test_network_picks_route_interface_and_computes_rates(self):
        self.write(
            self.proc / "net/route",
            "Iface\tDestination\tGateway\tFlags\tRefCnt\tUse\tMetric\tMask\tMTU\tWindow\tIRTT\n"
            "eth0\t00000000\t0100000A\t0003\t0\t0\t100\t00000000\t0\t0\t0\n",
        )
        self.write(
            self.proc / "net/dev",
            "Inter-|   Receive                                                |  Transmit\n"
            " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n"
            "    lo: 1000 10 0 0 0 0 0 0 1000 10 0 0 0 0 0 0\n"
            "  eth0: 1000 10 0 0 0 0 0 0 500 10 0 0 0 0 0 0\n"
            " wlan0: 9000 10 0 0 0 0 0 0 9000 10 0 0 0 0 0 0\n",
        )
        c = self.collector()
        first = c.collect_extras()["network"]
        self.assertEqual(first["iface"], "eth0")
        self.assertIsNone(first["rx_bps"])
        self.assertIsNone(first["tx_bps"])

        self.clock.value += 2.0
        self.write(
            self.proc / "net/dev",
            "Inter-|   Receive                                                |  Transmit\n"
            " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n"
            "    lo: 9999 10 0 0 0 0 0 0 9999 10 0 0 0 0 0 0\n"
            "  eth0: 5000 10 0 0 0 0 0 0 2500 10 0 0 0 0 0 0\n"
            " wlan0: 9000 10 0 0 0 0 0 0 9000 10 0 0 0 0 0 0\n",
        )
        second = c.collect_extras()["network"]
        self.assertEqual(second["rx_bps"], 2000.0)
        self.assertEqual(second["tx_bps"], 1000.0)

    def test_processes_report_cpu_memory_and_top_order(self):
        first_pages = (256 * MIB) // PAGE_SIZE
        second_pages = (512 * MIB) // PAGE_SIZE
        self.write(self.proc / "100/stat", process_stat(100, "first", 100, 0, first_pages))
        self.write(self.proc / "200/stat", process_stat(200, "second", 100, 0, second_pages))
        c = self.collector()
        first = c.collect_extras()["processes"]
        self.assertEqual([p["name"] for p in first], ["second", "first"])
        self.assertEqual(first[0]["mem_mib"], 512)
        self.assertEqual(first[1]["mem_mib"], 256)
        self.assertEqual(first[0]["cpu"], 0.0)

        self.clock.value += 1.0
        self.write(
            self.proc / "100/stat",
            process_stat(100, "first", 100 + 50, 0, first_pages),
        )
        self.write(
            self.proc / "200/stat",
            process_stat(200, "second", 100 + 10, 0, second_pages),
        )
        second = c.collect_extras()["processes"]
        self.assertEqual([p["name"] for p in second], ["first", "second"])
        self.assertAlmostEqual(second[0]["cpu"], round(50.0 / CLK_TCK * 100, 1), places=1)
        self.assertAlmostEqual(second[1]["cpu"], round(10.0 / CLK_TCK * 100, 1), places=1)

    def test_disks_include_mounts_and_selected_disk(self):
        self.write(
            self.proc / "mounts",
            "proc /proc proc rw 0 0\n"
            "tmpfs /run tmpfs rw 0 0\n"
            "/dev/nvme0n1p2 / ext4 rw 0 0\n"
            "/dev/nvme0n1p1 /boot vfat rw 0 0\n"
            "/dev/sda1 /home ext4 rw 0 0\n"
            "/dev/sda2 /srv\\040data ext4 rw 0 0\n",
        )

        def fake_statvfs(path):
            sizes = {
                "/": (256000, 128000),
                "/boot": (100000, 80000),
                "/home": (200000, 50000),
                "/srv data": (50000, 40000),
            }
            if path not in sizes:
                raise OSError("no mount")
            blocks, avail = sizes[path]
            return SimpleNamespace(f_frsize=4096, f_blocks=blocks, f_bavail=avail)

        with mock.patch.object(metrics.os, "statvfs", side_effect=fake_statvfs):
            data = self.collector(disk_path="/home").collect_extras()
        self.assertEqual(data["disk"], "/home")
        self.assertEqual(
            [d["path"] for d in data["disks"]],
            ["/home", "/", "/boot", "/srv data"],
        )
        root = next(d for d in data["disks"] if d["path"] == "/")
        self.assertEqual(root["used_mib"], 500)
        self.assertEqual(root["total_mib"], 1000)

    def test_clock_reports_epoch_and_local_offset(self):
        fixed = 1767225570
        collector = metrics.MetricsCollector(
            proc_root=str(self.proc),
            sys_root=str(self.sys),
            clock=self.clock,
            wall_clock=lambda: float(fixed),
        )
        clock = collector.collect_extras()["clock"]
        self.assertEqual(set(clock), {"epoch", "offset"})
        self.assertEqual(clock["epoch"], fixed)
        self.assertEqual(clock["offset"], time.localtime(fixed).tm_gmtoff)

    def test_cli_disk_option_and_bridge_payload(self):
        args = musicd.parse_args(["--disk", "/home"])
        self.assertEqual(args.disk, "/home")

        class StubCollector:
            disk_path = "/data"

            def collect(self):
                return {
                    "cpu": None,
                    "temp": None,
                    "ram_used": 1,
                    "ram_total": 2,
                    "disk_used": 3,
                    "disk_total": 4,
                    "uptime": 5,
                }

            def collect_extras(self):
                return {
                    "gpu": None,
                    "network": {"iface": None, "rx_bps": None, "tx_bps": None},
                    "processes": [],
                    "disks": [],
                    "disk": "/data",
                }

        bridge = musicd.Bridge(96, (5, 7, 10), 0.4, collector=StubCollector())
        self.assertEqual(bridge.telemetry["disk"], "/data")
        self.assertIn("system", bridge.payload())
        self.assertNotIn("telemetry", bridge.payload())


class ExtendedTelemetryIntegrationTest(unittest.IsolatedAsyncioTestCase):
    async def test_telemetry_http_and_ws_endpoints(self):
        inst = MusicdInstance(state(), interval=0.05)
        await inst.start()
        self.addAsyncCleanup(inst.stop)
        async with aiohttp.ClientSession() as session:
            async with session.get(f"{inst.url}/telemetry") as resp:
                self.assertEqual(resp.status, 200)
                telemetry = await resp.json()
            self.assertEqual(
                set(telemetry), {"gpu", "network", "processes", "disks", "disk", "clock"}
            )
            self.assertEqual(set(telemetry["clock"]), {"epoch", "offset"})
            self.assertIsInstance(telemetry["clock"]["epoch"], int)
            self.assertIsInstance(telemetry["clock"]["offset"], int)
            self.assertIsInstance(telemetry["network"], dict)
            self.assertIsInstance(telemetry["processes"], list)
            self.assertIsInstance(telemetry["disks"], list)
            self.assertIsInstance(telemetry["disk"], str)

            async with session.ws_connect(f"{inst.url}/telemetry/ws") as ws:
                initial = await ws.receive_json(timeout=2)
                self.assertEqual(set(initial), set(telemetry))
                update = await ws.receive_json(timeout=2.5)
                self.assertEqual(set(update), set(telemetry))

    async def test_telemetry_endpoints_require_token(self):
        inst = TokenMusicd(state(player("mock.player", title="T")))
        await inst.start()
        self.addAsyncCleanup(inst.stop)
        async with aiohttp.ClientSession() as session:
            for url in (f"{inst.url}/telemetry", f"{inst.url}/telemetry/ws"):
                async with session.get(url) as resp:
                    self.assertEqual(resp.status, 401)
                async with session.get(url, params={"token": "wrong"}) as resp:
                    self.assertEqual(resp.status, 401)
            async with session.get(f"{inst.url}/telemetry", params={"token": TOKEN}) as resp:
                self.assertEqual(resp.status, 200)
                self.assertEqual(
                    set(await resp.json()),
                    {"gpu", "network", "processes", "disks", "disk", "clock"},
                )
            with self.assertRaises(aiohttp.WSServerHandshakeError) as ctx:
                await session.ws_connect(f"{inst.url}/telemetry/ws")
            self.assertEqual(ctx.exception.status, 401)
            async with session.ws_connect(
                f"{inst.url}/telemetry/ws",
                headers={"Authorization": f"Bearer {TOKEN}"},
            ) as ws:
                initial = await ws.receive_json(timeout=2)
                self.assertEqual(
                    set(initial),
                    {"gpu", "network", "processes", "disks", "disk", "clock"},
                )


if __name__ == "__main__":
    unittest.main()
