#!/usr/bin/env python3
"""Generate VLW bitmap fonts (for M5GFX) from Noto Sans.

Usage: python3 tools/gen_fonts.py [--font-dir /usr/share/fonts/noto] [--out firmware/fonts]
Needs Pillow and fontTools. Re-run only when changing sizes or charset.
"""

from __future__ import annotations

import argparse
import struct
from pathlib import Path

from PIL import ImageFont
from fontTools.ttLib import TTFont

RANGES = [
    (0x20, 0x7E),  # Basic Latin
    (0xA0, 0xFF),  # Latin-1 Supplement (accented names, «», ×, °)
    (0x0400, 0x045F),  # Cyrillic
    (0x2010, 0x2027),  # dashes, quotes, bullet, ellipsis
    (0x2030, 0x203A),  # per mille, guillemets
    (0x20AC, 0x20AC),  # euro
    (0x20BD, 0x20BD),  # ruble
    (0x2116, 0x2116),  # numero sign
    (0x2190, 0x2193),  # arrows
    (0x266A, 0x266B),  # music notes
    (0x25B6, 0x25B6),  # play triangle
]

FONTS = [
    # (output name, source file, pixel size)
    ("font_title", "NotoSans-Medium.ttf", 16),
    ("font_body", "NotoSans-Regular.ttf", 13),
    ("font_small", "NotoSans-Regular.ttf", 11),
]


def supported_codepoints(path: Path) -> set[int]:
    with TTFont(path, lazy=True) as tt:
        return set(tt.getBestCmap().keys())


def build_charset(path: Path) -> list[int]:
    cmap = supported_codepoints(path)
    chars: set[int] = set()
    for lo, hi in RANGES:
        chars.update(cp for cp in range(lo, hi + 1) if cp in cmap and cp != 0x7F)
    return sorted(chars)


def rasterize(font_path: Path, size: int, chars: list[int]):
    font = ImageFont.truetype(str(font_path), size)
    font_ascent, font_descent = font.getmetrics()
    glyphs = []
    for cp in chars:
        ch = chr(cp)
        advance = round(font.getlength(ch))
        mask = font.getmask(ch, mode="L")
        w, h = mask.size
        if cp == 0x20 or w == 0 or h == 0:
            glyphs.append((cp, 0, 0, advance, 0, 0, b""))
            continue
        bitmap = bytes(mask)
        if len(bitmap) != w * h:
            raise RuntimeError(f"unexpected bitmap size for U+{cp:04X}: {len(bitmap)} != {w}x{h}")
        bbox = font.getbbox(ch)
        left = bbox[0]
        top = font_ascent - bbox[1]
        if not -128 <= left <= 127:
            left = max(-128, min(127, left))
        glyphs.append((cp, h, w, advance, top, left, bitmap))
    ascent = max(g[4] for g in glyphs)
    descent = max(g[1] - g[4] for g in glyphs)
    return glyphs, ascent, descent, font_ascent, font_descent


def pack_vlw(glyphs, ascent: int, descent: int, size: int) -> bytes:
    y_advance = ascent + descent
    out = bytearray()
    out += struct.pack(">6I", len(glyphs), 1, y_advance, 0, ascent, descent)
    for cp, h, w, advance, top, left, _bitmap in glyphs:
        out += struct.pack(
            ">7I", cp, h, w, advance, top & 0xFFFFFFFF, left & 0xFFFFFFFF, 0
        )
    for _cp, _h, _w, _adv, _top, _left, bitmap in glyphs:
        out += bitmap
    return bytes(out)


def main() -> None:
    root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--font-dir", default="/usr/share/fonts/noto")
    parser.add_argument("--out", default=str(root / "firmware" / "fonts"))
    args = parser.parse_args()

    font_dir = Path(args.font_dir)
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    charset_cache: dict[Path, list[int]] = {}
    for name, filename, size in FONTS:
        path = font_dir / filename
        if path not in charset_cache:
            charset_cache[path] = build_charset(path)
        glyphs, ascent, descent, fa, fd = rasterize(path, size, charset_cache[path])
        data = pack_vlw(glyphs, ascent, descent, size)
        target = out_dir / f"{name}.vlw"
        target.write_bytes(data)
        probe = ImageFont.truetype(str(path), size)
        sample = probe.getlength("Привет, мир! 123")
        print(
            f"{target.name}: {len(glyphs)} glyphs, {len(data)} bytes, "
            f"ascent={ascent} descent={descent} (font {fa}/{fd}), "
            f"'Привет, мир! 123'={sample:.1f}px"
        )


if __name__ == "__main__":
    main()
