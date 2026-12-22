import asyncio
import unittest

import aiohttp

from support import MusicdInstance, player, state


class CommandsTest(unittest.IsolatedAsyncioTestCase):
    async def start(self, *players, interval=0.05):
        inst = MusicdInstance(state(*players), interval=interval)
        await inst.start()
        self.addAsyncCleanup(inst.stop)
        return inst

    async def receive_until(self, ws, predicate, timeout=2.0):
        deadline = asyncio.get_running_loop().time() + timeout
        while True:
            left = deadline - asyncio.get_running_loop().time()
            if left <= 0:
                self.fail("expected state was not broadcast")
            msg = await ws.receive_json(timeout=left)
            if predicate(msg):
                return msg

    async def test_ws_commands_playpause_next_prev(self):
        inst = await self.start(
            player("mock.player", status="Playing", title="First", queue=["First", "Second"])
        )
        await inst.wait_state(lambda s: s["title"] == "First")

        async with aiohttp.ClientSession() as session:
            async with session.ws_connect(f"{inst.url}/ws") as ws:
                await ws.receive_json(timeout=2)

                await ws.send_json({"cmd": "playpause"})
                msg = await self.receive_until(ws, lambda m: m["status"] == "Paused")
                self.assertEqual(msg["title"], "First")

                await ws.send_json({"cmd": "next"})
                msg = await self.receive_until(ws, lambda m: m["title"] == "Second")
                self.assertEqual(msg["status"], "Paused")

                await ws.send_json({"cmd": "playpause"})
                msg = await self.receive_until(ws, lambda m: m["status"] == "Playing")
                self.assertEqual(msg["title"], "Second")

                await ws.send_json({"cmd": "prev"})
                msg = await self.receive_until(ws, lambda m: m["title"] == "First")
                self.assertEqual(msg["status"], "Playing")

        commands = inst.read_state()["commands"]
        self.assertEqual(
            commands,
            [
                {"player": "mock.player", "action": "play-pause"},
                {"player": "mock.player", "action": "next"},
                {"player": "mock.player", "action": "play-pause"},
                {"player": "mock.player", "action": "previous"},
            ],
        )

    async def test_unknown_command_and_no_active_player(self):
        inst = await self.start()
        await inst.wait_state(lambda s: s["status"] == "Stopped")

        async with aiohttp.ClientSession() as session:
            async with session.ws_connect(f"{inst.url}/ws") as ws:
                await ws.receive_json(timeout=2)
                await ws.send_str("not json")
                await ws.send_json({"cmd": "bogus"})
                await ws.send_json({"cmd": "next"})
                await asyncio.sleep(0.25)

        self.assertEqual(inst.read_state()["commands"], [])
        self.assertEqual((await inst.get_state())["status"], "Stopped")


if __name__ == "__main__":
    unittest.main()
