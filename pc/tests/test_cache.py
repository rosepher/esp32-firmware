import asyncio
import hashlib
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import aiohttp
from PIL import Image

from support import PC_DIR, MusicdInstance, player, state

sys.path.insert(0, str(PC_DIR))
import musicd  # noqa: E402


class DiskCacheTest(unittest.IsolatedAsyncioTestCase):
    async def start(self, url: str):
        inst = MusicdInstance(state(player("mock.player", artUrl=url)), interval=0.05)
        await inst.start()
        self.addAsyncCleanup(inst.stop)
        return inst

    async def get_art(self, url: str, h: str) -> tuple[int, bytes]:
        async with aiohttp.ClientSession() as session:
            async with session.get(f"{url}/art/{h}") as resp:
                return resp.status, await resp.read()

    async def test_cache_survives_restart_and_corrupt_file_regenerates(self):
        with tempfile.TemporaryDirectory() as cache_tmp, tempfile.TemporaryDirectory() as art_tmp:
            cover = Path(art_tmp) / "cover.png"
            Image.new("RGB", (64, 64), (255, 0, 0)).save(cover, "PNG")
            url = cover.as_uri()
            h = hashlib.sha1(url.encode()).hexdigest()[:16]
            cache_file = Path(cache_tmp) / "esp32-music" / "art" / f"{h}.bin"

            with mock.patch.dict(os.environ, {"XDG_CACHE_HOME": cache_tmp}):
                inst = await self.start(url)
                await inst.wait_state(lambda s: s["art"] == h)
                status, frame1 = await self.get_art(inst.url, h)
                self.assertEqual(status, 200)
                self.assertEqual(len(frame1), 96 * 96 * 2)
                self.assertEqual(cache_file.read_bytes(), frame1)
                await inst.stop()

                # Restart with the source gone: the frame must come from disk.
                cover.unlink()
                inst = await self.start(url)
                await inst.wait_state(lambda s: s["art"] == h and s["status"] == "Playing")
                status, frame2 = await self.get_art(inst.url, h)
                self.assertEqual(status, 200)
                self.assertEqual(frame2, frame1)
                self.assertNotIn("failed", inst.logs())
                await inst.stop()

                # A truncated cache file is discarded and the art is rebuilt.
                cache_file.write_bytes(b"broken")
                Image.new("RGB", (64, 64), (0, 255, 0)).save(cover, "PNG")
                inst = await self.start(url)
                await inst.wait_state(lambda s: s["art"] == h)
                status, frame3 = await self.get_art(inst.url, h)
                self.assertEqual(status, 200)
                self.assertEqual(len(frame3), 96 * 96 * 2)
                self.assertNotEqual(frame3, frame1)
                center = (48 * 96 + 48) * 2
                self.assertEqual(frame3[center : center + 2], b"\xe0\x07")
                self.assertEqual(cache_file.read_bytes(), frame3)
                await inst.stop()

    async def test_corrupt_cache_with_missing_source_is_not_served(self):
        with tempfile.TemporaryDirectory() as cache_tmp:
            missing = "file:///nonexistent/cover.png"
            h = hashlib.sha1(missing.encode()).hexdigest()[:16]
            cache_dir = Path(cache_tmp) / "esp32-music" / "art"
            cache_dir.mkdir(parents=True)
            cache_file = cache_dir / f"{h}.bin"
            cache_file.write_bytes(b"broken")

            with mock.patch.dict(os.environ, {"XDG_CACHE_HOME": cache_tmp}):
                inst = await self.start(missing)
                await inst.wait_state(lambda s: s["art"] == h)
                status, _ = await self.get_art(inst.url, h)
                self.assertEqual(status, 404)
                self.assertFalse(cache_file.exists())

    async def test_failed_art_is_not_written_to_cache(self):
        with tempfile.TemporaryDirectory() as cache_tmp:
            missing = "file:///nonexistent/cover.png"
            h = hashlib.sha1(missing.encode()).hexdigest()[:16]
            cache_file = Path(cache_tmp) / "esp32-music" / "art" / f"{h}.bin"

            with mock.patch.dict(os.environ, {"XDG_CACHE_HOME": cache_tmp}):
                inst = await self.start(missing)
                await inst.wait_state(lambda s: s["art"] == h)
                status, _ = await self.get_art(inst.url, h)
                self.assertEqual(status, 404)
                self.assertFalse(cache_file.exists())


class ArtStoreDiskTest(unittest.IsolatedAsyncioTestCase):
    async def test_disk_cache_load_regenerate_and_invalid_frame_skipped(self):
        calls = []

        def fake_render(url, size, bg):
            calls.append(url)
            if "bad" in url:
                raise OSError("broken")
            return b"\x11" * (96 * 96 * 2)

        original = musicd.render_cover
        musicd.render_cover = fake_render
        try:
            with tempfile.TemporaryDirectory() as tmp:
                store = musicd.ArtStore(96, (0, 0, 0), cache_dir=tmp)
                h = store.request("file:///one")
                await asyncio.gather(*store.pending.values())
                path = Path(tmp) / f"{h}.bin"
                self.assertEqual(path.read_bytes(), b"\x11" * (96 * 96 * 2))

                # A new instance reads from disk without calling render.
                store2 = musicd.ArtStore(96, (0, 0, 0), cache_dir=tmp)
                self.assertEqual(store2.request("file:///one"), h)
                self.assertIsNone(store2.pending.get(h))
                self.assertEqual(store2.cache[h], b"\x11" * (96 * 96 * 2))

                # Corrupt data is discarded and regenerated.
                path.write_bytes(b"bad")
                store3 = musicd.ArtStore(96, (0, 0, 0), cache_dir=tmp)
                self.assertEqual(store3.request("file:///one"), h)
                await asyncio.gather(*store3.pending.values())
                self.assertEqual(calls.count("file:///one"), 2)
                self.assertEqual(path.read_bytes(), b"\x11" * (96 * 96 * 2))

                # Invalid frame size is never persisted; failures are not cached.
                small = musicd.ArtStore(96, (0, 0, 0), cache_dir=Path(tmp) / "small")
                original_render = musicd.render_cover
                musicd.render_cover = lambda u, s, b: b"x" * 16
                try:
                    hs = small.request("file:///tiny")
                    await asyncio.gather(*small.pending.values())
                    self.assertFalse((Path(tmp) / "small" / f"{hs}.bin").exists())
                finally:
                    musicd.render_cover = original_render

                bad = store.request("file:///bad")
                await asyncio.gather(*store.pending.values())
                self.assertFalse((Path(tmp) / f"{bad}.bin").exists())
        finally:
            musicd.render_cover = original


if __name__ == "__main__":
    unittest.main()
