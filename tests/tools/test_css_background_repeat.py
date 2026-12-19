"""CSS background-image tiling on empty boxes and resolved tile geometry."""

import importlib.util
import re
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_bg_repeat_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


def png_bytes(width: int, height: int) -> bytes:
    row = b"\x00" + b"\xef\x44\x44\xff" * width
    raw = row * height

    def chunk(tag: bytes, data: bytes) -> bytes:
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


class BackgroundRepeat(unittest.TestCase):
    def convert(self, css: str, body: str = '<div class="box"></div>',
                assets: dict[str, bytes] | None = None) -> tuple[str, str]:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(f"<body>{body}</body>", encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        files = assets or {
            "pic.svg": (
                '<svg xmlns="http://www.w3.org/2000/svg" width="40" height="80">'
                '<rect width="20" height="40" fill="#ef4444"/>'
                '<rect x="20" width="20" height="40" fill="#3b82f6"/></svg>'
            ).encode("utf-8"),
        }
        for name, content in files.items():
            (source / name).write_bytes(content)
        web.Converter(source, out, 300, 300).convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    def image_args(self, code: str, key: str = "div-2-bg") -> str:
        match = re.search(rf'image\(key = "{key}", (.*?)\)(?:,|\])', code)
        self.assertIsNotNone(match, code)
        return match.group(1)

    def style(self, **values: str) -> "web.Style":
        return web.Style(values)

    # -- asset geometry -------------------------------------------------

    def test_intrinsic_size_reads_png_ihdr_and_svg_dimensions(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            (base / "a.png").write_bytes(png_bytes(7, 5))
            (base / "b.svg").write_text(
                '<svg xmlns="http://www.w3.org/2000/svg" width="24px" height="18">'
                '<rect width="24" height="18"/></svg>', encoding="utf-8")
            (base / "c.svg").write_text(
                '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">'
                '<rect width="24" height="24"/></svg>', encoding="utf-8")
            self.assertEqual(web.image_intrinsic_size(base / "a.png"), (7.0, 5.0))
            self.assertEqual(web.image_intrinsic_size(base / "b.svg"), (24.0, 18.0))
            self.assertIsNone(web.image_intrinsic_size(base / "c.svg"))

    def test_tile_size_px_percent_auto_and_keywords(self):
        intrinsic = (40.0, 80.0)
        self.assertEqual(web.background_tile_size(self.style(**{"background-size": "24px 18px"}),
                                                  120.0, 60.0, intrinsic), (24.0, 18.0))
        self.assertEqual(web.background_tile_size(self.style(**{"background-size": "25% 50%"}),
                                                  120.0, 60.0, intrinsic), (30.0, 30.0))
        self.assertEqual(web.background_tile_size(self.style(**{"background-size": "auto auto"}),
                                                  120.0, 60.0, intrinsic), (40.0, 80.0))
        self.assertEqual(web.background_tile_size(self.style(**{"background-size": "50%"}),
                                                  120.0, 60.0, intrinsic), (60.0, 120.0))
        self.assertEqual(web.background_tile_size(self.style(**{"background-size": "contain"}),
                                                  120.0, 60.0, intrinsic), (30.0, 60.0))
        self.assertEqual(web.background_tile_size(self.style(**{"background-size": "cover"}),
                                                  120.0, 60.0, intrinsic), (120.0, 240.0))
        self.assertIsNone(web.background_tile_size(
            self.style(**{"background-size": "calc(10px + 2px) 20px"}), 120.0, 60.0, intrinsic))

    def test_tile_size_from_background_shorthand(self):
        style = self.style(background="url(pic.svg) center/cover no-repeat")
        self.assertEqual(web.background_size_source(style), "cover")
        self.assertEqual(web.background_tile_size(style, 120.0, 60.0, (40.0, 80.0)),
                         (120.0, 240.0))

    def test_tiling_offsets_use_keyword_percentage_and_edges(self):
        style = self.style(**{"background-size": "25% 50%", "background-position": "50% 50%"})
        tiling, issue = web.background_tiling(style, Path("unused.svg"), 120.0, 60.0)
        self.assertIsNone(issue)
        self.assertEqual((tiling.tile_width, tiling.tile_height), (30.0, 30.0))
        self.assertEqual((tiling.offset_x, tiling.offset_y), (45.0, 15.0))

        style = self.style(**{"background-size": "40% 50%",
                              "background-position": "right 10px bottom 6px"})
        tiling, issue = web.background_tiling(style, Path("unused.svg"), 120.0, 60.0)
        self.assertIsNone(issue)
        self.assertEqual((tiling.offset_x, tiling.offset_y), (62.0, 24.0))

    def test_repeat_modes_and_two_keyword_forms(self):
        self.assertEqual(web.background_repeat_mode(self.style(**{"background-repeat": "repeat"})),
                         ("repeat", "repeat"))
        self.assertEqual(web.background_repeat_mode(self.style(**{"background-repeat": "repeat-x"})),
                         ("repeat-x", "repeat-x"))
        self.assertEqual(web.background_repeat_mode(self.style(**{"background-repeat": "repeat no-repeat"})),
                         ("repeat-x", "repeat no-repeat"))
        self.assertEqual(web.background_repeat_mode(self.style(**{"background-repeat": "no-repeat repeat"})),
                         ("repeat-y", "no-repeat repeat"))
        self.assertEqual(web.background_repeat_mode(self.style(background="url(pic.svg) repeat-y")),
                         ("repeat-y", "repeat-y"))
        self.assertEqual(web.background_repeat_mode(self.style(**{"background-repeat": "space"})),
                         ("space", "space"))
        self.assertEqual(web.background_repeat_mode(self.style(**{"background-repeat": "round"})),
                         ("round", "round"))
        self.assertEqual(web.background_repeat_mode(self.style(**{"background-repeat": "space no-repeat"})),
                         ("space no-repeat", "space no-repeat"))
        self.assertEqual(web.background_repeat_mode(self.style(**{"background-repeat": "no-repeat round"})),
                         ("no-repeat round", "no-repeat round"))
        self.assertEqual(web.background_repeat_mode(self.style(**{"background-repeat": "space round"})),
                         ("space round", "space round"))
        self.assertEqual(web.background_repeat_mode(self.style(background="url(pic.svg) round space")),
                         ("round space", "round space"))
        self.assertEqual(web.background_repeat_mode(self.style()), ("", ""))

    # -- converter output ----------------------------------------------

    def test_repeat_emits_tile_geometry_and_mode(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background-image:url(pic.svg);"
            "background-size:24px 18px;background-repeat:repeat;background-position:11px 7px}"
        )
        args = self.image_args(code)
        self.assertIn("repeat = 1", args)
        self.assertIn("tileWidth = 24.0000", args)
        self.assertIn("tileHeight = 18.0000", args)
        self.assertIn("tileOffsetX = 11.0000", args)
        self.assertIn("tileOffsetY = 7.0000", args)
        self.assertIn("width = 120.0000", args)
        self.assertIn("height = 60.0000", args)
        self.assertIn("Unsupported: 0", report)

    def test_repeat_x_and_repeat_y_emit_single_axis_modes(self):
        code, _ = self.convert(
            ".x{width:120px;height:60px;background:url(pic.svg) 4px 5px/auto auto repeat-x}"
            ".y{width:120px;height:60px;background:url(pic.svg) 4px 5px/auto auto repeat-y}",
            body='<div class="x"></div><div class="y"></div>',
        )
        self.assertIn("repeat = 2", self.image_args(code, "div-2-bg"))
        self.assertIn("repeat = 3", self.image_args(code, "div-3-bg"))

    def test_repeat_resolves_intrinsic_svg_size(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background-image:url(pic.svg);"
            "background-repeat:repeat;background-size:auto auto}"
        )
        args = self.image_args(code)
        self.assertIn("tileWidth = 40.0000", args)
        self.assertIn("tileHeight = 80.0000", args)
        self.assertIn("Unsupported: 0", report)

    def test_repeat_resolves_png_intrinsic_size(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background-image:url(pic.png);"
            "background-repeat:repeat;background-position:center}",
            assets={"pic.png": png_bytes(16, 12)},
        )
        args = self.image_args(code)
        self.assertIn("tileWidth = 16.0000", args)
        self.assertIn("tileHeight = 12.0000", args)
        self.assertIn("tileOffsetX = 52.0000", args)
        self.assertIn("tileOffsetY = 24.0000", args)
        self.assertIn("Unsupported: 0", report)

    def test_repeat_with_percentage_size(self):
        code, _ = self.convert(
            ".box{width:120px;height:60px;background-image:url(pic.svg);"
            "background-size:25% 50%;background-repeat:repeat;background-position:50% 50%}"
        )
        args = self.image_args(code)
        self.assertIn("tileWidth = 30.0000", args)
        self.assertIn("tileHeight = 30.0000", args)
        self.assertIn("tileOffsetX = 45.0000", args)
        self.assertIn("tileOffsetY = 15.0000", args)

    def test_repeat_keeps_rounded_parent_clip(self):
        code, _ = self.convert(
            ".box{width:120px;height:60px;border-radius:14px;"
            "background-image:url(pic.svg);background-size:20px 20px;background-repeat:repeat}"
        )
        wrapper = code.split('image(key = "div-2-bg"', 1)[0]
        self.assertIn("radius = 14.0", wrapper)
        self.assertIn("clip = true", wrapper)
        self.assertIn("repeat = 1", self.image_args(code))

    def test_repeat_inside_non_empty_container_uses_tile_geometry(self):
        code, _ = self.convert(
            ".box{width:120px;height:60px;background-image:url(pic.svg);"
            "background-size:20px 20px;background-repeat:repeat}",
            body='<div class="box">content</div>',
        )
        args = self.image_args(code)
        self.assertIn("repeat = 1", args)
        self.assertIn("tileWidth = 20.0000", args)

    def test_no_repeat_keeps_existing_intrinsic_image_path(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background-image:url(pic.svg);"
            "background-repeat:no-repeat;background-position:center}"
        )
        args = self.image_args(code)
        self.assertIn("fit = 3", args)
        self.assertNotIn("repeat = ", args)
        self.assertIn("Unsupported: 0", report)

    # -- truthful unsupported handling ---------------------------------

    def test_space_and_round_emit_new_modes(self):
        for mode, code_value in (("space", 4), ("round", 5)):
            with self.subTest(mode=mode):
                code, report = self.convert(
                    f".box{{width:120px;height:60px;background-image:url(pic.svg);"
                    f"background-size:20px 20px;background-repeat:{mode}}}"
                )
                args = self.image_args(code)
                self.assertIn(f"repeat = {code_value}", args)
                self.assertIn("tileWidth = 20.0000", args)
                self.assertIn("tileHeight = 20.0000", args)
                self.assertIn("Unsupported: 0", report)

    def test_unresolvable_repeat_size_reports_and_does_not_draw_cover(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background-image:url(pic.svg);"
            "background-size:calc(10px + 2px) 20px;background-repeat:repeat}"
        )
        args = self.image_args(code)
        self.assertIn("background-repeat: repeat", report)
        self.assertIn("single no-repeat tile", report)
        self.assertNotIn("repeat = ", args)
        self.assertIn("fit = 3", args)

    def test_unknown_asset_format_with_auto_size_reports(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background-image:url(pic.webp);"
            "background-repeat:repeat;background-size:auto auto}",
            assets={"pic.webp": b"not a decodable image"},
        )
        self.assertIn("background-repeat: repeat", report)
        self.assertIn("single no-repeat tile", report)
        self.assertNotIn("repeat = ", code)

    def test_space_falls_back_when_tile_cannot_be_resolved(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background-image:url(pic.svg);"
            "background-repeat:space;background-size:calc(10px + 2px) 20px}"
        )
        self.assertIn("background-repeat: space", report)
        self.assertIn("no-repeat", report)
        self.assertNotIn("repeat = ", code)


if __name__ == "__main__":
    unittest.main()
