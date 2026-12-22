[Russian version](README.ru.md)

# esp32-firmware — companion firmware for the M5StickC Plus 2

A full-featured firmware for the M5StickC Plus 2 that turns the stick into a desktop remote and display for a Linux PC. Three screens are available now: **Media** shows what is playing on the computer with a cover and gradient background, progress, and battery level, while the buttons control playback; **System** shows CPU load, temperature, memory, disk, and PC uptime; **Settings** lets you adjust brightness, auto-dim and auto-off delays, the screen background, and the interface language, persisted across reboots. A short press of the power button opens the screen list.

![Firmware screens: Media, System, Settings, and the screen list](docs/screenshots/en/overview.png)

<sub>Interface preview rendered from the firmware layout and fonts (English UI).</sub>

The project has two parts that work together:

- **`pc/musicd.py`** — the PC service: polls the player via MPRIS (`playerctl`), collects system telemetry, and serves state over WebSocket and covers over HTTP;
- **`firmware/`** — firmware for the M5StickC Plus 2: connects to the service over Wi-Fi, draws the UI, and sends commands back.

```
player (MPRIS) → playerctl → musicd.py ── WebSocket (JSON) ──→ M5StickC Plus 2
                               │  ←──── commands (JSON) ───────┘
                               └── HTTP: RGB565 cover
```

## Features

- current track display: 96×96 rounded cover, title, artist, progress, and time;
- screen background can be solid `COLOR_BG` or a dithered vertical gradient derived from the cover's dominant color and darkened so the text and cover stay readable;
- playback controls from the buttons: play/pause, next, and previous track;
- works with any MPRIS player (Firefox, mpv, VLC, Spotify, etc.);
- non-blocking cover download: the UI and buttons stay responsive while loading;
- on-disk cover cache on the PC: cached frames survive service restarts without re-rendering;
- optional access token between the firmware and the service;
- battery indicator, auto-dim after 30 seconds of inactivity, and optional auto-off of the display;
- Wi-Fi modem sleep and automatic reconnect to the PC when the connection drops;
- status screens: connecting to Wi-Fi, connecting to the PC, no connection to the PC, nothing playing;
- screen list opened by a short press of the power button: Media, System, and Settings;
- PC telemetry without third-party libraries: CPU load, temperature, used memory, root disk, and uptime; unavailable sensors are shown as `--`;
- interface language: Russian and English (Russian by default), switchable in Settings and saved to NVS;
- brightness, auto-dim, auto-off, and background settings: applied immediately and saved to NVS.

## Plans

- **More telemetry:** GPU, network, processes, disk selection.
- **More settings:** additional display and behavior options.

## Requirements

- M5StickC Plus 2;
- Linux PC with `playerctl` (tested on Arch);
- Python 3.10+ with `aiohttp` and `Pillow` (`python-aiohttp`, `python-pillow` on Arch);
- PlatformIO to build the firmware;
- 2.4 GHz Wi-Fi — the ESP32 does not support 5 GHz.

## Getting started

```bash
git clone https://github.com/rosepher/esp32-firmware.git
cd esp32-firmware
```

### PC

Install the dependencies (on Arch):

```bash
sudo pacman -S playerctl python-aiohttp python-pillow
```

Run manually:

```bash
python3 pc/musicd.py
```

Or install it as a systemd user service:

```bash
mkdir -p ~/.config/systemd/user
cp pc/musicd.service ~/.config/systemd/user/
$EDITOR ~/.config/systemd/user/musicd.service
systemctl --user daemon-reload
systemctl --user enable --now musicd
```

In `musicd.service`, the `WorkingDirectory` and `ExecStart` paths point to `~/projects/esp32-music` — adjust them to your repository path (for example, `~/projects/esp32-firmware`). If a token is enabled, add `Environment=MUSICD_TOKEN=...` to the `[Service]` section or pass `--token ...` in `ExecStart`.

Check it:

```bash
python3 pc/musicd.py --once        # current state, once
curl -s http://localhost:8765/state
journalctl --user -u musicd -f     # service logs
```

If a token is enabled, append it to the request: `curl -s "http://localhost:8765/state?token=YOUR_TOKEN"`.

`musicd.py` options:

- `--host` — listen address (default `0.0.0.0`);
- `--port` — port (default `8765`);
- `--interval` — player poll interval in seconds (default `0.4`);
- `--art-size` — cover size (default and in firmware — `96`);
- `--art-bg` — `RRGGBB` color used on the PC to fill the cover's rounded corners (default `0B0D12`);
- `--token` — require a token for `/ws`, `/art/<hash>`, and `/state` (defaults to `MUSICD_TOKEN`; empty means no authentication);
- `--once` — print the state and exit;
- `-v`, `--verbose` — verbose logs.

Rendered cover frames are cached on disk in `$XDG_CACHE_HOME/esp32-music/art` (or `~/.cache/esp32-music/art`).

If a firewall is enabled, allow incoming TCP on the service port (default 8765).

### Firmware

```bash
cp firmware/include/config.example.h firmware/include/config.h
$EDITOR firmware/include/config.h
cd firmware
pio run
pio run -t upload
pio device monitor
```

Fill in `config.h`:

- `WIFI_SSID`, `WIFI_PASS` — 2.4 GHz network;
- `MUSICD_HOST`, `MUSICD_PORT` — the PC's LAN IP (`ip -4 addr show scope global`) and service port;
- `MUSICD_TOKEN` — access token; an empty string disables authentication, a non-empty value must match `--token` / `MUSICD_TOKEN` on the `musicd` side;
- `SCREEN_ROTATION` — `1` or `3` (if the picture is upside down);
- `SCREEN_BRIGHTNESS` — default base brightness, 0–255;
- `COLOR_BG` — fallback background (without a cover and on status screens). The rounded cover corners are pre-blended on the PC with `--art-bg`, so keeping the two colors close makes the edges blend cleanly.

`config.h` contains your Wi-Fi credentials and token and is ignored by git.

Install PlatformIO with `sudo pacman -S platformio` or `uv tool install platformio`. Uploading needs access to the serial port: add yourself to the `uucp` group (`sudo usermod -aG uucp $USER`, then log in again). The board appears as `/dev/ttyUSB0` or `/dev/ttyACM0` depending on the USB-UART revision; if the port is not detected automatically, pass `--upload-port /dev/ttyUSB0` to `pio run -t upload`.

## Controls

| Button | Action |
| --- | --- |
| A, short press | play/pause on Media; select in the menu; change a value in Settings |
| A, hold ~0.5 s | previous track |
| B | next track on Media; next item in the menu; select a row in Settings |
| Power, short press | open or close the screen list |
| Power, hold | hardware power on/off of the board |

Buttons A and B work on the Media screen when the PC connection is up, fresh state has been received, and a track is playing. If the screen is dimmed or off, the first press of A or B only restores brightness and does not send a command; a short press of power restores brightness and opens the menu. On the System screen, buttons A and B currently do nothing. In Settings, B selects a row and A changes its value.

## Display

Resolution 240×135, landscape orientation. On the left is a 96×96 cover (or a note placeholder if missing or not loaded yet); on the right are the title (one or two lines wrapped by words, or a marquee if it does not fit), artist, progress bar, time, and playback icon. The top right corner shows the battery indicator. Separate screens are shown while connecting to Wi-Fi and the PC, when the connection is lost, and when nothing is playing. A short press of the power button opens the screen list overlay on top of the current screen.

The System screen shows CPU, temperature, memory, disk, and PC uptime rows; an unavailable sensor is displayed as `--`, and if the server sends no telemetry the screen shows `No PC data` (in Russian: «Нет данных ПК»). Labels, units, and values follow the selected interface language.

Settings has five rows: **Brightness** (40, 80, 120, 160, 200, 255), **Auto-dim** (off, 15, 30, 60, or 120 seconds), **Auto-off** (off, 1, 5, or 15 minutes), **Background** (Solid or Gradient), and **Language** (Русский or English). Labels, values, and the hint are localized; Russian is the default. Changes apply immediately and persist in NVS. The default base brightness comes from `SCREEN_BRIGHTNESS`; when idle, brightness dims to a fixed 30, and if auto-off is enabled the backlight turns off after the selected delay.

With the gradient background, the cover's dominant color is darkened and turned into an ordered-dithered vertical gradient (at RGB565 precision to avoid banding); the solid mode uses flat `COLOR_BG`. The chosen background applies to all screens, and text is drawn without a backing panel, so the background remains visible across the whole screen.

Without button presses or track changes, after the selected auto-dim delay (30 seconds by default) brightness dims to 30; auto-dim can be disabled in Settings. Auto-off is disabled by default and, when enabled, turns the backlight off after 1, 5, or 15 minutes of inactivity. Pressing A/B, a short press of power, or a track change restores full brightness.

Track position between server messages is interpolated on the device using `millis()`, and the server sends an update once per second while playing.

## Protocol

`GET /ws` (with a token enabled — `?token=...` or `Authorization: Bearer ...`) — WebSocket with JSON text frames.

State from the server:

```json
{
  "status": "Playing",
  "title": "Pulsewidth",
  "artist": "Aphex Twin",
  "album": "Selected Ambient Works 85-92",
  "duration": 228.05,
  "position": 79.23,
  "art": "5f1c0b6a9d2e4f70",
  "player": "firefox.instance_1_90646",
  "system": {
    "cpu": 12.5,
    "temp": 48.5,
    "ram_used": 8192,
    "ram_total": 32768,
    "disk_used": 250000,
    "disk_total": 512000,
    "uptime": 12345
  }
}
```

- `status` — `Playing`, `Paused`, or `Stopped`;
- `duration`, `position` — seconds;
- `art` — cover hash or `null`;
- `player` — MPRIS player name;
- `system` — PC telemetry: `cpu` in percent, `temp` in °C, `ram_*` and `disk_*` in MiB, `uptime` in seconds; an unavailable sensor is `null`. The field is optional: older firmware ignores it, and newer firmware works without it.

The server sends state on client connect, on changes (including telemetry), on telemetry updates once per second even when paused or stopped, and once per second during playback.

Commands from the device:

```json
{"cmd": "playpause"}
{"cmd": "next"}
{"cmd": "prev"}
```

`GET /art/<hash>` — 96×96 cover as raw RGB565 (little-endian, 2 bytes per pixel, 18,432 bytes). `<hash>` is the first 16 hex characters of the SHA-1 of `mpris:artUrl`.

`GET /state` — current state as JSON for debugging. `GET /` — plain-text `musicd`.

With a non-empty token, `/ws`, `/art/<hash>`, and `/state` require `?token=...` or `Authorization: Bearer ...`; a missing or wrong token returns `401` and the WebSocket does not connect. `GET /` stays open.

## Fonts

M5GFX has no built-in Cyrillic font, so the fonts are generated in advance: `tools/gen_fonts.py` takes Noto Sans (Medium 16 px, Regular 13 and 11 px), subsets it to Latin + Cyrillic + punctuation, and writes `.vlw` files into `firmware/fonts/`. They are embedded into the firmware at build time via `board_build.embed_files`.

To change the sizes or character set:

```bash
python3 tools/gen_fonts.py   # requires Pillow and fontTools, fonts in /usr/share/fonts/noto
```

Characters outside this set (emoji, CJK, etc.) are not rendered on screen; the title does not break because of them.

The README preview images are regenerated from the embedded fonts and the firmware layout in both languages:

```bash
python3 tools/render_screens.py   # requires Pillow; writes docs/screenshots/{ru,en}/
```

`README.md` shows the English set from `docs/screenshots/en/`, while `README.ru.md` shows the Russian set from `docs/screenshots/ru/`.

## Troubleshooting

- **No player in `playerctl -l`.** The player does not expose MPRIS. For Firefox, check `media.hardwaremediakeys.enabled` in `about:config`. `moc` does not support MPRIS and will not appear in the list.
- **The board is stuck on “Connecting to PC” (in Russian: «Подключение к ПК»).** On the PC, check `curl http://<IP>:8765/state` (with the token if enabled), the IP in `config.h`, that the network is 2.4 GHz, and that port 8765 is not blocked by a firewall. The PC and the board must be on the same network.
- **Response `401`.** The token in `config.h` does not match `--token` / `MUSICD_TOKEN` on `musicd`, or the server runs with a token while the firmware has none (or vice versa).
- **“No connection to PC” appears periodically (in Russian: «Нет связи с ПК»).** The heartbeat is 10 seconds, so the screen does not switch immediately when the PC disappears. If the connection drops constantly, check Wi-Fi and that the PC does not go to sleep.
- **No cover.** In Firefox on YouTube, `artUrl` is sometimes empty or points to a temporary file, and `musicd` downloads covers with a 4-second timeout. The logs show `cover <hash> failed`.
- **The picture is upside down.** Set `SCREEN_ROTATION 3`.

## Limitations

- Traffic is unencrypted (`ws://`, `http://`); the token is optional and sent in the clear. Do not expose the service port to the internet; without a token, anyone on the local network can receive state and send commands.
- Only one active player is shown: the one currently playing; if several are playing, the already selected one stays, otherwise the first from `playerctl -l` is used.
- `moc` and players without MPRIS are not supported.
- Only play/pause, next, and previous track are available. Seek, volume, shuffle/repeat, player switching, and likes are not supported.
- The `album` field from JSON is not displayed.
- The display layout is fixed: 96×96 cover, landscape orientation. The firmware does not support `--art-size` values other than 96.
- Settings only include brightness (steps 40–255), auto-dim delay (15/30/60/120 s or off), auto-off delay (1/5/15 min or off), background style (solid or gradient), and interface language (Russian or English); the dim brightness is fixed at 30.
- Telemetry only covers the root filesystem `/`; temperature may be unavailable if the system has no thermal zones. GPU, network, and processes are not collected yet.
- Wi-Fi credentials and the PC address are set in `config.h` at build time; there is no captive portal, WiFiManager, or OTA.
- The last track and cover are not persisted across reboots.
- The interface supports only Russian and English; both string tables are built into the firmware, and track metadata is shown as provided by the player.

## Tests

```bash
python3 -m unittest discover -s pc/tests -v
cd firmware && pio test -e native
pio run -e m5stick-c-plus2
```

## License

This project is licensed under the MIT License — see [`LICENSE`](LICENSE).
