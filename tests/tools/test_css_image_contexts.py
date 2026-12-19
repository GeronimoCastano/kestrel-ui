"""Image contexts: bordered/absolute backgrounds, container sizing, positioned images."""

import importlib.util
import re
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_image_contexts_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


def solid_png(width: int, height: int, rgba: tuple[int, int, int, int]) -> bytes:
    """A complete RGBA PNG, so the converter's decode check accepts it."""

    def chunk(kind: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(kind + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", crc)

    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    row = b"\x00" + bytes(rgba) * width
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(row * height)) + chunk(b"IEND", b""))


PNG = solid_png(8, 4, (200, 30, 30, 255))


class ImageContexts(unittest.TestCase):
    def convert(self, html: str, css: str, extra_assets: dict[str, str] | None = None):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        (source / "pic.png").write_bytes(PNG)
        if extra_assets:
            for name, body in extra_assets.items():
                (source / name).write_text(body, encoding="utf-8")
        web.Converter(source, out, 300, 300).convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    def node_line(self, code: str, key: str) -> str:
        match = re.search(rf"(?:box|image)\(key = \"{re.escape(key)}\".*?\)(?:,|\])", code)
        self.assertIsNotNone(match, code)
        return match.group(0)

    def test_bordered_empty_background_keeps_fill_border_and_image(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:120px;height:60px;border:8px solid #111827;"
            "background-color:#e2e8f0;background-image:url(pic.png);"
            "background-repeat:no-repeat;background-size:40px 20px}",
        )
        box = self.node_line(code, "div-2")
        for fragment in ("fillColor = 0xE2E8F0FF", "borderWidth = 8.0",
                         "borderColor = 0x111827FF", "clip = true", "position = 3"):
            self.assertIn(fragment, box)
        child = self.node_line(code, "div-2-bg")
        self.assertIn("width = 40.0", child)
        self.assertIn("height = 20.0", child)
        self.assertIn("fit = 2", child)
        self.assertIn("Unsupported: 0", report)

    def test_absolute_empty_background_keeps_insets(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{position:absolute;left:24px;top:36px;width:100px;height:50px;"
            "background-image:url(pic.png);background-repeat:no-repeat;"
            "background-size:40px 20px}",
        )
        box = self.node_line(code, "div-2")
        self.assertIn("position = 1", box)
        self.assertIn("left = 24.0", box)
        self.assertIn("top = 36.0", box)
        self.assertNotIn("position = 3", box)
        child = self.node_line(code, "div-2-bg")
        self.assertIn("width = 40.0", child)
        self.assertIn("height = 20.0", child)
        self.assertIn("Unsupported: 0", report)

    def test_absolute_zero_inset_is_emitted(self):
        code, _ = self.convert(
            '<body><div class="box"></div></body>',
            ".box{position:absolute;left:0;top:0;width:40px;height:20px;"
            "background-image:url(pic.png);background-repeat:no-repeat}",
        )
        box = self.node_line(code, "div-2")
        self.assertIn("left = 0.01", box)
        self.assertIn("top = 0.01", box)

    def test_container_background_uses_explicit_size(self):
        code, report = self.convert(
            '<body><div class="wrap"><div class="kid"></div></div></body>',
            ".wrap{position:absolute;left:16px;top:20px;width:160px;height:70px;"
            "padding:8px;border:4px solid #111827;background-color:#e2e8f0;"
            "background-image:url(pic.png);background-repeat:no-repeat;"
            "background-size:80px 40px;background-position:10px 6px}"
            ".kid{width:40px;height:30px;background:#f59e0b}",
        )
        column = re.search(r'column\(.*?key = "div-2"\)', code, re.DOTALL)
        self.assertIsNotNone(column, code)
        wrapper = self.node_line(code, "div-2-bg-layer")
        self.assertIn("position = 1", wrapper)
        self.assertIn("width = 176.0", wrapper)
        self.assertIn("height = 86.0", wrapper)
        child = self.node_line(code, "div-2-bg")
        for fragment in ("width = 80.0", "height = 40.0", "fit = 2",
                         "left = 2.0", "top = -2.0"):
            self.assertIn(fragment, child)
        self.assertNotIn("fit = 1", child)
        self.assertIn("Unsupported: 0", report)

    def test_container_background_without_explicit_size_stays_intrinsic(self):
        code, _ = self.convert(
            '<body><div class="wrap"><div class="kid"></div></div></body>',
            ".wrap{position:absolute;left:16px;top:20px;width:120px;height:60px;"
            "border:4px solid #111827;background-image:url(pic.png);"
            "background-repeat:no-repeat}"
            ".kid{width:20px;height:20px;background:#f59e0b}",
        )
        child = self.node_line(code, "div-2-bg")
        self.assertIn("width = 120.0", child)
        self.assertIn("height = 60.0", child)
        self.assertIn("fit = 3", child)

    def test_absolute_image_participates_in_positioned_layout(self):
        code, report = self.convert(
            '<body><img class="shot" src="pic.png" alt=""></body>',
            ".shot{position:absolute;left:64px;top:48px;width:40px;height:30px;"
            "object-fit:cover}",
        )
        wrapper = self.node_line(code, "img-2")
        self.assertIn("position = 1", wrapper)
        self.assertIn("left = 64.0", wrapper)
        self.assertIn("top = 48.0", wrapper)
        child = self.node_line(code, "img-2-image")
        self.assertIn("width = 40.0", child)
        self.assertIn("height = 30.0", child)
        self.assertIn("Unsupported: 0", report)

    def test_in_flow_image_has_no_position_wrapper(self):
        code, _ = self.convert(
            '<body><img class="shot" src="pic.png" alt=""></body>',
            ".shot{width:40px;height:30px}",
        )
        self.assertIn('image(key = "img-2"', code)
        self.assertNotIn('box(key = "img-2"', code)

    def test_bordered_empty_without_image_keeps_border(self):
        code, _ = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:60px;height:34px;border:6px solid #111827;"
            "background-color:#e2e8f0}",
        )
        box = self.node_line(code, "div-2")
        self.assertIn("borderWidth = 6.0", box)
        self.assertIn("borderColor = 0x111827FF", box)
        self.assertNotIn("children =", box)


if __name__ == "__main__":
    unittest.main()
