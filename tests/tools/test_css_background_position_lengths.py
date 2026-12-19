"""Background-position lengths and edge offsets on explicitly sized empty boxes."""

import importlib.util
import re
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_bgpos_subject", Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py"
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


class BackgroundPositionLengths(unittest.TestCase):
    def convert(self, css: str) -> tuple[str, str]:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text('<body><div class="box"></div></body>', encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        (source / "pic.svg").write_text(
            '<svg xmlns="http://www.w3.org/2000/svg" width="40" height="80">'
            '<rect width="40" height="40" fill="#ef4444"/>'
            '<rect y="40" width="40" height="40" fill="#3b82f6"/></svg>',
            encoding="utf-8",
        )
        web.Converter(source, out, 300, 300).convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    def image_args(self, code: str) -> str:
        match = re.search(r'image\(key = "div-2-bg", (.*?)\)\]', code)
        self.assertIsNotNone(match, code)
        return match.group(1)

    def test_two_value_pixels_offset_from_left_and_top(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background:url(pic.svg) 12px 8px/40% 50% no-repeat}"
        )
        args = self.image_args(code)
        self.assertIn("left = 12.0", args)
        self.assertIn("top = 8.0", args)
        self.assertIn("width = 48.0", args)
        self.assertIn("height = 30.0", args)
        self.assertIn("Unsupported: 0", report)

    def test_four_value_right_and_bottom_edge_offsets(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;"
            "background:url(pic.svg) right 10px bottom 6px/40% 50% no-repeat}"
        )
        args = self.image_args(code)
        self.assertIn("left = 62.0", args)
        self.assertIn("top = 24.0", args)
        self.assertIn("width = 48.0", args)
        self.assertIn("height = 30.0", args)
        self.assertIn("Unsupported: 0", report)

    def test_calc_offsets_use_absolute_pixels_and_free_space(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;"
            "background:url(pic.svg) calc(10px + 2px) calc(50% - 10px)/40% 50% no-repeat}"
        )
        args = self.image_args(code)
        self.assertIn("left = 12.0", args)
        self.assertIn("top = 5.0", args)
        self.assertIn("Unsupported: 0", report)

    def test_center_keyword_and_percentages_keep_free_space_semantics(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background:url(pic.svg) center/40% 50% no-repeat}"
        )
        args = self.image_args(code)
        self.assertIn("left = 36.0", args)
        self.assertIn("top = 15.0", args)
        self.assertIn("Unsupported: 0", report)

        code, report = self.convert(
            ".box{width:120px;height:60px;background:url(pic.svg) 25% 75%/40% 50% no-repeat}"
        )
        args = self.image_args(code)
        self.assertIn("left = 18.0", args)
        self.assertIn("top = 22.5", args)
        self.assertIn("Unsupported: 0", report)

    def test_absolute_offset_with_unknown_image_size_is_reported(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;background:url(pic.svg) 12px 8px/cover no-repeat}"
        )
        self.assertIn("absolute background offset needs an explicit background-size and no-repeat",
                      report)
        self.assertIn("objectPositionX = 0.0000", code)

    def test_four_value_left_or_top_anchors_are_reported(self):
        code, report = self.convert(
            ".box{width:120px;height:60px;"
            "background:url(pic.svg) left 10px top 20px/40% 50% no-repeat}"
        )
        self.assertIn("four-value position supports right and bottom edge anchors only", report)
        args = self.image_args(code)
        self.assertIn("left = 0.0", args)
        self.assertIn("top = 0.0", args)


if __name__ == "__main__":
    unittest.main()
