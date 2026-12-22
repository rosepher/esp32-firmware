import asyncio
import unittest

import aiohttp

from support import MusicdInstance, player, state


class WebSocketTest(unittest.IsolatedAsyncioTestCase):
    async def start(self, *players, interval=0.05):
        inst = MusicdInstance(state(*players), interval=interval)
        await inst.start()
        self.addAsyncCleanup(inst.stop)
        return inst

    async def test_initial_state_and_change_broadcast(self):
        inst = await self.start(player("mock.player", title="First"))
        await inst.wait_state(lambda s: s["title"] == "First")

        async with aiohttp.ClientSession() as session:
            async with session.ws_connect(f"{inst.url}/ws") as ws:
                initial = await ws.receive_json(timeout=2)
                self.assertEqual(initial["title"], "First")

                inst.update(lambda d: d["players"][0].update(title="Second"))
                changed = await ws.receive_json(timeout=2)
                self.assertEqual(changed["title"], "Second")

    async def test_periodic_broadcast_while_playing(self):
        inst = await self.start(player("mock.player", title="Loop"))
        await inst.wait_state(lambda s: s["title"] == "Loop")

        async with aiohttp.ClientSession() as session:
            async with session.ws_connect(f"{inst.url}/ws") as ws:
                initial = await ws.receive_json(timeout=2)
                again = await ws.receive_json(timeout=2)
                self.assertEqual(again, initial)

    async def test_no_periodic_broadcast_while_paused(self):
        inst = await self.start(player("mock.player", status="Paused", title="Quiet"))
        await inst.wait_state(lambda s: s["title"] == "Quiet")

        async with aiohttp.ClientSession() as session:
            async with session.ws_connect(f"{inst.url}/ws") as ws:
                initial = await ws.receive_json(timeout=2)
                self.assertEqual(initial["status"], "Paused")
                with self.assertRaises(asyncio.TimeoutError):
                    await asyncio.wait_for(ws.receive(), timeout=0.6)

    async def test_position_drift_resyncs_before_periodic(self):
        inst = await self.start(player("mock.player", position=10_000_000))
        await inst.wait_state(lambda s: s["status"] == "Playing")

        async with aiohttp.ClientSession() as session:
            async with session.ws_connect(f"{inst.url}/ws") as ws:
                initial = await ws.receive_json(timeout=2)
                self.assertEqual(initial["position"], 10.0)

                inst.update(lambda d: d["players"][0].update(position=12_000_000))
                resynced = await ws.receive_json(timeout=0.6)
                self.assertAlmostEqual(resynced["position"], 12.0, places=3)


if __name__ == "__main__":
    unittest.main()
