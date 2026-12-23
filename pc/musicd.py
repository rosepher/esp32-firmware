#!/usr/bin/env python3
"""musicd - MPRIS to WebSocket bridge for the M5StickC Plus 2 now-playing screen.

Polls the active MPRIS player through playerctl, broadcasts the playback state
over WebSocket and serves cover art as raw RGB565 frames.
"""

from __future__ import annotations

import argparse
import asyncio
import hashlib
import io
import json
import logging
import os
import secrets
import shlex
import sys
import time
import urllib.parse
import urllib.request
from collections import OrderedDict
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

from aiohttp import WSMsgType, web
from PIL import Image, ImageDraw, ImageOps

from metrics import MetricsCollector

log = logging.getLogger("musicd")

PLAYERCTL = os.environ.get("MUSICD_PLAYERCTL", "playerctl")
SEP = "\x1f"
META_FORMAT = SEP.join(
    [
        "{{status}}",
        "{{title}}",
        "{{artist}}",
        "{{album}}",
        "{{mpris:length}}",
        "{{mpris:artUrl}}",
        "{{position}}",
    ]
)
COMMANDS = {
    "playpause": "play-pause",
    "next": "next",
    "prev": "previous",
}
MAX_ART_BYTES = 12 * 1024 * 1024
ART_CORNER_RADIUS = 8


def parse_bg(value: str) -> tuple[int, int, int]:
    value = value.strip().lstrip("#")
    if len(value) != 6:
        raise argparse.ArgumentTypeError("expected RRGGBB hex color")
    return tuple(int(value[i : i + 2], 16) for i in (0, 2, 4))


@dataclass
class Track:
    status: str = "Stopped"
    title: str = ""
    artist: str = ""
    album: str = ""
    duration: float = 0.0
    position: float = 0.0
    art_url: str = ""
    art: str | None = None
    player: str = ""

    def identity(self) -> tuple:
        return (
            self.status,
            self.title,
            self.artist,
            self.album,
            round(self.duration, 2),
            self.art,
            self.player,
        )

    def to_json(self) -> dict:
        return {
            "status": self.status,
            "title": self.title,
            "artist": self.artist,
            "album": self.album,
            "duration": round(self.duration, 3),
            "position": round(self.position, 3),
            "art": self.art,
            "player": self.player,
        }


async def run_playerctl(*args: str, timeout: float = 2.0) -> str | None:
    try:
        proc = await asyncio.create_subprocess_exec(
            *shlex.split(PLAYERCTL),
            *args,
            stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.DEVNULL,
        )
    except (FileNotFoundError, PermissionError) as exc:
        log.debug("playerctl could not be started: %s", exc)
        return None
    try:
        stdout, _ = await asyncio.wait_for(proc.communicate(), timeout)
    except asyncio.TimeoutError:
        proc.kill()
        await proc.wait()
        log.warning("playerctl %s timed out", " ".join(args))
        return None
    if proc.returncode != 0:
        return None
    return stdout.decode("utf-8", "replace")


async def list_players() -> list[str]:
    out = await run_playerctl("-l")
    if not out:
        return []
    return [line.strip() for line in out.splitlines() if line.strip()]


async def query_player(player: str) -> Track | None:
    out = await run_playerctl("-p", player, "metadata", "--format", META_FORMAT)
    if out is None:
        return None
    if out.endswith("\n"):
        out = out[:-1]
    parts = out.split(SEP, 6)
    if len(parts) != 7:
        return None
    status, title, artist, album, length, art_url, position = parts

    def to_float(raw: str) -> float:
        try:
            return float(raw)
        except ValueError:
            return 0.0

    # playerctl prints position and mpris:length in microseconds.
    duration = max(0.0, to_float(length) / 1_000_000.0)
    pos = max(0.0, to_float(position) / 1_000_000.0)
    if duration > 0:
        pos = min(pos, duration)
    if status not in ("Playing", "Paused", "Stopped"):
        status = "Stopped"
    return Track(
        status=status,
        title=title.strip(),
        artist=artist.strip(),
        album=album.strip(),
        duration=duration,
        position=pos,
        art_url=art_url.strip(),
        player=player,
    )


def read_source(url: str) -> bytes:
    if url.startswith("data:"):
        header, _, payload = url.partition(",")
        if ";base64" in header:
            import base64

            return base64.b64decode(payload)
        return urllib.parse.unquote_to_bytes(payload)
    if url.startswith(("http://", "https://")):
        req = urllib.request.Request(
            url,
            headers={
                "User-Agent": "Mozilla/5.0 (X11; Linux x86_64) musicd/1.0",
                "Accept": "image/*,*/*;q=0.8",
            },
        )
        with urllib.request.urlopen(req, timeout=4) as resp:
            data = resp.read(MAX_ART_BYTES + 1)
        if len(data) > MAX_ART_BYTES:
            raise ValueError("cover image is too large")
        return data
    parsed = urllib.parse.urlparse(url)
    if parsed.scheme == "file":
        path = urllib.parse.unquote(parsed.path)
    else:
        path = url
    with open(path, "rb") as fh:
        return fh.read(MAX_ART_BYTES + 1)


# Per-channel lookup tables for packing RGB888 into RGB565.
_R_HI = bytes(i & 0xF8 for i in range(256))
_G_HI = bytes(i >> 5 for i in range(256))
_G_LO = bytes((i & 0x1C) << 3 for i in range(256))
_B_LO = bytes(i >> 3 for i in range(256))


@lru_cache(maxsize=4)
def corner_mask(size: int, radius: int) -> Image.Image:
    scale = 4
    big = Image.new("L", (size * scale, size * scale), 0)
    ImageDraw.Draw(big).rounded_rectangle(
        (0, 0, size * scale - 1, size * scale - 1), radius=radius * scale, fill=255
    )
    return big.resize((size, size), Image.Resampling.BOX)


def encode_cover(
    raw: bytes, size: int, bg: tuple[int, int, int], radius: int = ART_CORNER_RADIUS
) -> bytes:
    """Crop to a square, round the corners towards bg and pack RGB565 little-endian."""
    with Image.open(io.BytesIO(raw)) as src:
        img = ImageOps.exif_transpose(src).convert("RGB")
        img = ImageOps.fit(img, (size, size), method=Image.Resampling.LANCZOS)

    radius = min(radius, size // 2)
    if radius > 0:
        img = Image.composite(img, Image.new("RGB", (size, size), bg), corner_mask(size, radius))

    # Interleave 16-bit RGB565 pixels (little-endian) without a per-pixel Python loop.
    rgb = img.tobytes()
    g = rgb[1::3]
    hi = int.from_bytes(rgb[0::3].translate(_R_HI), "big") | int.from_bytes(
        g.translate(_G_HI), "big"
    )
    lo = int.from_bytes(g.translate(_G_LO), "big") | int.from_bytes(
        rgb[2::3].translate(_B_LO), "big"
    )
    n = size * size
    out = bytearray(n * 2)
    out[0::2] = lo.to_bytes(n, "big")
    out[1::2] = hi.to_bytes(n, "big")
    return bytes(out)


def render_cover(url: str, size: int, bg: tuple[int, int, int]) -> bytes:
    return encode_cover(read_source(url), size, bg)


def default_art_cache_dir() -> Path:
    base = os.environ.get("XDG_CACHE_HOME") or os.path.join(os.path.expanduser("~"), ".cache")
    return Path(base) / "esp32-music" / "art"


class ArtStore:
    def __init__(
        self,
        size: int,
        bg: tuple[int, int, int],
        limit: int = 32,
        cache_dir: str | os.PathLike | None = None,
    ):
        self.size = size
        self.bg = bg
        self.limit = limit
        self.frame_bytes = size * size * 2
        self.cache_dir = Path(cache_dir) if cache_dir is not None else default_art_cache_dir()
        self.cache: OrderedDict[str, bytes] = OrderedDict()
        self.pending: dict[str, asyncio.Task] = {}
        self.failed: set[str] = set()

    @staticmethod
    def hash_url(url: str) -> str:
        return hashlib.sha1(url.encode("utf-8", "replace")).hexdigest()[:16]

    def _cache_path(self, h: str) -> Path:
        return self.cache_dir / f"{h}.bin"

    def _load_disk(self, h: str) -> bytes | None:
        path = self._cache_path(h)
        try:
            data = path.read_bytes()
        except FileNotFoundError:
            return None
        except OSError as exc:
            log.warning("cover %s cache read failed: %s", h, exc)
            return None
        if len(data) != self.frame_bytes:
            log.warning("cover %s cache is corrupt (%d bytes), refetching", h, len(data))
            try:
                path.unlink()
            except OSError:
                pass
            return None
        return data

    def _save_disk(self, h: str, data: bytes) -> None:
        if len(data) != self.frame_bytes:
            return
        path = self._cache_path(h)
        tmp = path.with_name(f".{path.name}.{os.getpid()}.tmp")
        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            tmp.write_bytes(data)
            os.replace(tmp, path)
        except OSError as exc:
            log.warning("cover %s cache write failed: %s", h, exc)
            try:
                tmp.unlink()
            except OSError:
                pass

    def _remember(self, h: str, data: bytes) -> None:
        self.cache[h] = data
        self.cache.move_to_end(h)
        while len(self.cache) > self.limit:
            self.cache.popitem(last=False)

    def request(self, url: str) -> str | None:
        if not url:
            return None
        h = self.hash_url(url)
        if h in self.cache or h in self.pending or h in self.failed:
            return h
        cached = self._load_disk(h)
        if cached is not None:
            self._remember(h, cached)
            return h
        self.pending[h] = asyncio.create_task(self._prepare(h, url))
        return h

    async def _prepare(self, h: str, url: str) -> None:
        try:
            data = await asyncio.to_thread(render_cover, url, self.size, self.bg)
        except Exception as exc:  # broken URL, unsupported image, timeout...
            self.failed.add(h)
            log.warning("cover %s failed: %s", h, exc)
        else:
            self._save_disk(h, data)
            self._remember(h, data)
            log.info("cover %s ready (%d bytes)", h, len(data))
        finally:
            self.pending.pop(h, None)

    async def get(self, h: str) -> bytes | None:
        if h in self.cache:
            self.cache.move_to_end(h)
            return self.cache[h]
        task = self.pending.get(h)
        if task is None:
            return None
        try:
            await asyncio.wait_for(asyncio.shield(task), timeout=5.0)
        except Exception:
            return None
        return self.cache.get(h)


class Bridge:
    def __init__(
        self,
        art_size: int,
        bg: tuple[int, int, int],
        interval: float,
        system_interval: float = 1.0,
        collector: MetricsCollector | None = None,
        disk_path: str = "/",
    ):
        self.interval = interval
        self.system_interval = system_interval
        self.collector = collector or MetricsCollector(disk_path=disk_path)
        self.system = self.collector.collect()
        self.telemetry = self.collector.collect_extras()
        self.art = ArtStore(art_size, bg)
        self.clients: set[web.WebSocketResponse] = set()
        self.telemetry_clients: set[web.WebSocketResponse] = set()
        self.active: str | None = None
        self.state = Track()
        self.last_identity: tuple | None = None
        self.last_position = 0.0
        self.last_broadcast = 0.0
        self.last_system: dict | None = None
        self.wake = asyncio.Event()

    def payload(self) -> dict:
        data = self.state.to_json()
        data["system"] = self.system
        return data

    def refresh_system(self) -> bool:
        system = self.collector.collect()
        telemetry = self.collector.collect_extras()
        changed = system != self.system
        self.system = system
        self.telemetry = telemetry
        return changed

    async def poll(self) -> None:
        players = await list_players()
        tracks: dict[str, Track] = {}
        if players:
            results = await asyncio.gather(*(query_player(p) for p in players))
            tracks = {p: t for p, t in zip(players, results) if t is not None}
            if not tracks:
                # Players are listed but none answered (busy, restarting, ...):
                # keep the previous state instead of flashing "nothing playing".
                return

        playing = [p for p in players if p in tracks and tracks[p].status == "Playing"]
        paused = [
            p
            for p in players
            if p in tracks and tracks[p].status == "Paused" and tracks[p].title
        ]

        chosen: str | None = None
        if self.active in playing:
            chosen = self.active
        elif playing:
            chosen = playing[0]
        elif self.active in paused:
            chosen = self.active
        elif paused:
            chosen = paused[0]

        self.active = chosen
        if chosen is None:
            state = Track()
        else:
            state = tracks[chosen]
            state.art = self.art.request(state.art_url)

        self.state = state
        await self.maybe_broadcast()

    async def maybe_broadcast(self) -> None:
        now = time.monotonic()
        state = self.state
        identity = state.identity()
        changed = identity != self.last_identity
        drifted = abs(state.position - self.last_position) > 1.5
        periodic = state.status == "Playing" and (now - self.last_broadcast) >= 1.0
        system_changed = self.system != self.last_system
        if not (changed or drifted or periodic or system_changed or not self.clients):
            return
        if changed:
            if not state.title:
                log.info("no active player")
            else:
                log.info(
                    "%s: %s - %s [%s] art=%s",
                    state.status,
                    state.artist or "?",
                    state.title or "?",
                    state.player,
                    state.art or "-",
                )
        self.last_identity = identity
        self.last_position = state.position
        self.last_system = self.system
        self.last_broadcast = now
        await self.broadcast()

    async def broadcast(self) -> None:
        if not self.clients:
            return
        payload = json.dumps(self.payload(), ensure_ascii=False)
        dead = []
        for ws in list(self.clients):
            try:
                await ws.send_str(payload)
            except Exception:
                dead.append(ws)
        for ws in dead:
            self.clients.discard(ws)

    async def broadcast_telemetry(self) -> None:
        if not self.telemetry_clients:
            return
        payload = json.dumps(self.telemetry, ensure_ascii=False)
        dead = []
        for ws in list(self.telemetry_clients):
            try:
                await ws.send_str(payload)
            except Exception:
                dead.append(ws)
        for ws in dead:
            self.telemetry_clients.discard(ws)

    async def command(self, name: str) -> None:
        action = COMMANDS.get(name)
        if action is None:
            log.warning("unknown command: %r", name)
            return
        if self.active is None:
            log.warning("command %s ignored: no active player", name)
            return
        log.info("command %s -> %s (%s)", name, action, self.active)
        await run_playerctl("-p", self.active, action)
        self.wake.set()

    async def poll_loop(self) -> None:
        while True:
            try:
                await self.poll()
            except Exception:
                log.exception("poll failed")
            try:
                await asyncio.wait_for(self.wake.wait(), timeout=self.interval)
            except asyncio.TimeoutError:
                pass
            self.wake.clear()

    async def system_loop(self) -> None:
        while True:
            await asyncio.sleep(self.system_interval)
            try:
                if self.refresh_system():
                    await self.maybe_broadcast()
                await self.broadcast_telemetry()
            except Exception:
                log.exception("system poll failed")


def build_app(bridge: Bridge, token: str = "") -> web.Application:
    app = web.Application()
    app["bridge"] = bridge

    def authorized(request: web.Request) -> bool:
        if not token:
            return True
        candidates = [request.query.get("token")]
        auth = request.headers.get("Authorization", "")
        if auth.startswith("Bearer "):
            candidates.append(auth[7:])
        return any(c is not None and secrets.compare_digest(c, token) for c in candidates)

    def require_token(request: web.Request) -> None:
        if not authorized(request):
            raise web.HTTPUnauthorized(headers={"WWW-Authenticate": "Bearer"})

    async def index(request: web.Request) -> web.Response:
        return web.Response(text="musicd\n", content_type="text/plain")

    async def state_handler(request: web.Request) -> web.Response:
        require_token(request)
        return web.json_response(bridge.payload())

    async def ws_handler(request: web.Request) -> web.WebSocketResponse:
        require_token(request)
        ws = web.WebSocketResponse(heartbeat=10.0)
        await ws.prepare(request)
        bridge.clients.add(ws)
        log.info("client connected (%d total)", len(bridge.clients))
        try:
            await ws.send_str(json.dumps(bridge.payload(), ensure_ascii=False))
            async for msg in ws:
                if msg.type == WSMsgType.TEXT:
                    try:
                        data = json.loads(msg.data)
                    except json.JSONDecodeError:
                        continue
                    if isinstance(data, dict) and isinstance(data.get("cmd"), str):
                        await bridge.command(data["cmd"])
                elif msg.type == WSMsgType.ERROR:
                    break
        finally:
            bridge.clients.discard(ws)
            log.info("client disconnected (%d left)", len(bridge.clients))
        return ws

    async def telemetry_handler(request: web.Request) -> web.Response:
        require_token(request)
        return web.json_response(bridge.telemetry)

    async def telemetry_ws_handler(request: web.Request) -> web.WebSocketResponse:
        require_token(request)
        ws = web.WebSocketResponse(heartbeat=10.0)
        await ws.prepare(request)
        bridge.telemetry_clients.add(ws)
        try:
            await ws.send_str(json.dumps(bridge.telemetry, ensure_ascii=False))
            async for msg in ws:
                if msg.type == WSMsgType.ERROR:
                    break
        finally:
            bridge.telemetry_clients.discard(ws)
        return ws

    async def art_handler(request: web.Request) -> web.Response:
        require_token(request)
        h = request.match_info["hash"]
        data = await bridge.art.get(h)
        if data is None:
            raise web.HTTPNotFound()
        return web.Response(
            body=data,
            content_type="application/octet-stream",
            headers={"Cache-Control": "max-age=86400"},
        )

    app.router.add_get("/", index)
    app.router.add_get("/state", state_handler)
    app.router.add_get("/ws", ws_handler)
    app.router.add_get("/telemetry", telemetry_handler)
    app.router.add_get("/telemetry/ws", telemetry_ws_handler)
    app.router.add_get("/art/{hash}", art_handler)
    return app


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--host", default="0.0.0.0", help="listen address (default: 0.0.0.0)")
    parser.add_argument("--port", type=int, default=8765, help="listen port (default: 8765)")
    parser.add_argument("--art-size", type=int, default=96, help="cover size in pixels (default: 96)")
    parser.add_argument(
        "--art-bg",
        type=parse_bg,
        default=parse_bg("0B0D12"),
        help="background color used for rounded cover corners (RRGGBB)",
    )
    parser.add_argument("--interval", type=float, default=0.4, help="poll interval in seconds")
    parser.add_argument(
        "--disk",
        default="/",
        help="filesystem path shown as the primary disk (default: /)",
    )
    parser.add_argument(
        "--token",
        default=os.environ.get("MUSICD_TOKEN", ""),
        help="require a token for /ws, /art and /state (default: $MUSICD_TOKEN or empty)",
    )
    parser.add_argument("--once", action="store_true", help="print the current state and exit")
    parser.add_argument("-v", "--verbose", action="store_true", help="debug logging")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.INFO,
        format="%(asctime)s %(levelname)s %(message)s",
        datefmt="%H:%M:%S",
    )
    bridge = Bridge(args.art_size, args.art_bg, args.interval, disk_path=args.disk)

    if args.once:
        asyncio.run(bridge.poll())
        print(json.dumps(bridge.payload(), ensure_ascii=False, indent=2))
        return 0

    async def run() -> None:
        app = build_app(bridge, args.token)
        runner = web.AppRunner(app, access_log=None)
        await runner.setup()
        site = web.TCPSite(runner, args.host, args.port)
        await site.start()
        log.info(
            "listening on http://%s:%d (art %dx%d, poll %.2fs)",
            args.host,
            args.port,
            args.art_size,
            args.art_size,
            args.interval,
        )
        poller = asyncio.create_task(bridge.poll_loop())
        system_poller = asyncio.create_task(bridge.system_loop())
        try:
            await asyncio.Event().wait()
        finally:
            poller.cancel()
            system_poller.cancel()
            await asyncio.gather(poller, system_poller, return_exceptions=True)
            await runner.cleanup()

    try:
        asyncio.run(run())
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
