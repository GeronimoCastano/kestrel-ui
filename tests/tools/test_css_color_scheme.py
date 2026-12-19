"""Color-scheme selection for @media (prefers-color-scheme) rules."""
import importlib.util
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "web2kui_color_scheme_subject", ROOT / "tools/web2kui/web2kui.py"
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


class ColorSchemeMedia(unittest.TestCase):
    def convert(self, css, color_scheme="light", width=800,
                html="<body><div class='panel'><span class='label'>Panel</span></div></body>"):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        converter = web.Converter(source, out, width, 400, color_scheme=color_scheme)
        converter.convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    def test_default_scheme_is_light_and_dark_rules_are_skipped(self):
        css = (".panel{background:#f4f4f4;color:#111111}"
               "@media (prefers-color-scheme: dark){.panel{background:#101418;color:#eeeeee}}")
        code, report = self.convert(css)
        self.assertIn("fillColor = 0xF4F4F4FF", code)
        self.assertIn("textColor = 0x111111FF", code)
        self.assertNotIn("0x101418FF", code)
        self.assertNotIn("0xEEEEEEFF", code)
        self.assertIn("Unsupported: 0", report)

        explicit, _ = self.convert(css, color_scheme="light")
        self.assertEqual(code, explicit)

    def test_dark_scheme_selects_dark_rules_and_skips_light_rules(self):
        css = (".panel{background:#f4f4f4;color:#111111}"
               "@media (prefers-color-scheme: light){.panel{background:#ffffff;color:#222222}}"
               "@media (prefers-color-scheme: dark){.panel{background:#101418;color:#eeeeee}}")
        light, _ = self.convert(css)
        self.assertIn("fillColor = 0xFFFFFFFF", light)
        self.assertIn("textColor = 0x222222FF", light)
        self.assertNotIn("0x101418FF", light)

        dark, report = self.convert(css, color_scheme="dark")
        self.assertIn("fillColor = 0x101418FF", dark)
        self.assertIn("textColor = 0xEEEEEEFF", dark)
        self.assertNotIn("0x222222FF", dark)
        self.assertIn("Unsupported: 0", report)

    def test_combined_width_conditions_still_select_by_viewport(self):
        css = (".min{background:#010203}.max{background:#040506}.range{background:#070809}"
               "@media (prefers-color-scheme: dark) and (min-width:600px)"
               "{.min{background:#112233}}"
               "@media (prefers-color-scheme: dark) and (max-width:600px)"
               "{.max{background:#445566}}"
               "@media (prefers-color-scheme: dark) and (400px <= width <= 700px)"
               "{.range{background:#778899}}")
        html = "<body><div class='min'></div><div class='max'></div><div class='range'></div></body>"
        narrow, _ = self.convert(css, color_scheme="dark", width=500, html=html)
        self.assertIn("0x010203FF", narrow)
        self.assertIn("0x445566FF", narrow)
        self.assertIn("0x778899FF", narrow)
        self.assertNotIn("0x112233FF", narrow)

        desktop, _ = self.convert(css, color_scheme="dark", width=700, html=html)
        self.assertIn("0x112233FF", desktop)
        self.assertIn("0x040506FF", desktop)
        self.assertIn("0x778899FF", desktop)
        self.assertNotIn("0x445566FF", desktop)

        wide, _ = self.convert(css, color_scheme="dark", width=800, html=html)
        self.assertIn("0x112233FF", wide)
        self.assertIn("0x040506FF", wide)
        self.assertIn("0x070809FF", wide)
        self.assertNotIn("0x778899FF", wide)

    def test_combined_width_condition_respects_light_selection(self):
        css = (".panel{background:#f4f4f4}"
               "@media (prefers-color-scheme: dark) and (min-width:600px)"
               "{.panel{background:#101418}}")
        code, _ = self.convert(css, width=800)
        self.assertIn("fillColor = 0xF4F4F4FF", code)
        self.assertNotIn("0x101418FF", code)

    def test_variables_inside_matching_and_nonmatching_blocks(self):
        css = (":root{--ink:#123456}"
               ".label{color:var(--ink)}"
               ".panel{background:#f4f4f4}"
               "@media (prefers-color-scheme: dark){"
               ":root{--ink:#ddeeff}.panel{background:#101418}}"
               "@media (prefers-color-scheme: light){"
               ":root{--ink:#abcdef}.panel{background:#ffffff}}")
        light, _ = self.convert(css)
        self.assertIn("textSpan(0, 5, color = 0xABCDEFFF)", light)
        self.assertIn("fillColor = 0xFFFFFFFF", light)
        self.assertNotIn("0xDDEEFFFF", light)
        self.assertNotIn("0x101418FF", light)

        dark, _ = self.convert(css, color_scheme="dark")
        self.assertIn("textSpan(0, 5, color = 0xDDEEFFFF)", dark)
        self.assertIn("fillColor = 0x101418FF", dark)
        self.assertNotIn("0xABCDEFFF", dark)
        self.assertNotIn("0xFFFFFFFF", dark)

    def test_invalid_scheme_is_rejected(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        source.mkdir()
        (source / "index.html").write_text("<body></body>", encoding="utf-8")
        with self.assertRaises(ValueError):
            web.Converter(source, Path(temp.name) / "out", 100, 100, color_scheme="auto")

    def test_cli_color_scheme_option(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        source.mkdir()
        (source / "index.html").write_text("<body><div class='panel'>Panel</div></body>",
                                           encoding="utf-8")
        (source / "style.css").write_text(
            ".panel{background:#f4f4f4}"
            "@media (prefers-color-scheme: dark){.panel{background:#101418}}",
            encoding="utf-8")
        out = Path(temp.name) / "out"
        result = subprocess.run(
            [sys.executable, str(ROOT / "tools/web2kui/web2kui.py"), str(source),
             "-o", str(out), "--color-scheme", "dark"],
            cwd=ROOT, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertEqual(result.returncode, 0, result.stdout)
        code = (out / "app.kes").read_text(encoding="utf-8")
        self.assertIn("fillColor = 0x101418FF", code)


if __name__ == "__main__":
    unittest.main()
