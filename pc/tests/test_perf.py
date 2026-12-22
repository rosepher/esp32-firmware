import io
import statistics
import sys
import time
import unittest

from PIL import Image, ImageDraw

from support import PC_DIR

sys.path.insert(0, str(PC_DIR))
import musicd  # noqa: E402


def png(image: Image.Image) -> bytes:
    buf = io.BytesIO()
    image.save(buf, "PNG")
    return buf.getvalue()


class CoverEncodeTest(unittest.TestCase):
    SIZE = 96
    BG = (11, 13, 18)

    def test_cover_pixels_fit_and_rounded_corners(self):
        img = Image.new("RGB", (160, 100), (255, 0, 0))
        ImageDraw.Draw(img).rectangle((80, 0, 159, 99), fill=(0, 0, 255))
        out = musicd.encode_cover(png(img), self.SIZE, self.BG)

        self.assertEqual(len(out), self.SIZE * self.SIZE * 2)
        # Center crop keeps the red/blue border between halves.
        left = (48 * self.SIZE + 20) * 2
        right = (48 * self.SIZE + 76) * 2
        self.assertEqual(out[left : left + 2], b"\x00\xf8")
        self.assertEqual(out[right : right + 2], b"\x1f\x00")
        # Corner is fully background, antialiased corner edge is a blend.
        self.assertEqual(out[0:2], b"\x62\x08")
        edge = (4 * self.SIZE + 0) * 2
        self.assertNotIn(out[edge : edge + 2], (b"\x00\xf8", b"\x62\x08"))

    def test_cover_encoding_is_fast(self):
        img = Image.new("RGB", (160, 100))
        draw = ImageDraw.Draw(img)
        for y in range(100):
            draw.line([(0, y), (159, y)], fill=(y * 2 % 256, y * 3 % 256, y * 5 % 256))
        raw = png(img)

        for _ in range(3):
            musicd.encode_cover(raw, self.SIZE, self.BG)
        timings = []
        for _ in range(15):
            start = time.perf_counter()
            musicd.encode_cover(raw, self.SIZE, self.BG)
            timings.append(time.perf_counter() - start)

        median_ms = statistics.median(timings) * 1000
        self.assertLess(median_ms, 1.5, f"encode_cover median {median_ms:.2f} ms")


if __name__ == "__main__":
    unittest.main()
