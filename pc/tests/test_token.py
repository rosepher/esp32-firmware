import asyncio
import hashlib
import json
import os
import shlex
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock
from urllib.parse import quote

import aiohttp
from PIL import Image

from support import FAKE_PLAYERCTL, MUSICD, PC_DIR, free_port, player, state

sys.path.insert(0, str(PC_DIR))
import musicd  # noqa: E402

TOKEN = "s3cret+tok/en="


class TokenMusicd:
    """Isolated musicd that can be started with a token (CLI arg or env)."""

    def __init__(self, initial_state: dict, *, token: str = TOKEN, via_env: bool = False):
        self.token = token
        self.port = free_port()
        self.url = f"http://127.0.0.1:{self.port}"
        self._via_env = via_env
        self._tmp = tempfile.TemporaryDirectory(prefix="musicd-token-")
        self._tmp_path = Path(self._tmp.name)
        self._state_path = self._tmp_path / "state.json"
        self._log_file = open(self._tmp_path / "musicd.log", "w", encoding="utf-8")
        self._state_path.write_text(json.dumps(initial_state), encoding="utf-8")
        env = os.environ.copy()
        env["MUSICD_PLAYERCTL"] = f"{shlex.quote(sys.executable)} {shlex.quote(str(FAKE_PLAYERCTL))}"
        env["FAKE_PLAYERCTL_STATE"] = str(self._state_path)
        env["PYTHONUNBUFFERED"] = "1"
        args = [sys.executable, str(MUSICD), "--host", "127.0.0.1", "--port", str(self.port), "--interval", "0.05"]
        if via_env:
            env["MUSICD_TOKEN"] = token
        else:
            env.pop("MUSICD_TOKEN", None)
            args += ["--token", token]
        self._proc = subprocess.Popen(
            args, cwd=str(PC_DIR), env=env, stdout=self._log_file, stderr=subprocess.STDOUT
        )

    async def start(self):
        deadline = time.monotonic() + 5.0
        async with aiohttp.ClientSession() as session:
            while time.monotonic() < deadline:
                if self._proc.poll() is not None:
                    raise RuntimeError(self.logs())
                try:
                    async with session.get(f"{self.url}/state", params={"token": self.token}) as resp:
                        if resp.status == 200:
                            await self.wait_state(lambda s: s["status"] != "Stopped")
                            return self
                except (aiohttp.ClientError, OSError):
                    pass
                await asyncio.sleep(0.02)
        raise TimeoutError(self.logs())

    async def stop(self):
        if self._proc.poll() is None:
            self._proc.terminate()
            try:
                await asyncio.to_thread(self._proc.wait, 3)
            except subprocess.TimeoutExpired:
                self._proc.kill()
                await asyncio.to_thread(self._proc.wait, 3)
        self._log_file.close()
        self._tmp.cleanup()

    def logs(self) -> str:
        try:
            return (self._tmp_path / "musicd.log").read_text(encoding="utf-8", errors="replace")
        except OSError:
            return ""

    def read_state(self) -> dict:
        return json.loads(self._state_path.read_text(encoding="utf-8"))

    async def wait_state(self, predicate, timeout: float = 3.0) -> dict:
        deadline = time.monotonic() + timeout
        last = None
        async with aiohttp.ClientSession() as session:
            while time.monotonic() < deadline:
                async with session.get(f"{self.url}/state", params={"token": self.token}) as resp:
                    last = await resp.json()
                if predicate(last):
                    return last
                await asyncio.sleep(0.02)
        raise AssertionError(f"state predicate not met; last={last!r}\n{self.logs()}")


class TokenAuthTest(unittest.IsolatedAsyncioTestCase):
    async def start(self, *players, via_env=False):
        inst = TokenMusicd(state(*players), via_env=via_env)
        await inst.start()
        self.addAsyncCleanup(inst.stop)
        return inst

    def cover_url(self, directory: str) -> tuple[str, str]:
        path = Path(directory) / "cover.png"
        Image.new("RGB", (64, 64), (255, 0, 0)).save(path, "PNG")
        url = path.as_uri()
        return url, hashlib.sha1(url.encode()).hexdigest()[:16]

    def test_parse_args_token_from_env_and_cli(self):
        with mock.patch.dict(os.environ, {"MUSICD_TOKEN": "envtok"}):
            self.assertEqual(musicd.parse_args([]).token, "envtok")
            self.assertEqual(musicd.parse_args(["--token", "cli"]).token, "cli")
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop("MUSICD_TOKEN", None)
            self.assertEqual(musicd.parse_args([]).token, "")

    async def test_state_and_art_require_token(self):
        with tempfile.TemporaryDirectory() as tmp:
            url, expected_hash = self.cover_url(tmp)
            inst = await self.start(player("mock.player", artUrl=url))
            await inst.wait_state(lambda s: s["art"] == expected_hash)
            async with aiohttp.ClientSession() as session:
                for auth in (None, {"Authorization": "Bearer wrong"}):
                    async with session.get(f"{inst.url}/state", headers=auth) as resp:
                        self.assertEqual(resp.status, 401)
                async with session.get(f"{inst.url}/state", params={"token": "wrong"}) as resp:
                    self.assertEqual(resp.status, 401)
                async with session.get(f"{inst.url}/state", params={"token": TOKEN}) as resp:
                    self.assertEqual(resp.status, 200)
                    self.assertEqual((await resp.json())["art"], expected_hash)
                async with session.get(
                    f"{inst.url}/state", headers={"Authorization": f"Bearer {TOKEN}"}
                ) as resp:
                    self.assertEqual(resp.status, 200)

                art_url = f"{inst.url}/art/{expected_hash}"
                async with session.get(art_url) as resp:
                    self.assertEqual(resp.status, 401)
                async with session.get(art_url, params={"token": "wrong"}) as resp:
                    self.assertEqual(resp.status, 401)
                async with session.get(art_url, params={"token": TOKEN}) as resp:
                    self.assertEqual(resp.status, 200)
                    self.assertEqual(len(await resp.read()), 96 * 96 * 2)
                async with session.get(
                    art_url, headers={"Authorization": f"Bearer {TOKEN}"}
                ) as resp:
                    self.assertEqual(resp.status, 200)

    async def test_ws_requires_token_and_accepts_commands(self):
        inst = await self.start(player("mock.player", title="First"))
        await inst.wait_state(lambda s: s["title"] == "First")
        encoded = quote(TOKEN, safe="")
        async with aiohttp.ClientSession() as session:
            for url, headers in (
                (f"{inst.url}/ws", {}),
                (f"{inst.url}/ws?token=wrong", {}),
                (f"{inst.url}/ws", {"Authorization": "Bearer wrong"}),
            ):
                with self.assertRaises(aiohttp.WSServerHandshakeError) as ctx:
                    await session.ws_connect(url, headers=headers)
                self.assertEqual(ctx.exception.status, 401)

            async with session.ws_connect(f"{inst.url}/ws?token={encoded}") as ws:
                initial = await ws.receive_json(timeout=2)
                self.assertEqual(initial["title"], "First")
                await ws.send_json({"cmd": "playpause"})
                while True:
                    msg = await ws.receive_json(timeout=2)
                    if msg["status"] == "Paused":
                        break
            async with session.ws_connect(
                f"{inst.url}/ws", headers={"Authorization": f"Bearer {TOKEN}"}
            ) as ws:
                self.assertEqual((await ws.receive_json(timeout=2))["status"], "Paused")

        self.assertEqual(
            inst.read_state()["commands"],
            [{"player": "mock.player", "action": "play-pause"}],
        )

    async def test_env_token_is_used(self):
        inst = await self.start(player("mock.player", title="Env"), via_env=True)
        await inst.wait_state(lambda s: s["title"] == "Env")
        async with aiohttp.ClientSession() as session:
            async with session.get(f"{inst.url}/state") as resp:
                self.assertEqual(resp.status, 401)
            async with session.get(f"{inst.url}/state", params={"token": TOKEN}) as resp:
                self.assertEqual(resp.status, 200)


if __name__ == "__main__":
    unittest.main()
