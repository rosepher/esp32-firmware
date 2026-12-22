import asyncio
import unittest

from support import MusicdInstance, player, state

SYSTEM_KEYS = {
    "cpu",
    "temp",
    "ram_used",
    "ram_total",
    "disk_used",
    "disk_total",
    "uptime",
}


class SelectionTest(unittest.IsolatedAsyncioTestCase):
    async def start(self, *players, interval=0.05):
        inst = MusicdInstance(state(*players), interval=interval)
        await inst.start()
        self.addAsyncCleanup(inst.stop)
        return inst

    async def test_state_fields_and_clamping(self):
        inst = await self.start(
            player(
                "mock.player",
                status="Playing",
                title="Track",
                artist="Artist",
                album="Album",
                length=228_500_000,
                position=79_250_000,
            )
        )
        data = await inst.wait_state(lambda s: s["status"] == "Playing")
        system = data.pop("system", None)
        self.assertIsInstance(system, dict)
        self.assertEqual(set(system), SYSTEM_KEYS)
        self.assertEqual(
            data,
            {
                "status": "Playing",
                "title": "Track",
                "artist": "Artist",
                "album": "Album",
                "duration": 228.5,
                "position": 79.25,
                "art": None,
                "player": "mock.player",
            },
        )

        inst.update(lambda d: d["players"][0].update(length=100_000_000, position=150_000_000))
        data = await inst.wait_state(lambda s: s["position"] == 100.0)
        self.assertEqual(data["duration"], 100.0)
        self.assertEqual(data["position"], 100.0)

    async def test_playing_beats_paused_and_active_playing_stays(self):
        inst = await self.start(
            player("first.player", status="Paused", title="First"),
            player("second.player", status="Playing", title="Second"),
        )
        data = await inst.wait_state(lambda s: s["player"] == "second.player")
        self.assertEqual(data["status"], "Playing")

        # Both playing: the current active player stays active.
        inst.update(lambda d: d["players"][0].update(status="Playing"))
        await inst.wait_state(lambda s: s["player"] == "second.player")
        await asyncio.sleep(0.15)
        self.assertEqual((await inst.get_state())["player"], "second.player")

    async def test_switches_when_active_stops_playing(self):
        inst = await self.start(
            player("a.player", status="Playing", title="A"),
            player("b.player", status="Playing", title="B"),
        )
        await inst.wait_state(lambda s: s["player"] == "a.player")

        inst.update(lambda d: d["players"][0].update(status="Paused"))
        data = await inst.wait_state(lambda s: s["player"] == "b.player")
        self.assertEqual(data["status"], "Playing")

    async def test_paused_choice_prefers_active_then_first_with_title(self):
        inst = await self.start(
            player("a.player", status="Playing", title="A"),
            player("b.player", status="Playing", title="B"),
        )
        await inst.wait_state(lambda s: s["player"] == "a.player")

        def pause_both(d):
            for p in d["players"]:
                p["status"] = "Paused"

        inst.update(pause_both)
        data = await inst.wait_state(lambda s: s["status"] == "Paused")
        self.assertEqual(data["player"], "a.player")

        inst.update(lambda d: d["players"][0].update(title=""))
        data = await inst.wait_state(lambda s: s["player"] == "b.player")
        self.assertEqual(data["status"], "Paused")

        inst.update(lambda d: d["players"][1].update(title=""))
        data = await inst.wait_state(lambda s: s["status"] == "Stopped")
        self.assertEqual(data["title"], "")
        self.assertEqual(data["player"], "")
        self.assertIsNone(data["art"])

    async def test_silent_players_keep_previous_state(self):
        inst = await self.start(player("a.player", status="Playing", title="Keep"))
        await inst.wait_state(lambda s: s["title"] == "Keep")

        inst.update(lambda d: d["players"][0].update(silent=True))
        await asyncio.sleep(0.2)
        data = await inst.get_state()
        self.assertEqual(data["status"], "Playing")
        self.assertEqual(data["title"], "Keep")
        self.assertEqual(data["player"], "a.player")

    async def test_no_players_or_silent_from_start_is_stopped(self):
        inst = await self.start()
        data = await inst.wait_state(lambda s: s["status"] == "Stopped")
        system = data.pop("system", None)
        self.assertIsInstance(system, dict)
        self.assertEqual(set(system), SYSTEM_KEYS)
        self.assertEqual(
            data,
            {
                "status": "Stopped",
                "title": "",
                "artist": "",
                "album": "",
                "duration": 0.0,
                "position": 0.0,
                "art": None,
                "player": "",
            },
        )

        inst2 = await self.start(player("silent.player", silent=True))
        await asyncio.sleep(0.2)
        self.assertEqual((await inst2.get_state())["status"], "Stopped")


if __name__ == "__main__":
    unittest.main()
