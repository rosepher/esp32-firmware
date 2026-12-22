import unittest

import aiohttp

from support import MusicdInstance, player, state


class SmokeTest(unittest.IsolatedAsyncioTestCase):
    async def test_state_endpoint(self):
        inst = MusicdInstance(state(player("mock.player", status="Playing", title="Smoke")))
        await inst.start()
        self.addAsyncCleanup(inst.stop)

        data = await inst.wait_state(lambda s: s["status"] == "Playing")

        async with aiohttp.ClientSession() as session:
            async with session.get(f"{inst.url}/state") as resp:
                self.assertEqual(resp.status, 200)
                self.assertEqual(await resp.json(), data)
            async with session.get(f"{inst.url}/") as resp:
                self.assertEqual(resp.status, 200)
                self.assertEqual(await resp.text(), "musicd\n")

        self.assertEqual(data["status"], "Playing")
        self.assertEqual(data["title"], "Smoke")
        self.assertEqual(data["player"], "mock.player")


if __name__ == "__main__":
    unittest.main()
