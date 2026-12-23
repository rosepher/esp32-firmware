#!/usr/bin/env python3
"""Render Russian and English README previews from the firmware layout and VLW fonts.

Usage: python3 tools/render_screens.py [--out docs/screenshots]

Writes separate "ru" and "en" sets (home, overview + media, system pages,
settings, display, and menu) under the output directory. The images mirror the
240x135 coordinates, colors, RGB565 panel quantization, and Bayer-dithered cover
gradient used by firmware/src/ui.cpp and music_core::gradient_pixel(). They are
rendered previews, not captures from a physical board.
"""

from __future__ import annotations

import argparse
import math
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
W, H = 240, 135

COLOR_BG = 0x05070A
COLOR_SURFACE = 0x171C26
COLOR_TRACK = 0x232B38
COLOR_TEXT = 0xF2F5F9
COLOR_DIM = 0x8E99AB
COLOR_FAINT = 0x5E6A7C
COLOR_ACCENT = 0x5EEAD4
COLOR_WARN = 0xF87171

ART_X, ART_Y, ART_SIZE = 8, 20, 96
COL_X, COL_W = 114, 118

TEXTS = {
    "ru": {
        "home_clock": "14:32",
        "home_date": "23 дек, вт",
        "home_title": "Pulsewidth",
        "home_artist": "Aphex Twin",
        "home_time": "1:19 / 3:48",
        "home_metrics": [
            ("CPU", "23% · 48.5 °C", "GPU", "34% · 62.0 °C"),
            ("ОЗУ", "8.0 / 32.0 ГБ", "Диск", "49%"),
            ("Приём", "12.5 КБ/с", "Отдача", "2.1 КБ/с"),
        ],
        "system_title": "Система",
        "system_labels": ["CPU", "Температура", "Память", "Диск", "Аптайм"],
        "system_values": ["12%", "48.5 °C", "8.0 / 32.0 ГБ", "244.1 / 500.0 ГБ",
                          "3 ч 25 мин"],
        "system_gpu_labels": ["GPU", "Темп. GPU", "Видеопамять", "Приём сети",
                              "Отдача сети"],
        "system_gpu_values": ["34%", "62.0 °C", "4.2 / 8.0 ГБ", "12.5 КБ/с",
                              "2.1 КБ/с"],
        "processes": [
            ("firefox", "48% · 1.2 ГБ"),
            ("mpv", "22% · 640 МБ"),
            ("python3", "8% · 320 МБ"),
            ("pipewire", "4% · 64 МБ"),
            ("alacritty", "2% · 48 МБ"),
        ],
        "settings_title": "Настройки",
        "settings_labels": ["Яркость", "Автозатемнение", "Автовыключение", "Фон", "Язык",
                            "Акцент"],
        "settings_values": ["200", "30 с", "5 мин", "Градиент", "Русский", "Бирюзовый"],
        "settings_hint": "B — строка, A — изменить",
        "display_title": "Экран",
        "display_labels": ["Поворот", "Яркость затемнения", "Автовозврат", "Батарея",
                           "Диск"],
        "display_values": ["Обычный", "30", "30 с", "Вкл", "/"],
        "menu_titles": ["Главная", "Мультимедиа", "Система", "Настройки", "Экран"],
    },
    "en": {
        "home_clock": "14:32",
        "home_date": "Tue, 23 Dec",
        "home_title": "Pulsewidth",
        "home_artist": "Aphex Twin",
        "home_time": "1:19 / 3:48",
        "home_metrics": [
            ("CPU", "23% · 48.5 °C", "GPU", "34% · 62.0 °C"),
            ("RAM", "8.0 / 32.0 GB", "Disk", "49%"),
            ("Down", "12.5 KB/s", "Up", "2.1 KB/s"),
        ],
        "system_title": "System",
        "system_labels": ["CPU", "Temperature", "Memory", "Disk", "Uptime"],
        "system_values": ["12%", "48.5 °C", "8.0 / 32.0 GB", "244.1 / 500.0 GB",
                          "3 h 25 min"],
        "system_gpu_labels": ["GPU", "GPU temp", "VRAM", "Download", "Upload"],
        "system_gpu_values": ["34%", "62.0 °C", "4.2 / 8.0 GB", "12.5 KB/s",
                              "2.1 KB/s"],
        "processes": [
            ("firefox", "48% · 1.2 GB"),
            ("mpv", "22% · 640 MB"),
            ("python3", "8% · 320 MB"),
            ("pipewire", "4% · 64 MB"),
            ("alacritty", "2% · 48 MB"),
        ],
        "settings_title": "Settings",
        "settings_labels": ["Brightness", "Auto-dim", "Auto-off", "Background", "Language",
                            "Accent"],
        "settings_values": ["200", "30 s", "5 min", "Gradient", "English", "Teal"],
        "settings_hint": "B — next row, A — change",
        "display_title": "Display",
        "display_labels": ["Rotation", "Dim brightness", "Auto-return", "Battery", "Disk"],
        "display_values": ["Normal", "30", "30 s", "On", "/"],
        "menu_titles": ["Home", "Multimedia", "System", "Settings", "Display"],
    },
}


def rgb(value: int) -> tuple[int, int, int]:
    return ((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF)


def quantize565(color: tuple[int, int, int]) -> tuple[int, int, int]:
    r, g, b = color
    r5, g6, b5 = r >> 3, g >> 2, b >> 3
    return ((r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2))


def panel565(image: Image.Image) -> Image.Image:
    """Quantize an RGB image to the panel's RGB565 precision."""
    r, g, b = image.split()
    r = r.point(lambda v: (v & 0xF8) | (v >> 5))
    g = g.point(lambda v: (v & 0xFC) | (v >> 6))
    b = b.point(lambda v: (v & 0xF8) | (v >> 5))
    return Image.merge("RGB", (r, g, b))


class VFont:
    """Minimal parser/renderer for the M5GFX VLW v1 fonts in firmware/fonts."""

    def __init__(self, path: Path) -> None:
        data = path.read_bytes()
        count, _version, y_advance, _, ascent, descent = struct.unpack_from(">6I", data, 0)
        self.ascent = ascent
        self.descent = descent
        self.y_advance = max(y_advance, ascent + descent)
        self.glyphs: dict[int, tuple[int, int, int, int, int, bytes]] = {}
        offset = 24 + count * 28
        for i in range(count):
            cp, h, w, advance, top, left, _ = struct.unpack_from(">7I", data, 24 + i * 28)
            bitmap = data[offset : offset + h * w]
            offset += h * w
            self.glyphs[cp] = (h, w, advance, top, left, bitmap)

    def width(self, text: str) -> int:
        return sum(self._glyph(ch)[2] for ch in text)

    def draw(self, canvas: Image.Image, x: int, y: int, text: str,
             color: tuple[int, int, int]) -> None:
        if not text:
            return
        mask = Image.new("L", canvas.size, 0)
        cursor = x
        for ch in text:
            h, w, advance, top, left, bitmap = self._glyph(ch)
            if w and h:
                glyph = Image.frombytes("L", (w, h), bitmap)
                mask.paste(glyph, (cursor + left, y + self.ascent - top))
            cursor += advance
        canvas.paste(color, (0, 0), mask)

    def _glyph(self, ch: str) -> tuple[int, int, int, int, int, bytes]:
        glyph = self.glyphs.get(ord(ch))
        if glyph is None:
            raise KeyError(f"character U+{ord(ch):04X} is missing from the VLW font")
        return glyph


def load_fonts() -> dict[str, VFont]:
    fonts = ROOT / "firmware" / "fonts"
    return {
        "title": VFont(fonts / "font_title.vlw"),
        "body": VFont(fonts / "font_body.vlw"),
        "small": VFont(fonts / "font_small.vlw"),
    }


# firmware/lib/music_core/music_core.cpp gradient_pixel()
_BAYER = (
    (0, 8, 2, 10),
    (12, 4, 14, 6),
    (3, 11, 1, 9),
    (15, 7, 13, 5),
)


def gradient_pixel(top: int, bottom: int, x: int, y: int, height: int) -> int:
    if top == bottom:
        return top
    if height < 2:
        return top
    y = max(0, min(height - 1, y))
    bayer = _BAYER[y & 3][x % 4]
    den = height - 1
    d = den * 255

    def channel(top_c: int, bottom_c: int, levels: int) -> int:
        num = top_c * (den - y) + bottom_c * y
        scaled = num * (levels - 1) * 16
        threshold = bayer * d
        level = (2 * (scaled + threshold) + d) // (32 * d)
        level = min(level, levels - 1)
        if levels == 32:
            return (level << 3) | (level >> 2)
        return (level << 2) | (level >> 4)

    r = channel((top >> 16) & 0xFF, (bottom >> 16) & 0xFF, 32)
    g = channel((top >> 8) & 0xFF, (bottom >> 8) & 0xFF, 64)
    b = channel(top & 0xFF, bottom & 0xFF, 32)
    return (r << 16) | (g << 8) | b


def make_cover() -> Image.Image:
    """An original abstract cover: deep teal field, coral sun, wave rings."""
    size = 384
    img = Image.new("RGB", (size, size))
    px = img.load()
    c0 = (18, 70, 96)
    c1 = (48, 150, 178)
    for yy in range(size):
        t = yy / (size - 1)
        for xx in range(size):
            s = 0.75 * t + 0.25 * (xx / (size - 1))
            px[xx, yy] = (
                round(c0[0] + (c1[0] - c0[0]) * s),
                round(c0[1] + (c1[1] - c0[1]) * s),
                round(c0[2] + (c1[2] - c0[2]) * s),
            )
    draw = ImageDraw.Draw(img)
    for i in range(-3, 6):
        y0 = i * 74
        draw.polygon(
            [(0, y0), (size, y0 - 120), (size, y0 - 96), (0, y0 + 24)],
            fill=(21, 82, 108),
        )
    draw.ellipse([244, 20, 364, 140], fill=(243, 143, 107))
    draw.ellipse([260, 36, 348, 124], fill=(250, 178, 136))
    for radius, width in ((56, 4), (78, 3), (100, 2)):
        draw.ellipse([148 - radius, 252 - radius, 148 + radius, 252 + radius],
                     outline=(143, 222, 218), width=width)
    points = []
    for x in range(0, size + 1, 8):
        y = 300 + 18 * math.sin(x / 34.0) + 10 * math.sin(x / 17.0)
        points.append((x, round(y)))
    draw.polygon([(0, size)] + points + [(size, size)], fill=(10, 45, 62))
    draw.ellipse([44, 46, 76, 78], fill=(247, 229, 192))

    # Mirror pc/musicd.py encode_cover(): LANCZOS resize to 96x96, composite
    # rounded corners towards flat COLOR_BG, then quantize to RGB565.
    img = img.resize((ART_SIZE, ART_SIZE), Image.Resampling.LANCZOS)
    scale = 4
    mask = Image.new("L", (ART_SIZE * scale, ART_SIZE * scale), 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        (0, 0, ART_SIZE * scale - 1, ART_SIZE * scale - 1), radius=8 * scale, fill=255
    )
    mask = mask.resize((ART_SIZE, ART_SIZE), Image.Resampling.BOX)
    img = Image.composite(img, Image.new("RGB", (ART_SIZE, ART_SIZE), rgb(COLOR_BG)), mask)
    return panel565(img)


def cover_gradient(cover: Image.Image) -> tuple[int, int]:
    """Mirror music_core::cover_gradient() over the RGB565 cover pixels."""
    data = cover.tobytes()
    counts = [0] * 512
    keys = []
    for i in range(0, len(data), 3):
        r, g, b = data[i], data[i + 1], data[i + 2]
        color = (r << 16) | (g << 8) | b
        key = ((color >> 21) << 6) | (((color >> 13) & 7) << 3) | ((color >> 5) & 7)
        keys.append(key)
        counts[key] += 1
    best = max(range(512), key=counts.__getitem__)

    sums = [0, 0, 0]
    n = 0
    for i, key in enumerate(keys):
        if key != best:
            continue
        sums[0] += data[i * 3]
        sums[1] += data[i * 3 + 1]
        sums[2] += data[i * 3 + 2]
        n += 1

    def darken(total: int, percent: int, cap: int) -> int:
        return min((total // n) * percent // 100, cap)

    top = (darken(sums[0], 32, 64) << 16) | (darken(sums[1], 32, 64) << 8) | darken(
        sums[2], 32, 64
    )
    bottom = (darken(sums[0], 11, 22) << 16) | (darken(sums[1], 11, 22) << 8) | darken(
        sums[2], 11, 22
    )
    return top, bottom


def make_background(top: int | None, bottom: int | None) -> Image.Image:
    if top is None or top == bottom:
        return Image.new("RGB", (W, H), quantize565(rgb(COLOR_BG if top is None else top)))
    img = Image.new("RGB", (W, H))
    px = img.load()
    for yy in range(H):
        for xx in range(W):
            px[xx, yy] = rgb(gradient_pixel(top, bottom, xx, yy, H))
    return img


def draw_battery(canvas: Image.Image, fonts: dict[str, VFont], percent: int) -> None:
    draw = ImageDraw.Draw(canvas)
    label = f"{percent}%"
    small = fonts["small"]
    text_w = small.width(label)
    color = rgb(COLOR_WARN if percent <= 25 else COLOR_ACCENT)
    body_w, body_h = 20, 10
    bx = W - 6 - (26 + text_w)
    by = 5
    draw.rounded_rectangle([bx, by, bx + body_w - 1, by + body_h - 1], radius=2,
                           outline=color, width=1)
    draw.rectangle([bx + body_w, by + 3, bx + body_w + 1, by + 6], fill=color)
    segments = (min(percent, 100) * 4 + 99) // 100
    for i in range(segments):
        draw.rectangle([bx + 2 + i * 4, by + 2, bx + 4 + i * 4, by + 7], fill=color)
    small.draw(canvas, bx + 26, 3, label, rgb(COLOR_TEXT))


def render_media(fonts: dict[str, VFont], cover: Image.Image, bg: Image.Image) -> Image.Image:
    canvas = bg.copy()
    draw_battery(canvas, fonts, 87)
    canvas.paste(cover, (ART_X, ART_Y))

    title = fonts["title"]
    body = fonts["body"]
    small = fonts["small"]
    title.draw(canvas, COL_X, 31, "Pulsewidth", rgb(COLOR_TEXT))
    body.draw(canvas, COL_X, 65, "Aphex Twin", rgb(COLOR_TEXT))

    draw = ImageDraw.Draw(canvas)
    draw.rounded_rectangle([COL_X, 96, COL_X + COL_W - 1, 99], radius=2,
                           fill=rgb(COLOR_TRACK))
    pos, duration = 79.23, 228.05
    fill_w = int(COL_W * pos / duration + 0.5)
    draw.rounded_rectangle([COL_X, 96, COL_X + fill_w - 1, 99], radius=2,
                           fill=rgb(COLOR_ACCENT))
    draw.polygon([(COL_X + 1, 107), (COL_X + 1, 117), (COL_X + 9, 112)],
                 fill=rgb(COLOR_ACCENT))
    small.draw(canvas, COL_X + 15, 105, "1:19 / 3:48", rgb(COLOR_TEXT))
    return panel565(canvas)


def render_system(fonts: dict[str, VFont], bg: Image.Image, lang: str,
                  page: int = 0) -> Image.Image:
    texts = TEXTS[lang]
    canvas = bg.copy()
    draw_battery(canvas, fonts, 87)
    small = fonts["small"]
    body = fonts["body"]
    title = texts["system_title"]
    small.draw(canvas, 8, 5, title, rgb(COLOR_DIM))
    small.draw(canvas, 8 + small.width(title) + 8, 5, f"{page + 1}/3",
               rgb(COLOR_FAINT))

    draw = ImageDraw.Draw(canvas)
    if page == 2:
        for i, (name, uses) in enumerate(texts["processes"]):
            y = 24 + i * 21
            body.draw(canvas, 10, y, name, rgb(COLOR_TEXT))
            uses_w = body.width(uses)
            body.draw(canvas, W - 10 - uses_w, y, uses, rgb(COLOR_DIM))
            if i < 4:
                draw.rectangle([10, y + 18, W - 11, y + 18], fill=rgb(COLOR_TRACK))
        return panel565(canvas)

    if page == 1:
        labels = texts["system_gpu_labels"]
        values = texts["system_gpu_values"]
    else:
        labels = texts["system_labels"]
        values = texts["system_values"]
    for i, (label, value) in enumerate(zip(labels, values)):
        y = 24 + i * 21
        body.draw(canvas, 10, y, label, rgb(COLOR_DIM))
        value_w = body.width(value)
        body.draw(canvas, W - 10 - value_w, y, value, rgb(COLOR_TEXT))
        if i < 4:
            draw.rectangle([10, y + 18, W - 11, y + 18], fill=rgb(COLOR_TRACK))
    return panel565(canvas)


def render_settings(fonts: dict[str, VFont], bg: Image.Image, lang: str) -> Image.Image:
    texts = TEXTS[lang]
    canvas = bg.copy()
    draw_battery(canvas, fonts, 87)
    small = fonts["small"]
    body = fonts["body"]
    small.draw(canvas, 8, 5, texts["settings_title"], rgb(COLOR_DIM))

    labels = texts["settings_labels"]
    values = texts["settings_values"]
    selected = 5
    draw = ImageDraw.Draw(canvas)
    for i, (label, value) in enumerate(zip(labels, values)):
        y = 18 + i * 17
        if i == selected:
            draw.rounded_rectangle([8, y - 1, W - 9, y + 14], radius=5,
                                   fill=rgb(COLOR_SURFACE))
            draw.rectangle([8, y - 1, 10, y + 14], fill=rgb(COLOR_ACCENT))
        body.draw(canvas, 18, y, label, rgb(COLOR_TEXT if i == selected else COLOR_DIM))
        value_w = body.width(value)
        body.draw(canvas, W - 18 - value_w, y, value,
                  rgb(COLOR_ACCENT if i == selected else COLOR_TEXT))
    hint = texts["settings_hint"]
    hint_w = small.width(hint)
    small.draw(canvas, (W - hint_w) // 2, 120, hint, rgb(COLOR_FAINT))
    return panel565(canvas)


def render_display(fonts: dict[str, VFont], bg: Image.Image, lang: str) -> Image.Image:
    texts = TEXTS[lang]
    canvas = bg.copy()
    draw_battery(canvas, fonts, 87)
    small = fonts["small"]
    body = fonts["body"]
    small.draw(canvas, 8, 5, texts["display_title"], rgb(COLOR_DIM))

    labels = texts["display_labels"]
    values = texts["display_values"]
    selected = 1
    draw = ImageDraw.Draw(canvas)
    for i, (label, value) in enumerate(zip(labels, values)):
        y = 20 + i * 19
        if i == selected:
            draw.rounded_rectangle([8, y - 1, W - 9, y + 16], radius=5,
                                   fill=rgb(COLOR_SURFACE))
            draw.rectangle([8, y - 1, 10, y + 16], fill=rgb(COLOR_ACCENT))
        body.draw(canvas, 18, y, label, rgb(COLOR_TEXT if i == selected else COLOR_DIM))
        value_w = body.width(value)
        body.draw(canvas, W - 18 - value_w, y, value,
                  rgb(COLOR_ACCENT if i == selected else COLOR_TEXT))
    hint = texts["settings_hint"]
    hint_w = small.width(hint)
    small.draw(canvas, (W - hint_w) // 2, 117, hint, rgb(COLOR_FAINT))
    return panel565(canvas)


def render_home(fonts: dict[str, VFont], cover: Image.Image, bg: Image.Image,
                lang: str) -> Image.Image:
    texts = TEXTS[lang]
    canvas = bg.copy()
    draw_battery(canvas, fonts, 87)
    art = cover.resize((48, 48), Image.Resampling.BOX)
    canvas.paste(art, (8, 23))

    title_font = fonts["title"]
    body = fonts["body"]
    small = fonts["small"]
    title_font.draw(canvas, 8, 0, texts["home_clock"], rgb(COLOR_TEXT))
    small.draw(canvas, 72, 4, texts["home_date"], rgb(COLOR_DIM))
    body.draw(canvas, 64, 21, texts["home_title"], rgb(COLOR_TEXT))
    small.draw(canvas, 64, 37, texts["home_artist"], rgb(COLOR_DIM))

    draw = ImageDraw.Draw(canvas)
    draw.rounded_rectangle([64, 54, 64 + 168 - 1, 57], radius=2,
                           fill=rgb(COLOR_TRACK))
    pos, duration = 79.23, 228.05
    fill_w = int(168 * pos / duration + 0.5)
    draw.rounded_rectangle([64, 54, 64 + fill_w - 1, 57], radius=2,
                           fill=rgb(COLOR_ACCENT))
    small.draw(canvas, 64, 60, texts["home_time"], rgb(COLOR_DIM))

    draw.rectangle([8, 76, W - 9, 76], fill=rgb(COLOR_TRACK))
    for row, metrics in enumerate(texts["home_metrics"]):
        y = 80 + row * 17
        for col, (label, value) in enumerate(
            ((metrics[0], metrics[1]), (metrics[2], metrics[3]))
        ):
            x = 10 if col == 0 else 124
            small.draw(canvas, x, y, label, rgb(COLOR_DIM))
            small.draw(canvas, x + small.width(label) + 5, y, value, rgb(COLOR_TEXT))
    return panel565(canvas)


def render_menu(fonts: dict[str, VFont], base: Image.Image, lang: str) -> Image.Image:
    canvas = base.copy()
    draw = ImageDraw.Draw(canvas)
    pad, width = 10, 152
    titles = TEXTS[lang]["menu_titles"]
    count = len(titles)
    row_h = (H - 2 * pad) // count if count > 4 else 26
    height = 2 * pad + count * row_h
    x = (W - width) // 2
    y = (H - height) // 2
    draw.rounded_rectangle([x, y, x + width - 1, y + height - 1], radius=8,
                           fill=rgb(COLOR_SURFACE))
    draw.rounded_rectangle([x, y, x + width - 1, y + height - 1], radius=8,
                           outline=rgb(COLOR_ACCENT), width=1)
    body = fonts["body"]
    for i, title in enumerate(titles):
        row_y = y + pad + i * row_h
        if i == 0:
            draw.rounded_rectangle([x + 6, row_y, x + width - 7, row_y + row_h - 3],
                                   radius=5, fill=rgb(COLOR_TRACK))
            draw.rectangle([x + 6, row_y, x + 8, row_y + row_h - 3],
                           fill=rgb(COLOR_ACCENT))
        title_w = body.width(title)
        body.draw(canvas, x + (width - title_w) // 2, row_y + 3, title,
                  rgb(COLOR_TEXT if i == 0 else COLOR_DIM))
    return panel565(canvas)


def rounded_card(image: Image.Image, size: tuple[int, int], radius: int) -> Image.Image:
    card = image.resize(size, Image.Resampling.NEAREST).convert("RGBA")
    mask = Image.new("L", size, 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, size[0] - 1, size[1] - 1],
                                           radius=radius, fill=255)
    out = Image.new("RGBA", size, (0, 0, 0, 0))
    out.paste(card, (0, 0), mask)
    return out


def render_overview(screens: list[Image.Image]) -> Image.Image:
    card_w, card_h, gap, margin = 480, 270, 28, 40
    cols = 2
    rows = (len(screens) + cols - 1) // cols
    width = cols * card_w + (cols - 1) * gap + 2 * margin
    height = rows * card_h + (rows - 1) * gap + 2 * margin
    bg = Image.new("RGB", (width, height))
    px = bg.load()
    top, bottom = (13, 20, 28), (5, 7, 10)
    for yy in range(height):
        t = yy / (height - 1)
        color = (
            round(top[0] + (bottom[0] - top[0]) * t),
            round(top[1] + (bottom[1] - top[1]) * t),
            round(top[2] + (bottom[2] - top[2]) * t),
        )
        for xx in range(width):
            px[xx, yy] = color
    canvas = bg.convert("RGBA")
    for i, screen in enumerate(screens):
        col, row = i % cols, i // cols
        x = margin + col * (card_w + gap)
        y = margin + row * (card_h + gap)
        shadow = Image.new("RGBA", (card_w + 40, card_h + 40), (0, 0, 0, 0))
        ImageDraw.Draw(shadow).rounded_rectangle(
            [20, 24, 20 + card_w - 1, 24 + card_h - 1], radius=18, fill=(0, 0, 0, 140)
        )
        shadow = shadow.filter(ImageFilter.GaussianBlur(14))
        canvas.alpha_composite(shadow, (x - 20, y - 20))
        canvas.alpha_composite(rounded_card(screen, (card_w, card_h), 16), (x, y))
        ImageDraw.Draw(canvas).rounded_rectangle(
            [x, y, x + card_w - 1, y + card_h - 1], radius=16,
            outline=(42, 56, 72, 255), width=1,
        )
    return canvas.convert("RGB")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", default=str(ROOT / "docs" / "screenshots"))
    args = parser.parse_args()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)

    fonts = load_fonts()
    cover = make_cover()
    top, bottom = cover_gradient(cover)
    print(f"cover gradient: top=#{top:06X} bottom=#{bottom:06X}")
    gradient_bg = make_background(top, bottom)
    solid_bg = make_background(None, None)

    for lang in ("ru", "en"):
        lang_out = out / lang
        lang_out.mkdir(parents=True, exist_ok=True)
        screens = [
            ("home", render_home(fonts, cover, gradient_bg, lang)),
            ("media", render_media(fonts, cover, gradient_bg)),
            ("system", render_system(fonts, gradient_bg, lang, 0)),
            ("system_gpu", render_system(fonts, gradient_bg, lang, 1)),
            ("system_processes", render_system(fonts, gradient_bg, lang, 2)),
            ("settings", render_settings(fonts, gradient_bg, lang)),
            ("display", render_display(fonts, gradient_bg, lang)),
            ("menu", render_menu(fonts, render_system(fonts, solid_bg, lang, 0), lang)),
        ]
        for name, image in screens:
            image.resize((W * 3, H * 3), Image.Resampling.NEAREST).save(
                lang_out / f"{name}.png"
            )
        render_overview([image for _, image in screens]).save(lang_out / "overview.png")
        print(f"wrote {len(screens) + 1} {lang} images to {lang_out}")


if __name__ == "__main__":
    main()
