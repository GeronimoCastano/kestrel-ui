"""Empty grid items with an auto size stretch to their grid area."""
import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_grid_stretch_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)

FILL = "0xE11D48FF"


class GridStretchTests(unittest.TestCase):
    def convert(self, css):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(
            '<body><div class="grid"><span class="cell"></span></div></body>', encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(source, out, 400, 400).convert()
        return (out / "app.kes").read_text(encoding="utf-8")

    @staticmethod
    def filled_line(code):
        """Return the generated line that paints the test cell, or an empty string."""
        return next((line for line in code.splitlines() if FILL in line), "")

    GRID = ("body{margin:0}.grid{display:grid;grid-template-columns:100px;"
            "grid-template-rows:40px}")

    def test_auto_item_fills_its_grid_area(self):
        code = self.convert(self.GRID + ".cell{background:#e11d48;border-radius:4px}")
        line = self.filled_line(code)
        self.assertIn("width = 100.0", line)
        self.assertIn("height = 40.0", line)

    def test_justify_self_start_keeps_item_unsized(self):
        code = self.convert(self.GRID + ".cell{justify-self:start;background:#e11d48}")
        self.assertEqual(self.filled_line(code), "")

    def test_align_self_center_keeps_item_unsized(self):
        code = self.convert(self.GRID + ".cell{align-self:center;background:#e11d48}")
        self.assertEqual(self.filled_line(code), "")

    def test_explicit_size_wins_over_stretch(self):
        code = self.convert(self.GRID + ".cell{width:30px;height:20px;background:#e11d48}")
        line = self.filled_line(code)
        self.assertIn("width = 30.0", line)
        self.assertIn("height = 20.0", line)
        self.assertNotIn("width = 100.0", line)


if __name__ == "__main__":
    unittest.main()
