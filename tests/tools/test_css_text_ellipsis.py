"""CSS text-overflow: ellipsis on single-line clipped text."""
import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_text_ellipsis_tests_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)

LONG = "The quick brown fox jumps over the lazy dog near the river bank at dawn."


class TextEllipsisTests(unittest.TestCase):
    def convert(self, html, css, source=None):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        if source is not None:
            source_dir = Path(source)
        else:
            source_dir = Path(temp.name) / "source"
            source_dir.mkdir()
            (source_dir / "index.html").write_text(html, encoding="utf-8")
            (source_dir / "style.css").write_text(css, encoding="utf-8")
        out = Path(temp.name) / "out"
        converter = web.Converter(source_dir, out, 300, 140)
        converter.convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text(), converter.unsupported

    def ellipsis_issues(self, unsupported):
        return [entry for entry in unsupported if entry[2] == "text-overflow: ellipsis"]

    def test_border_box_block_reaches_text_with_content_width(self):
        code, report, unsupported = self.convert(
            f"<body><div class='line'>{LONG}</div></body>",
            ".line{box-sizing:border-box;width:220px;height:26px;padding:0 8px;"
            "white-space:nowrap;overflow:hidden;text-overflow:ellipsis}")
        self.assertIn("textOverflow = 1", code)
        self.assertIn("width = 204.0", code)
        self.assertEqual(self.ellipsis_issues(unsupported), [])
        self.assertIn("Unsupported: 0", report)

    def test_content_box_width_is_the_content_width(self):
        code, _, unsupported = self.convert(
            f"<body><div class='line'>{LONG}</div></body>",
            ".line{box-sizing:content-box;width:200px;padding:0 10px;"
            "white-space:nowrap;overflow:hidden;text-overflow:ellipsis}")
        self.assertIn("textOverflow = 1", code)
        self.assertIn("width = 200.0", code)
        self.assertEqual(self.ellipsis_issues(unsupported), [])

    def test_auto_width_block_uses_the_containing_block(self):
        code, _, unsupported = self.convert(
            f"<body><div class='line'>{LONG}</div></body>",
            ".line{padding:0 10px;"
            "white-space:nowrap;overflow:hidden;text-overflow:ellipsis}")
        self.assertIn("textOverflow = 1", code)
        self.assertIn("width = 280.0", code)
        self.assertEqual(self.ellipsis_issues(unsupported), [])

    def test_auto_width_block_subtracts_margins(self):
        code, _, unsupported = self.convert(
            f"<body><div class='line'>{LONG}</div></body>",
            ".line{margin:0 20px;padding:0 10px;"
            "white-space:nowrap;overflow:hidden;text-overflow:ellipsis}")
        self.assertIn("textOverflow = 1", code)
        self.assertIn("width = 240.0", code)
        self.assertEqual(self.ellipsis_issues(unsupported), [])

    def test_indefinite_width_reports_and_does_not_guess(self):
        code, report, unsupported = self.convert(
            f"<body><div class='row'><div class='line'>{LONG}</div></div></body>",
            ".row{display:flex}"
            ".line{white-space:nowrap;overflow:hidden;text-overflow:ellipsis}")
        self.assertNotIn("textOverflow = 1", code)
        issues = self.ellipsis_issues(unsupported)
        self.assertEqual(len(issues), 1)
        self.assertIn("indefinite containing block width", issues[0][3])
        self.assertIn("text-overflow: ellipsis", report)

    def test_wrapped_text_reports_that_only_single_line_is_supported(self):
        code, _, unsupported = self.convert(
            f"<body><div class='line'>{LONG}</div></body>",
            ".line{width:120px;white-space:normal;overflow:hidden;text-overflow:ellipsis}")
        self.assertNotIn("textOverflow = 1", code)
        issues = self.ellipsis_issues(unsupported)
        self.assertEqual(len(issues), 1)
        self.assertIn("single-line nowrap", issues[0][3])

    def test_overflow_visible_has_no_effect_and_no_report(self):
        code, _, unsupported = self.convert(
            f"<body><div class='line'>{LONG}</div></body>",
            ".line{width:120px;white-space:nowrap;overflow:visible;text-overflow:ellipsis}")
        self.assertNotIn("textOverflow", code)
        self.assertEqual(self.ellipsis_issues(unsupported), [])

    def test_clip_value_keeps_the_default(self):
        code, _, unsupported = self.convert(
            f"<body><div class='line'>{LONG}</div></body>",
            ".line{width:120px;white-space:nowrap;overflow:hidden;text-overflow:clip}")
        self.assertNotIn("textOverflow", code)
        self.assertEqual(self.ellipsis_issues(unsupported), [])

    def test_paragraph_keeps_its_explicit_width(self):
        code, _, unsupported = self.convert(
            f"<body><p>{LONG}</p></body>",
            "p{box-sizing:border-box;width:180px;padding:0 8px;margin:0;"
            "white-space:nowrap;overflow:hidden;text-overflow:ellipsis}")
        self.assertIn("textOverflow = 1", code)
        self.assertIn("width = 180.0", code)
        self.assertEqual(self.ellipsis_issues(unsupported), [])

if __name__ == "__main__":
    unittest.main()
