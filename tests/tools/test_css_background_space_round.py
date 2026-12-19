"""Exact CSS background-repeat space and round mapping and emission.

Chromium places space tiles flush at both edges with equal gaps and a
single tile positioned like no-repeat, and scales round tiles to the nearest
whole count so they fill the positioning area. The converter must preserve
that geometry through the shared IMAGE_REPEAT/TILE_* properties.
"""

import importlib.util
import re
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_bg_space_round_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


class BackgroundSpaceRound(unittest.TestCase):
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

    # -- mode table -----------------------------------------------------

    def test_every_axis_pair_has_a_distinct_mode(self):
        pairs = {
            ("repeat", "repeat"): "repeat",
            ("repeat", "no-repeat"): "repeat-x",
            ("no-repeat", "repeat"): "repeat-y",
            ("no-repeat", "no-repeat"): "no-repeat",
            ("space", "space"): "space",
            ("round", "round"): "round",
            ("space", "no-repeat"): "space no-repeat",
            ("no-repeat", "space"): "no-repeat space",
            ("round", "no-repeat"): "round no-repeat",
            ("no-repeat", "round"): "no-repeat round",
            ("space", "round"): "space round",
            ("round", "space"): "round space",
            ("space", "repeat"): "space repeat",
            ("repeat", "space"): "repeat space",
            ("round", "repeat"): "round repeat",
            ("repeat", "round"): "repeat round",
        }
        for pair, expected in pairs.items():
            with self.subTest(pair=pair):
                mode, text = web.background_repeat_mode(
                    self.style(**{"background-repeat": " ".join(pair)}))
                self.assertEqual(mode, expected)
                self.assertEqual(text, " ".join(pair))
        self.assertEqual(len(set(web.REPEAT_CODE.values())), 16)
        self.assertEqual(web.REPEAT_CODE["no-repeat"], 0)
        self.assertEqual(web.REPEAT_CODE["repeat"], 1)
        self.assertEqual(web.REPEAT_CODE["repeat-x"], 2)
        self.assertEqual(web.REPEAT_CODE["repeat-y"], 3)
        self.assertEqual(web.REPEAT_CODE["space"], 4)
        self.assertEqual(web.REPEAT_CODE["round"], 5)

    def test_repeat_x_and_repeat_y_stay_legacy_codes(self):
        self.assertEqual(web.background_repeat_mode(
            self.style(**{"background-repeat": "repeat no-repeat"})), ("repeat-x", "repeat no-repeat"))
        self.assertEqual(web.background_repeat_mode(
            self.style(**{"background-repeat": "no-repeat repeat"})), ("repeat-y", "no-repeat repeat"))
        self.assertEqual(web.REPEAT_CODE["repeat-x"], 2)
        self.assertEqual(web.REPEAT_CODE["repeat-y"], 3)

    def test_invalid_three_token_value_is_unsupported(self):
        self.assertEqual(web.background_repeat_mode(
            self.style(**{"background-repeat": "space round repeat"})),
            ("unsupported", "space round repeat"))

    # -- converter output ----------------------------------------------

    def test_space_and_round_emit_modes_and_tile_geometry(self):
        for mode, code in (("space", 4), ("round", 5)):
            with self.subTest(mode=mode):
                code_text, report = self.convert(
                    f".box{{width:120px;height:60px;background-image:url(pic.svg);"
                    f"background-size:20px 30px;background-repeat:{mode};"
                    "background-position:7px 5px}"
                )
                args = self.image_args(code_text)
                self.assertIn(f"repeat = {code}", args)
                self.assertIn("tileWidth = 20.0000", args)
                self.assertIn("tileHeight = 30.0000", args)
                self.assertIn("tileOffsetX = 7.0000", args)
                self.assertIn("tileOffsetY = 5.0000", args)
                self.assertIn("width = 120.0000", args)
                self.assertIn("height = 60.0000", args)
                self.assertIn("Unsupported: 0", report)

    def test_mixed_axis_modes_emit_the_pair_code(self):
        cases = {
            "space no-repeat": 6,
            "no-repeat space": 7,
            "round no-repeat": 8,
            "no-repeat round": 9,
            "space round": 10,
            "round space": 11,
            "space repeat": 12,
            "repeat space": 13,
            "round repeat": 14,
            "repeat round": 15,
        }
        body = "".join(f'<div class="c{index}"></div>' for index in range(len(cases)))
        css = "".join(
            f".c{index}{{width:120px;height:60px;background-image:url(pic.svg);"
            f"background-size:20px 20px;background-repeat:{value}}}"
            for index, value in enumerate(cases)
        )
        code, report = self.convert(css, body=body)
        for index, value in enumerate(cases):
            with self.subTest(value=value):
                args = self.image_args(code, f"div-{index + 2}-bg")
                self.assertIn(f"repeat = {cases[value]}", args)
        self.assertIn("Unsupported: 0", report)

    def test_space_and_round_shorthand_and_percentage_size(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background:url(pic.svg) 50% 50%/25% 50% space}"
        )
        args = self.image_args(code)
        self.assertIn("repeat = 4", args)
        self.assertIn("tileWidth = 30.0000", args)
        self.assertIn("tileHeight = 30.0000", args)
        self.assertIn("tileOffsetX = 45.0000", args)
        self.assertIn("tileOffsetY = 15.0000", args)
        self.assertIn("Unsupported: 0", report)

    def test_space_keeps_rounded_parent_clip(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;border-radius:16px;"
            "background-image:url(pic.svg);background-size:20px 20px;"
            "background-repeat:round}"
        )
        wrapper = code.split('image(key = "div-2-bg"', 1)[0]
        self.assertIn("radius = 16.0", wrapper)
        self.assertIn("clip = true", wrapper)
        self.assertIn("repeat = 5", self.image_args(code))
        self.assertIn("Unsupported: 0", report)

    def test_unresolvable_size_falls_back_to_no_repeat(self):
        for mode in ("space", "round"):
            with self.subTest(mode=mode):
                code, report = self.convert(
                    f".box{{width:120px;height:60px;background-image:url(pic.svg);"
                    f"background-size:calc(10px + 2px) 20px;background-repeat:{mode}}}"
                )
                self.assertIn(f"background-repeat: {mode}", report)
                self.assertIn("single no-repeat tile", report)
                self.assertNotIn("repeat = ", code)


if __name__ == "__main__":
    unittest.main()
