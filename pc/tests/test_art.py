import asyncio
import hashlib
import sys
import tempfile
import unittest
from pathlib import Path

import aiohttp
from PIL import Image

from support import PC_DIR, MusicdInstance, player, state

sys.path.insert(0, str(PC_DIR))
import musicd  # noqa: E402


class ArtTest(unittest.IsolatedAsyncioTestCase):
    async def start(self, *players, interval=0.05):
        inst = MusicdInstance(state(*players), interval=interval)
        await inst.start()
        self.addAsyncCleanup(inst.stop)
        return inst

    def make_cover(self, directory: str, color=(255, 0, 0), size=(120, 80)) -> str:
        path = Path(directory) / "cover.png"
        Image.new("RGB", size, color).save(path, "PNG")
        return path.as_uri()

    async def test_art_endpoint_returns_rgb565_cover(self):
        with tempfile.TemporaryDirectory() as tmp:
            url = self.make_cover(tmp)
            expected_hash = hashlib.sha1(url.encode()).hexdigest()[:16]
            inst = await self.start(player("mock.player", artUrl=url))

            data = await inst.wait_state(lambda s: s["art"] == expected_hash)
            self.assertEqual(data["art"], expected_hash)

            async with aiohttp.ClientSession() as session:
                async with session.get(f"{inst.url}/art/{expected_hash}") as resp:
                    self.assertEqual(resp.status, 200)
                    self.assertEqual(resp.content_type, "application/octet-stream")
                    self.assertEqual(resp.headers.get("Cache-Control"), "max-age=86400")
                    body = await resp.read()

        self.assertEqual(len(body), 96 * 96 * 2)
        # Solid red at the center, background color in the rounded corner.
        center = (48 * 96 + 48) * 2
        self.assertEqual(body[center : center + 2], b"\x00\xf8")
        self.assertEqual(body[0:2], b"\x62\x08")

    async def test_missing_art_url_and_unknown_hash_404(self):
        inst = await self.start(player("mock.player", artUrl=""))
        data = await inst.wait_state(lambda s: s["status"] == "Playing")
        self.assertIsNone(data["art"])

        async with aiohttp.ClientSession() as session:
            for url in (f"{inst.url}/art/0123456789abcdef", f"{inst.url}/art/whatever"):
                async with session.get(url) as resp:
                    self.assertEqual(resp.status, 404)

    async def test_failed_cover_download_returns_404(self):
        missing = "file:///nonexistent/cover.png"
        expected_hash = hashlib.sha1(missing.encode()).hexdigest()[:16]
        inst = await self.start(player("mock.player", artUrl=missing))
        await inst.wait_state(lambda s: s["art"] == expected_hash)

        async with aiohttp.ClientSession() as session:
            async with session.get(f"{inst.url}/art/{expected_hash}") as resp:
                self.assertEqual(resp.status, 404)


class ArtStoreUnitTest(unittest.IsolatedAsyncioTestCase):
    async def test_lru_limit_and_failed_urls(self):
        calls = []

        def fake_render(url, size, bg):
            calls.append(url)
            if "bad" in url:
                raise OSError("broken")
            return b"x" * 16

        original = musicd.render_cover
        musicd.render_cover = fake_render
        try:
            store = musicd.ArtStore(96, (0, 0, 0), limit=2)
            h0 = store.request("file:///one")
            h1 = store.request("file:///two")
            await asyncio.gather(*store.pending.values())
            self.assertEqual(len(store.cache), 2)

            h2 = store.request("file:///three")
            await asyncio.gather(*store.pending.values())
            self.assertEqual(len(store.cache), 2)
            self.assertNotIn(h0, store.cache)
            self.assertIn(h1, store.cache)
            self.assertIn(h2, store.cache)

            # Evicted entries are fetched again.
            store.request("file:///one")
            await asyncio.gather(*store.pending.values())
            self.assertEqual(calls.count("file:///one"), 2)

            # Failed URLs are remembered and not retried.
            bad = store.request("file:///bad")
            await asyncio.gather(*store.pending.values())
            store.request("file:///bad")
            await asyncio.gather(*store.pending.values())
            self.assertEqual(bad in store.failed, True)
            self.assertEqual(calls.count("file:///bad"), 1)
        finally:
            musicd.render_cover = original


if __name__ == "__main__":
    unittest.main()
