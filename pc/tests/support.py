"""Test helpers: fake playerctl state and an isolated musicd process."""

from __future__ import annotations

import asyncio
import contextlib
import fcntl
import json
import os
import shlex
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import aiohttp

PC_DIR = Path(__file__).resolve().parents[1]
ROOT = PC_DIR.parent
MUSICD = PC_DIR / "musicd.py"
FAKE_PLAYERCTL = Path(__file__).resolve().parent / "fake_playerctl.py"


def player(
    name: str,
    *,
    status: str = "Playing",
    title: str = "Track",
    artist: str = "Artist",
    album: str = "Album",
    length: int = 200_000_000,
    position: int = 0,
    artUrl: str = "",
    queue: list[str] | None = None,
    silent: bool = False,
) -> dict:
    p = {
        "name": name,
        "status": status,
        "title": title,
        "artist": artist,
        "album": album,
        "length": length,
        "position": position,
        "artUrl": artUrl,
    }
    if queue is not None:
        p["queue"] = queue
        p["index"] = 0
    if silent:
        p["silent"] = True
    return p


def state(*players: dict) -> dict:
    return {"players": list(players), "commands": []}


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


class MusicdInstance:
    def __init__(self, initial_state: dict, *, interval: float = 0.05, extra_args: tuple[str, ...] = ()):
        self.state = initial_state
        self.interval = interval
        self.extra_args = extra_args
        self.port = free_port()
        self.url = f"http://127.0.0.1:{self.port}"
        self._tmp: tempfile.TemporaryDirectory | None = None
        self._proc: subprocess.Popen | None = None
        self._log_file = None

    @property
    def state_path(self) -> Path:
        return Path(self._tmp.name) / "state.json"

    @property
    def log_path(self) -> Path:
        return Path(self._tmp.name) / "musicd.log"

    def read_state(self) -> dict:
        with open(self.state_path, "r+", encoding="utf-8") as fh:
            fcntl.flock(fh, fcntl.LOCK_SH)
            return json.load(fh)

    def update(self, mutate) -> dict:
        with open(self.state_path, "r+", encoding="utf-8") as fh:
            fcntl.flock(fh, fcntl.LOCK_EX)
            data = json.load(fh)
            mutate(data)
            fh.seek(0)
            json.dump(data, fh, ensure_ascii=False)
            fh.truncate()
            return data

    def logs(self) -> str:
        try:
            return self.log_path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            return ""

    async def start(self) -> "MusicdInstance":
        self._tmp = tempfile.TemporaryDirectory(prefix="musicd-test-")
        self.state_path.write_text(json.dumps(self.state, ensure_ascii=False), encoding="utf-8")
        self._log_file = open(self.log_path, "w", encoding="utf-8")
        env = os.environ.copy()
        env["MUSICD_PLAYERCTL"] = f"{shlex.quote(sys.executable)} {shlex.quote(str(FAKE_PLAYERCTL))}"
        env["FAKE_PLAYERCTL_STATE"] = str(self.state_path)
        env["PYTHONUNBUFFERED"] = "1"
        env.pop("MUSICD_TOKEN", None)

        cmd = [
            sys.executable,
            str(MUSICD),
            "--host",
            "127.0.0.1",
            "--port",
            str(self.port),
            "--interval",
            str(self.interval),
            *self.extra_args,
        ]
        self._proc = subprocess.Popen(
            cmd, cwd=str(PC_DIR), env=env, stdout=self._log_file, stderr=subprocess.STDOUT
        )
        await self._wait_ready()
        return self

    async def _wait_ready(self, timeout: float = 5.0) -> None:
        deadline = time.monotonic() + timeout
        async with aiohttp.ClientSession() as session:
            while time.monotonic() < deadline:
                if self._proc is not None and self._proc.poll() is not None:
                    raise RuntimeError(f"musicd exited with {self._proc.returncode}\n{self.logs()}")
                try:
                    async with session.get(f"{self.url}/state") as resp:
                        if resp.status == 200:
                            return
                except (aiohttp.ClientError, OSError):
                    pass
                await asyncio.sleep(0.02)
        raise TimeoutError(f"musicd did not start\n{self.logs()}")

    async def stop(self) -> None:
        if self._proc is not None:
            if self._proc.poll() is None:
                self._proc.terminate()
                try:
                    await asyncio.to_thread(self._proc.wait, 3)
                except subprocess.TimeoutExpired:
                    self._proc.kill()
                    await asyncio.to_thread(self._proc.wait, 3)
            self._proc = None
        if self._log_file is not None:
            self._log_file.close()
            self._log_file = None
        if self._tmp is not None:
            self._tmp.cleanup()
            self._tmp = None

    async def get_state(self) -> dict:
        async with aiohttp.ClientSession() as session:
            async with session.get(f"{self.url}/state") as resp:
                return await resp.json()

    async def wait_state(self, predicate, timeout: float = 3.0) -> dict:
        deadline = time.monotonic() + timeout
        last = None
        while time.monotonic() < deadline:
            last = await self.get_state()
            if predicate(last):
                return last
            await asyncio.sleep(0.02)
        raise AssertionError(f"state predicate not met; last={last!r}\n{self.logs()}")


@contextlib.contextmanager
def run_once(initial_state: dict, *extra_args: str):
    """Run `musicd.py --once` and yield its CompletedProcess and parsed JSON."""
    with tempfile.TemporaryDirectory(prefix="musicd-once-") as tmp:
        path = Path(tmp) / "state.json"
        path.write_text(json.dumps(initial_state, ensure_ascii=False), encoding="utf-8")
        env = os.environ.copy()
        env["MUSICD_PLAYERCTL"] = f"{shlex.quote(sys.executable)} {shlex.quote(str(FAKE_PLAYERCTL))}"
        env["FAKE_PLAYERCTL_STATE"] = str(path)
        env.pop("MUSICD_TOKEN", None)
        proc = subprocess.run(
            [sys.executable, str(MUSICD), "--once", *extra_args],
            cwd=str(PC_DIR),
            env=env,
            capture_output=True,
            text=True,
            timeout=10,
        )
        parsed = json.loads(proc.stdout) if proc.returncode == 0 and proc.stdout.strip() else None
        yield proc, parsed, path
