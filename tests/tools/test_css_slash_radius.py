"""CSS border-radius slash syntax for empty solid and simple gradient boxes."""
import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_slash_radius_tests_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


class SlashRadiusTests(unittest.TestCase):
    def convert(self, html, css):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        converter = web.Converter(source, out, 800, 600)
        converter.convert()
        return (out / "app.kes").read_text(), converter.unsupported

    def radius_issues(self, unsupported):
        return [entry for entry in unsupported if entry[2].startswith("border-radius:")]

    def test_solid_slash_percent_uses_width_and_height(self):
        code, unsupported = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:80px;height:40px;background:#22c55e;border-radius:20% / 30%}")
        self.assertIn("radiusPercentX = 0.2000", code)
        self.assertIn("radiusPercentY = 0.3000", code)
        self.assertNotIn("radius = ", code)
        self.assertEqual(self.radius_issues(unsupported), [])

    def test_gradient_slash_percent_uses_width_and_height(self):
        code, unsupported = self.convert(
            "<body><div class='g'></div></body>",
            ".g{width:80px;height:40px;"
            "background:linear-gradient(90deg,#22c55e,#0ea5e9);border-radius:20% / 30%}")
        self.assertIn("gradientMode = 1", code)
        self.assertIn("radiusPercentX = 0.2000", code)
        self.assertIn("radiusPercentY = 0.3000", code)
        self.assertNotIn("radius = ", code)
        self.assertEqual(self.radius_issues(unsupported), [])

    def test_uniform_slash_lists_collapse_to_one_pair(self):
        code, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:80px;height:40px;background:#22c55e;"
            "border-radius:15% 15% 15% 15% / 25% 25% 25% 25%}")
        self.assertIn("radiusPercentX = 0.1500", code)
        self.assertIn("radiusPercentY = 0.2500", code)

    def test_uniform_slash_on_a_square_keeps_the_ellipse(self):
        code, unsupported = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:80px;height:80px;background:#22c55e;border-radius:20% / 30%}")
        self.assertIn("radiusPercentX = 0.2000", code)
        self.assertIn("radiusPercentY = 0.3000", code)
        self.assertEqual(self.radius_issues(unsupported), [])

    def test_nonuniform_horizontal_slash_reports_and_keeps_scalar_fallback(self):
        code, unsupported = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:120px;height:60px;background:#22c55e;"
            "border-radius:15% 10% / 25% 5%}")
        self.assertNotIn("radiusPercent", code)
        self.assertIn("radius = 15.0", code)
        self.assertIn("radiusTL = 15.0", code)
        self.assertIn("radiusTR = 3.0", code)
        issues = self.radius_issues(unsupported)
        self.assertEqual(len(issues), 1)
        self.assertEqual(issues[0][2], "border-radius: 15% 10% / 25% 5%")
        self.assertIn("uniform", issues[0][3])

    def test_nonuniform_vertical_slash_reports_and_keeps_scalar_fallback(self):
        code, unsupported = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:120px;height:60px;background:#22c55e;border-radius:20% / 25% 5%}")
        self.assertNotIn("radiusPercent", code)
        self.assertIn("radius = 15.0", code)
        issues = self.radius_issues(unsupported)
        self.assertEqual(len(issues), 1)
        self.assertIn("uniform", issues[0][3])

    def test_absolute_slash_reports_and_keeps_scalar_fallback(self):
        code, unsupported = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:120px;height:60px;background:#22c55e;border-radius:10px / 20px}")
        self.assertNotIn("radiusPercent", code)
        self.assertNotIn("radius = ", code)
        issues = self.radius_issues(unsupported)
        self.assertEqual(len(issues), 1)
        self.assertEqual(issues[0][2], "border-radius: 10px / 20px")
        self.assertIn("percentage", issues[0][3])

    def test_absolute_slash_on_gradient_reports_and_keeps_prior_fallback(self):
        code, unsupported = self.convert(
            "<body><div class='g'></div></body>",
            ".g{width:120px;height:60px;"
            "background:linear-gradient(90deg,#22c55e,#0ea5e9);border-radius:10px / 20px}")
        self.assertNotIn("radiusPercent", code)
        self.assertNotIn("radius = ", code)
        self.assertEqual(len(self.radius_issues(unsupported)), 1)

    def test_non_slash_percentage_radius_resolves_against_the_box(self):
        code, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:80px;height:40px;background:#22c55e;border-radius:50%}")
        self.assertIn("radiusPercentX = 0.5000", code)
        self.assertIn("radiusPercentY = 0.5000", code)
        # A square keeps the percentage, so a hover that resizes it keeps its circle.
        square, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:40px;background:#22c55e;border-radius:50%}")
        self.assertIn("radiusPercentX = 0.5000", square)
        self.assertNotIn("radius = ", square)
        # A non-square gradient needs elliptical corners; a scalar radius draws circles.
        gradient, _ = self.convert(
            "<body><div class='g'></div></body>",
            ".g{width:80px;height:40px;"
            "background:linear-gradient(90deg,#22c55e,#0ea5e9);border-radius:50%}")
        self.assertIn("radiusPercentX = 0.5000", gradient)
        self.assertNotIn("radius = ", gradient)

    def test_percentage_radius_on_a_resizing_radial_gradient_follows_the_hover_size(self):
        code, _ = self.convert(
            "<body><div class='d'></div></body>",
            ".d{width:22px;height:22px;background:radial-gradient(circle at 35% 35%,#fbbf24,#b45309);"
            "border-radius:50%;outline:0 solid currentColor}"
            ".d:hover{width:30px;height:30px}")
        self.assertIn("radiusPercentX = 0.5000", code)
        self.assertNotIn("radius = ", code)
        self.assertIn("hoverWidth = 30.0", code)

    def test_conic_gradient_keeps_its_scalar_radius(self):
        code, _ = self.convert(
            "<body><div class='c'></div></body>",
            ".c{width:80px;height:40px;background:conic-gradient(#22c55e,#0ea5e9);border-radius:50%}")
        self.assertNotIn("radiusPercent", code)

    def test_border_excludes_the_slash_percentage_path(self):
        code, unsupported = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:80px;height:40px;background:#22c55e;border:1px solid #0f172a;"
            "border-radius:20% / 30%}")
        self.assertNotIn("radiusPercent", code)
        self.assertIn("radius = 12.0", code)
        self.assertEqual(self.radius_issues(unsupported), [])

    def test_multi_stop_gradient_keeps_its_stops_with_slash_radius(self):
        code, _ = self.convert(
            "<body><div class='g'></div></body>",
            ".g{width:80px;height:40px;"
            "background:linear-gradient(90deg,#ef4444,#22c55e,#0ea5e9);"
            "border-radius:20% / 30%}")
        self.assertIn("gradientC = 0x22C55EFF", code)
        self.assertIn("radiusPercentX = 0.2000", code)
        self.assertIn("radiusPercentY = 0.3000", code)


if __name__ == "__main__":
    unittest.main()
