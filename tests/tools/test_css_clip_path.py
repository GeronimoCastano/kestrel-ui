"""CSS clip-path: inset() and circle() resolution and emission."""

import importlib.util
import re
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_clip_path_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


class ClipPathParsing(unittest.TestCase):
    def parse(self, value: str, width: float = 80.0, height: float = 80.0):
        return web.parse_clip_path(value, width, height)

    def test_none_and_empty_are_inactive(self):
        for value in ("", "none", "NONE"):
            plan = self.parse(value)
            self.assertEqual(plan.kind, "none")
            self.assertIsNone(plan.issue)

    def test_inset_one_to_four_edges(self):
        plan = self.parse("inset(10px)")
        self.assertEqual(plan.kind, "inset")
        self.assertEqual((plan.inset.top, plan.inset.right, plan.inset.bottom, plan.inset.left),
                         (10.0, 10.0, 10.0, 10.0))
        plan = self.parse("inset(10px 20px)")
        self.assertEqual((plan.inset.top, plan.inset.right, plan.inset.bottom, plan.inset.left),
                         (10.0, 20.0, 10.0, 20.0))
        plan = self.parse("inset(10px 20px 30px)")
        self.assertEqual((plan.inset.top, plan.inset.right, plan.inset.bottom, plan.inset.left),
                         (10.0, 20.0, 30.0, 20.0))
        plan = self.parse("inset(1px 2px 3px 4px)")
        self.assertEqual((plan.inset.top, plan.inset.right, plan.inset.bottom, plan.inset.left),
                         (1.0, 2.0, 3.0, 4.0))

    def test_inset_percentages_use_the_matching_axis(self):
        plan = self.parse("inset(10% 25% 50% 5%)", width=200.0, height=100.0)
        self.assertEqual((plan.inset.top, plan.inset.right, plan.inset.bottom, plan.inset.left),
                         (10.0, 50.0, 50.0, 10.0))

    def test_inset_calc_and_length_units(self):
        plan = self.parse("inset(calc(10% + 2px) 1rem 0.5in 0)")
        self.assertIsNone(plan.issue)
        self.assertAlmostEqual(plan.inset.top, 10.0)
        self.assertAlmostEqual(plan.inset.right, 16.0)
        self.assertAlmostEqual(plan.inset.bottom, 48.0)
        self.assertAlmostEqual(plan.inset.left, 0.0)

    def test_inset_requires_a_resolvable_percentage(self):
        plan = web.parse_clip_path("inset(10%)", None, None)
        self.assertEqual(plan.kind, "none")
        self.assertIn("cannot resolve", plan.issue)

    def test_inset_round_and_negative_edges_report(self):
        plan = self.parse("inset(10px round 4px)")
        self.assertEqual(plan.kind, "none")
        self.assertIn("rounded corners", plan.issue)
        plan = self.parse("inset(-4px 10px)")
        self.assertEqual(plan.kind, "none")
        self.assertIn("negative", plan.issue)

    def test_circle_percentage_on_square(self):
        plan = self.parse("circle(50% at 50% 50%)")
        self.assertEqual(plan.kind, "circle")
        self.assertIsNone(plan.issue)
        self.assertEqual((plan.circle.center_x, plan.circle.center_y), (40.0, 40.0))
        self.assertAlmostEqual(plan.circle.radius, 40.0)

    def test_circle_default_radius_and_centre_forms(self):
        for value in ("circle()", "circle(at center)", "circle(50% at center center)",
                      "circle(farthest-side at 50% 50%)"):
            plan = self.parse(value)
            self.assertEqual(plan.kind, "circle", value)
            self.assertEqual((plan.circle.center_x, plan.circle.center_y), (40.0, 40.0), value)
            self.assertAlmostEqual(plan.circle.radius, 40.0, msg=value)

    def test_circle_percentage_uses_the_diagonal_basis(self):
        # sqrt(120^2 + 80^2) / sqrt(2) * 50% = 50.99px, not an ellipse.
        plan = web.parse_clip_path("circle(50% at 50% 50%)", 120.0, 80.0)
        self.assertEqual(plan.kind, "circle")
        self.assertIsNone(plan.issue)
        self.assertEqual((plan.circle.center_x, plan.circle.center_y), (60.0, 40.0))
        self.assertAlmostEqual(plan.circle.radius, (120.0 ** 2 + 80.0 ** 2) ** 0.5 / 2.0 ** 0.5 / 2.0)

    def test_circle_length_and_off_centre(self):
        plan = self.parse("circle(20px at 10px 30px)")
        self.assertEqual(plan.kind, "circle")
        self.assertEqual((plan.circle.center_x, plan.circle.center_y), (10.0, 30.0))
        self.assertAlmostEqual(plan.circle.radius, 20.0)

    def test_circle_reversed_keyword_position(self):
        plan = self.parse("circle(100px at bottom right)", 200.0, 100.0)
        self.assertEqual(plan.kind, "circle")
        self.assertEqual((plan.circle.center_x, plan.circle.center_y), (200.0, 100.0))
        plan = self.parse("circle(100px at top left)", 200.0, 100.0)
        self.assertEqual((plan.circle.center_x, plan.circle.center_y), (0.0, 0.0))

    def test_circle_closest_side_tracks_the_centre(self):
        plan = self.parse("circle(closest-side at 10px 10px)", 80.0, 40.0)
        self.assertEqual(plan.kind, "circle")
        self.assertAlmostEqual(plan.circle.radius, 10.0)

    def test_unsupported_shapes_report(self):
        for value in ("polygon(0 0, 100% 0, 50% 100%)", "ellipse(40% 30% at 50% 50%)",
                      "path('M 0 0 L 10 10')", "url(#mask)", "rect(10px 10px 10px 10px)"):
            plan = self.parse(value)
            self.assertEqual(plan.kind, "none", value)
            self.assertIsNotNone(plan.issue, value)

    def test_circle_bad_radius_and_position_report(self):
        plan = self.parse("circle(-10px)")
        self.assertEqual(plan.kind, "none")
        self.assertIn("negative", plan.issue)
        plan = self.parse("circle(50% at left right)")
        self.assertEqual(plan.kind, "none")
        self.assertIsNotNone(plan.issue)

    def test_circle_needs_a_definite_box(self):
        plan = web.parse_clip_path("circle(50%)", None, None)
        self.assertEqual(plan.kind, "none")
        self.assertIn("definite box size", plan.issue)


class ClipPathConversion(unittest.TestCase):
    def convert(self, css: str, body: str) -> tuple[str, str]:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(f"<body>{body}</body>", encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        (source / "pic.svg").write_text(
            '<svg xmlns="http://www.w3.org/2000/svg" width="120" height="80">'
            '<rect width="120" height="80" fill="#38bdf8"/></svg>', encoding="utf-8")
        web.Converter(source, out, 400, 300).convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    def node(self, code: str, key: str) -> str:
        """The emitted call that declares `key`, up to its closing paren."""
        start = code.find(f'key = "{key}"')
        self.assertGreaterEqual(start, 0, code)
        start = code.rfind("(", 0, start)
        depth = 0
        for index in range(start, len(code)):
            if code[index] == "(":
                depth += 1
            elif code[index] == ")":
                depth -= 1
                if depth == 0:
                    return code[start:index + 1]
        self.fail(f"unbalanced node for {key}")

    def test_inset_solid_box_emits_clip_inset(self):
        code, report = self.convert(
            "*{box-sizing:border-box} .box{width:80px;height:80px;background:#22c55e;"
            "clip-path:inset(12px 18px 24px 10px)}",
            '<div class="box"></div>')
        node = self.node(code, "div-2")
        self.assertIn("clipInset = [12.00, 18.00, 24.00, 10.00]", node)
        self.assertNotIn("clip = true", node)
        self.assertNotIn("Unsupported", report.split("Unsupported:")[1].splitlines()[0])
        self.assertNotIn("clip-path:", report)

    def test_inset_percentage_resolves_against_border_box(self):
        code, _ = self.convert(
            "*{box-sizing:border-box} .box{width:200px;height:100px;background:#22c55e;"
            "clip-path:inset(10% 25% 50% 5%)}",
            '<div class="box"></div>')
        node = self.node(code, "div-2")
        self.assertIn("clipInset = [10.00, 50.00, 50.00, 10.00]", node)

    def test_content_box_reference_includes_padding_and_border(self):
        code, _ = self.convert(
            ".box{width:100px;height:100px;padding:10px;border:5px solid #111;"
            "background:#22c55e;clip-path:inset(10% 10% 10% 10%)}",
            '<div class="box"></div>')
        node = self.node(code, "div-2")
        self.assertIn("boxSizing = 1", node)
        # (100 content + 2*10 padding + 2*5 border) * 10% = 13px per edge.
        self.assertIn("clipInset = [13.00, 13.00, 13.00, 13.00]", node)

    def test_square_circle_box_maps_to_radius_and_clip(self):
        code, report = self.convert(
            "*{box-sizing:border-box} .box{width:80px;height:80px;background:#3b82f6;"
            "clip-path:circle(50% at 50% 50%)}",
            '<div class="box"></div>')
        node = self.node(code, "div-2")
        self.assertIn("radius = 40.00", node)
        self.assertIn("clip = true", node)
        self.assertIn("clipPathClip = true", node)
        self.assertNotIn("clipCircle", node)
        self.assertNotIn("clip-path:", report)

    def test_circle_box_with_children_keeps_the_children(self):
        code, _ = self.convert(
            "*{box-sizing:border-box} .wrap{width:88px;height:88px;background:#8b5cf6;"
            "clip-path:circle(50% at 50% 50%)} .child{width:20px;height:20px;background:#fff}",
            '<div class="wrap"><div class="child"></div></div>')
        self.assertIn("radius = 44.00", code)
        self.assertIn("clipPathClip = true", code)
        self.assertIn('key = "div-3"', code)
        self.assertEqual(code.count("clipPathClip = "), 1)

    def test_circle_image_keeps_a_circle_on_a_non_square_box(self):
        code, report = self.convert(
            ".photo{display:block;width:120px;height:80px;object-fit:cover;"
            "clip-path:circle(50% at 50% 50%)}",
            '<img class="photo" src="pic.svg" alt="">')
        node = self.node(code, "img-2")
        self.assertIn("clipCircle = [60.00, 40.00, 50.99]", node)
        self.assertNotIn("radius = 40.00", node)
        self.assertNotIn("clip-path:", report)

    def test_inset_image_emits_clip_inset(self):
        code, _ = self.convert(
            ".photo{display:block;width:120px;height:80px;object-fit:cover;"
            "clip-path:inset(8% 14% 12% 6%)}",
            '<img class="photo" src="pic.svg" alt="">')
        node = self.node(code, "img-2")
        self.assertIn("clipInset = [6.40, 16.80, 9.60, 7.20]", node)

    def test_none_is_a_no_op(self):
        code, report = self.convert(
            ".box{width:80px;height:80px;background:#22c55e;clip-path:none}",
            '<div class="box"></div>')
        node = self.node(code, "div-2")
        self.assertNotIn("clipInset", node)
        self.assertNotIn("clipCircle", node)
        self.assertNotIn("clip-path:", report)

    def test_rounded_inset_reports_and_stays_unclipped(self):
        code, report = self.convert(
            ".box{width:80px;height:80px;background:#22c55e;"
            "clip-path:inset(10px round 6px)}",
            '<div class="box"></div>')
        node = self.node(code, "div-2")
        self.assertNotIn("clipInset", node)
        self.assertIn("inset() with rounded corners is outside the declared subset", report)
        self.assertIn("| unclipped |", report)

    def test_text_node_reports_instead_of_dropping_the_clip(self):
        code, report = self.convert(
            ".copy{display:inline-block;width:120px;height:40px;font-size:14px;"
            "clip-path:inset(4px 8px 4px 8px)}",
            '<span class="copy">Hello</span>')
        self.assertIn("clip-path: inset(4px 8px 4px 8px)", report)
        self.assertIn("only box, flex/grid container and image nodes are converted", report)

    def test_unsupported_shape_reports_once(self):
        code, report = self.convert(
            ".box{width:80px;height:80px;background:#22c55e;"
            "clip-path:polygon(0 0, 100% 0, 50% 100%)}",
            '<div class="box"></div>')
        node = self.node(code, "div-2")
        self.assertNotIn("clipCircle", node)
        self.assertNotIn("clipInset", node)
        self.assertEqual(report.count("polygon"), 1)
        self.assertIn("| unclipped |", report)


if __name__ == "__main__":
    unittest.main()
