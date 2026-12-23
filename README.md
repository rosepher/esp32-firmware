[Russian version](README.ru.md)

# esp32-firmware — companion firmware for the M5StickC Plus 2

A full-featured firmware for the M5StickC Plus 2 that turns the stick into a desktop remote and display for a Linux PC. Five screens are available now: **Home** is the default screen with the PC clock and date, a compact now-playing block, and key PC telemetry; **Media** shows what is playing on the computer with a cover and gradient background, progress, and battery level, while the buttons control playback; **System** has three pages for CPU load, temperature, memory, disk, and uptime plus GPU/network and top processes from the PC; **Settings** adjusts brightness, auto-dim and auto-off delays, the screen background, the interface language, and the accent theme; **Display** sets 0/180° rotation, dim brightness, auto-return, battery indicator visibility, and the disk shown in telemetry. Changes persist across reboots. A short press of the power button opens the screen list.

![Firmware screens: Home, Media, System pages, Settings, Display, and the screen list](docs/screenshots/en/overview.png)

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

- home screen: PC local clock and date, compact cover/track/progress block, and key PC telemetry (CPU and temperature, GPU and temperature, RAM, selected disk, network receive/send); buttons mirror Media;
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
- screen list opened by a short press of the power button: Home, Media, System, Settings, and Display;
- PC telemetry without third-party libraries: CPU load, temperature, memory, disk, uptime, GPU, network rates, top processes, and selectable disks; unavailable sensors are shown as `--`;
- interface language: Russian and English (Russian by default), switchable in Settings and saved to NVS;
- accent themes: Teal (default), Blue, Violet, Amber, and Rose; recolor selections, progress, the menu, values, and the battery icon without changing the background or warning color, switchable in Settings and saved to NVS;
- brightness, auto-dim, auto-off, background, language, accent theme, rotation, dim brightness, auto-return, battery indicator, and disk settings: applied immediately and saved to NVS.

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
- `--disk` — filesystem path shown as the primary disk (default `/`);
- `--token` — require a token for `/ws`, `/art/<hash>`, `/state`, `/telemetry`, and `/telemetry/ws` (defaults to `MUSICD_TOKEN`; empty means no authentication);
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
- `SCREEN_ROTATION` — `1` or `3` (base orientation; flip 180° at runtime on the Display screen);
- `SCREEN_BRIGHTNESS` — default base brightness, 0–255;
- `COLOR_BG` — fallback background (without a cover and on status screens). The rounded cover corners are pre-blended on the PC with `--art-bg`, so keeping the two colors close makes the edges blend cleanly.

`config.h` contains your Wi-Fi credentials and token and is ignored by git.

Install PlatformIO with `sudo pacman -S platformio` or `uv tool install platformio`. Uploading needs access to the serial port: add yourself to the `uucp` group (`sudo usermod -aG uucp $USER`, then log in again). The board appears as `/dev/ttyUSB0` or `/dev/ttyACM0` depending on the USB-UART revision; if the port is not detected automatically, pass `--upload-port /dev/ttyUSB0` to `pio run -t upload`.

## Controls

| Button | Action |
| --- | --- |
| A, short press | play/pause on Home and Media; cycle System pages; select in the menu; change a value in Settings or Display |
| A, hold ~0.5 s | previous track |
| B | next track on Home and Media; next item in the menu; select a row in Settings or Display |
| Power, short press | open or close the screen list |
| Power, hold | hardware power on/off of the board |

Buttons A and B work on the Home and Media screens when the PC connection is up, fresh state has been received, and a track is playing. If the screen is dimmed or off, the first press of A or B only restores brightness and does not send a command; a short press of power restores brightness and opens the menu. On the System screen, A cycles the three telemetry pages and B does nothing. In Settings and Display, B selects a row and A changes its value. When auto-return is enabled, inactivity on any screen other than Home returns to Home after the selected delay.

## Display

Resolution 240×135, landscape orientation. Separate screens are shown while connecting to Wi-Fi and the PC, when the connection is lost, and when nothing is playing. A short press of the power button opens the screen list overlay on top of the current screen.

The Home screen is the default on boot. It shows the PC local time as `HH:MM` at top left (or `--:--` when the PC clock is unavailable), the local date and weekday next to it (`Tue, 23 Dec`; or `23 дек, вт` in Russian; `--` without a clock), a 48×48 downscaled cover, title and artist (marquee on overflow), progress bar, and track time. Below is a compact metric grid: CPU load and temperature, GPU load and temperature, RAM used/total, selected disk usage in percent, and network receive/send rates; unavailable sensors show `--`, and CPU/RAM/disk fall back to the legacy `system` object when extended telemetry is absent. The selected background style applies, and battery visibility follows Display.

The Media screen shows a 96×96 cover (or a note placeholder if missing or not loaded yet) on the left and, on the right, the title (one or two lines wrapped by words, or a marquee if it does not fit), artist, progress bar, time, and playback icon. The top right corner shows the battery indicator.

The System screen has three pages, with `1/3`, `2/3`, or `3/3` in the header. The overview page shows CPU, temperature, memory, the disk selected on the Display screen, and PC uptime; the second page shows GPU load, GPU temperature, VRAM, and network receive/send rates; the third page lists the top five processes with CPU and memory. An unavailable sensor is displayed as `--`, an empty process list shows `No processes`, and if the server sends no telemetry the screen shows `No PC data` (in Russian: «Нет данных ПК»). Labels, units, and values follow the selected interface language.

Settings has six rows: **Brightness** (40, 80, 120, 160, 200, 255), **Auto-dim** (off, 15, 30, 60, or 120 seconds), **Auto-off** (off, 1, 5, or 15 minutes), **Background** (Solid or Gradient), **Language** (Русский or English), and **Accent** (Teal, Blue, Violet, Amber, or Rose; default Teal). The accent colors are Teal `#5EEAD4`, Blue `#60A5FA`, Violet `#A78BFA`, Amber `#FBBF24`, and Rose `#FB7185`. The accent applies to the progress bar and play icon, the menu border and highlighted item, the selected row stripe and its value in Settings and Display, and the battery indicator (except low or unknown); the background, main text, and warning color stay unchanged. Changing the accent redraws the active screen immediately and persists in NVS. Display has five rows: **Rotation** (Normal or Flipped, 0/180°), **Dim brightness** (10, 30, 60, or 100; default 30), **Auto-return** (off, 15, 30, or 60 seconds), **Battery** (On or Off), and **Disk** (cycles the disks reported by the PC). Labels, values, and the hint are localized; Russian is the default. Changes apply immediately and persist in NVS. The default base brightness comes from `SCREEN_BRIGHTNESS`; when idle, brightness dims to the configured dim brightness, and if auto-off is enabled the backlight turns off after the selected delay.

With the gradient background, the cover's dominant color is darkened and turned into an ordered-dithered vertical gradient (at RGB565 precision to avoid banding); the solid mode uses flat `COLOR_BG`. The chosen background applies to all screens, and text is drawn without a backing panel, so the background remains visible across the whole screen.

Without button presses or track changes, after the selected auto-dim delay (30 seconds by default) brightness dims to the brightness chosen on Display (30 by default); auto-dim can be disabled in Settings. Auto-off is disabled by default and, when enabled, turns the backlight off after 1, 5, or 15 minutes of inactivity. Pressing A/B, a short press of power, or a track change restores full brightness. Auto-return is disabled by default; when enabled on Display, inactivity on any screen other than Home returns to Home after 15, 30, or 60 seconds.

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
- `system` — PC telemetry: `cpu` in percent, `temp` in °C, `ram_*` and `disk_*` in MiB, `uptime` in seconds; an unavailable sensor is `null`. The field is optional: older firmware ignores it, and newer firmware works without it. Its seven keys are unchanged; `disk_*` follows `--disk` (default `/`).

The server sends state on client connect, on changes (including telemetry), on telemetry updates once per second even when paused or stopped, and once per second during playback.

Commands from the device:

```json
{"cmd": "playpause"}
{"cmd": "next"}
{"cmd": "prev"}
```

Extended telemetry is served separately so the `/ws` payload stays compatible: `GET /telemetry` and WebSocket `/telemetry/ws` send:

```json
{
  "gpu": {"load": 34.0, "temp": 62.0, "vram_used": 4096, "vram_total": 8192},
  "network": {"iface": "wlan0", "rx_bps": 12500.0, "tx_bps": 2100.0},
  "processes": [
    {"pid": 1234, "name": "firefox", "cpu": 48.0, "mem_mib": 1229}
  ],
  "disks": [
    {"path": "/", "used_mib": 244100, "total_mib": 512000}
  ],
  "disk": "/",
  "clock": {"epoch": 1766489520, "offset": 10800}
}
```

- `gpu` — object from DRM sysfs (`load` in percent, `temp` in °C, `vram_*` in MiB) or `null` when no supported GPU is found; unavailable GPU sensors are `null`;
- `network` — the default-route interface and rates in bytes per second (`rx_bps`, `tx_bps`), `null` on the first sample or when the interface changes;
- `processes` — up to five processes sorted by CPU then memory (`pid`, `name`, `cpu` percent, `mem_mib`);
- `disks` — up to six filesystem mounts with `path`, `used_mib`, and `total_mib`, selected `--disk` first; `disk` is the configured primary path;
- `clock` — `epoch` (UTC seconds at sample time) and `offset` (the PC's local UTC offset in seconds, east positive), used for the Home clock.

`GET /telemetry/ws` sends the current object on connect and an update once per second, including while playback is paused or stopped.

`GET /art/<hash>` — 96×96 cover as raw RGB565 (little-endian, 2 bytes per pixel, 18,432 bytes). `<hash>` is the first 16 hex characters of the SHA-1 of `mpris:artUrl`.

`GET /state` — current state as JSON for debugging. `GET /` — plain-text `musicd`.

With a non-empty token, `/ws`, `/art/<hash>`, `/state`, `/telemetry`, and `/telemetry/ws` require `?token=...` or `Authorization: Bearer ...`; a missing or wrong token returns `401` and the WebSocket does not connect. `GET /` stays open.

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
- **The picture is upside down.** Set **Rotation** to Flipped on the Display screen, or set `SCREEN_ROTATION 3`.

## Limitations

- Traffic is unencrypted (`ws://`, `http://`); the token is optional and sent in the clear. Do not expose the service port to the internet; without a token, anyone on the local network can receive state and send commands.
- Only one active player is shown: the one currently playing; if several are playing, the already selected one stays, otherwise the first from `playerctl -l` is used.
- `moc` and players without MPRIS are not supported.
- Only play/pause, next, and previous track are available. Seek, volume, shuffle/repeat, player switching, and likes are not supported.
- The `album` field from JSON is not displayed.
- The display layout is fixed: Media uses a 96×96 cover (Home downsamples it to 48×48), landscape orientation. The firmware does not support `--art-size` values other than 96.
- Settings and Display cover brightness (steps 40–255), auto-dim delay (15/30/60/120 s or off), auto-off delay (1/5/15 min or off), background style (solid or gradient), interface language (Russian or English), accent theme (Teal, Blue, Violet, Amber, or Rose), rotation (0/180°), dim brightness (10/30/60/100), auto-return (off/15/30/60 s), battery indicator visibility, and primary disk selection.
- Telemetry is Linux-specific: temperature and GPU data may be unavailable depending on the system's thermal zones and DRM drivers; network rates cover only the default-route interface, processes are limited to the top five, and disks to six non-pseudo filesystem mounts. The Home clock is derived from the PC clock sent in telemetry, so it updates while telemetry is connected and shows `--:--` without it.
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
