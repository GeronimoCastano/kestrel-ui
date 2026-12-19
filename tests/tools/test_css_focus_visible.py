"""CSS focus styles: ':focus' applies to every focus, ':focus-visible' to keyboard focus and text fields.
The two are emitted under separate names, so the engine can tell them apart."""

import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_focus_visible_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


class FocusVisible(unittest.TestCase):
    def convert(self, html: str, css: str):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(source, out, 300, 300).convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    def test_focus_and_focus_visible_declarations_use_their_own_names(self):
        code, _ = self.convert(
            '<body><button class="go">Go</button></body>',
            ".go{width:40px;height:20px}"
            ".go:focus{background:#f00}"
            ".go:focus-visible{background:#00f}")
        self.assertIn("focusFillColor = 0xFF0000FF", code)
        self.assertIn("focusVisibleFillColor = 0x0000FFFF", code)

    def test_focus_visible_alone_leaves_plain_focus_unset(self):
        code, _ = self.convert(
            '<body><button class="go">Go</button></body>',
            ".go{width:40px;height:20px}"
            ".go:focus-visible{background:#00f}")
        self.assertIn("focusVisibleFillColor = 0x0000FFFF", code)
        self.assertNotIn("focusFillColor", code)

    def test_plain_focus_does_not_reach_the_visible_names(self):
        code, _ = self.convert(
            '<body><button class="go">Go</button></body>',
            ".go{width:40px;height:20px}"
            ".go:focus{background:#f00}")
        self.assertIn("focusFillColor = 0xFF0000FF", code)
        self.assertNotIn("focusVisible", code)

    def test_focus_within_is_reported_and_not_applied(self):
        code, report = self.convert(
            '<body><div class="box"><button class="go">Go</button></div></body>',
            ".box{width:80px;height:40px}"
            ".box:focus-within{background:#f00}")
        self.assertNotIn("focusFillColor", code)
        self.assertIn("focus-within", report)


if __name__ == "__main__":
    unittest.main()
