import unittest

import aiohttp

from support import MusicdInstance, run_once, state

SYSTEM_KEYS = {
    "cpu",
    "temp",
    "ram_used",
    "ram_total",
    "disk_used",
    "disk_total",
    "uptime",
}


class SystemTelemetryTest(unittest.IsolatedAsyncioTestCase):
    def assert_system(self, system):
        self.assertIsInstance(system, dict)
        self.assertEqual(set(system), SYSTEM_KEYS)
        if system["cpu"] is not None:
            self.assertIsInstance(system["cpu"], (int, float))
            self.assertGreaterEqual(system["cpu"], 0)
            self.assertLessEqual(system["cpu"], 100)
        if system["temp"] is not None:
            self.assertIsInstance(system["temp"], (int, float))
        for used, total in (
            ("ram_used", "ram_total"),
            ("disk_used", "disk_total"),
        ):
            if system[total] is not None:
                self.assertIsInstance(system[total], int)
                self.assertIsInstance(system[used], int)
                self.assertGreaterEqual(system[used], 0)
                self.assertLessEqual(system[used], system[total])
        if system["uptime"] is not None:
            self.assertIsInstance(system["uptime"], int)
            self.assertGreaterEqual(system["uptime"], 0)

    def test_once_prints_system_telemetry(self):
        with run_once(state()) as (proc, parsed, _):
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("system", parsed)
            self.assert_system(parsed["system"])

    async def start(self, *players):
        inst = MusicdInstance(state(*players), interval=0.05)
        await inst.start()
        self.addAsyncCleanup(inst.stop)
        return inst

    async def test_initial_state_contains_system(self):
        inst = await self.start()
        data = await inst.wait_state(lambda s: "system" in s)
        self.assertEqual(data["status"], "Stopped")
        self.assert_system(data["system"])

        async with aiohttp.ClientSession() as session:
            async with session.ws_connect(f"{inst.url}/ws") as ws:
                initial = await ws.receive_json(timeout=2)
                self.assertEqual(initial["status"], "Stopped")
                self.assert_system(initial["system"])

    async def test_broadcasts_telemetry_while_stopped(self):
        inst = await self.start()
        await inst.wait_state(lambda s: "system" in s)

        async with aiohttp.ClientSession() as session:
            async with session.ws_connect(f"{inst.url}/ws") as ws:
                initial = await ws.receive_json(timeout=2)
                update = await ws.receive_json(timeout=2.5)
                self.assertEqual(update["status"], "Stopped")
                self.assertEqual(update["title"], initial["title"])
                self.assertEqual(update["position"], initial["position"])
                self.assert_system(update["system"])


if __name__ == "__main__":
    unittest.main()
