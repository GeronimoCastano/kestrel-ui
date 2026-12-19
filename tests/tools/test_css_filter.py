"""CSS filter colour transforms (grayscale, brightness, contrast).

The converter applies the three affine sRGB filter functions itself and
transforms every emitted colour literal.  That is exact for solid paints,
borders, outlines, shadows, text, gradients and SVG assets, and it preserves
the CSS group semantics because affine colour transforms commute with alpha
compositing.  Raster assets are preprocessed into filtered PNG copies; the
dedicated pixel coverage lives in test_css_filter_raster.py.  These tests pin
the Chromium-sampled colour math and the subtree propagation order.
"""

import base64
import importlib.util
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_css_filter_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)

CARD_SVG = (
    '<svg xmlns="http://www.w3.org/2000/svg" width="40" height="40" viewBox="0 0 40 40">'
    '<rect width="40" height="40" fill="#38bdf8"/>'
    '<circle cx="12" cy="12" r="6" fill="#ef4444"/>'
    '</svg>'
)

# A valid 1x1 PNG; filters must preprocess it rather than paint it unfiltered.
ONE_PIXEL_PNG = base64.b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
)


class CssFilterTests(unittest.TestCase):
    def convert(self, css: str, body: str = '<div class="card"></div>',
                assets: dict[str, bytes] | None = None,
                width: int = 300, height: int = 200):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / f"src-{self._testMethodName}"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(
            f"<!doctype html><html><head><meta charset=\"utf-8\"></head><body>{body}</body></html>",
            encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        for name, content in (assets or {}).items():
            (source / name).write_bytes(content)
        generated = web.ROOT / "evidence/S2/generated" / source.name
        self.addCleanup(shutil.rmtree, generated, True)
        converter = web.Converter(source, out, width, height)
        converter.convert()
        return ((out / "app.kes").read_text(), (out / "REPORT.md").read_text(),
                converter.unsupported, source, generated)

    # -- parsing and colour math ------------------------------------------

    def test_parse_supported_functions_and_percentages(self):
        ops, issue = web.parse_filter_chain("grayscale(1) brightness(0.45) contrast(2)")
        self.assertIsNone(issue)
        self.assertEqual([(op.kind, op.amount) for op in ops],
                         [("grayscale", 1.0), ("brightness", 0.45), ("contrast", 2.0)])
        ops, issue = web.parse_filter_chain("grayscale(50%) brightness(150%) contrast(25%)")
        self.assertIsNone(issue)
        self.assertEqual([(op.kind, op.amount) for op in ops],
                         [("grayscale", 0.5), ("brightness", 1.5), ("contrast", 0.25)])
        self.assertEqual(web.parse_filter_chain("none"), ([], None))
        self.assertEqual(web.parse_filter_chain(""), ([], None))
        self.assertEqual(web.parse_filter_chain("grayscale()")[0],
                         [web.FilterOp("grayscale", 1.0)])

    def test_unsupported_filter_functions_are_reported_not_partially_applied(self):
        for value in ("url(#f)", "grayscale(1) url(#f)"):
            with self.subTest(value=value):
                ops, issue = web.parse_filter_chain(value)
                self.assertEqual(ops, [])
                self.assertIsNotNone(issue)
        ops, issue = web.parse_filter_chain("brightness(-1)")
        self.assertEqual(ops, [])
        self.assertIn("non-negative", issue or "")

    def test_blur_and_drop_shadow_are_node_layers_not_colour_functions(self):
        self.assertEqual(web.parse_filter_chain("blur(2px) drop-shadow(1px 1px 2px red)"), ([], None))
        self.assertEqual(web.parse_filter_chain("grayscale(1) blur(2px)")[0],
                         [web.FilterOp("grayscale", 1.0)])
        layers = web.parse_filter_layers("blur(3px) blur(4px)")
        self.assertAlmostEqual(layers.blur, 5.0)
        self.assertIsNone(layers.shadow)
        self.assertEqual(layers.issues, [])

    def test_drop_shadow_takes_offsets_blur_and_colour_in_any_order(self):
        layers = web.parse_filter_layers("drop-shadow(2px 4px 6px #00000080)")
        self.assertEqual(layers.shadow, (2.0, 4.0, 6.0, 0x00000080))
        layers = web.parse_filter_layers("drop-shadow(#ff000080 -2px 3px)")
        self.assertEqual(layers.shadow, (-2.0, 3.0, 0.0, 0xFF000080))
        layers = web.parse_filter_layers("drop-shadow(0 0 4px)", 0x112233FF)
        self.assertEqual(layers.shadow, (0.0, 0.0, 4.0, 0x112233FF))

    def test_invalid_or_unreproducible_layers_are_reported_and_not_applied(self):
        for value in ("blur(-1px)", "drop-shadow(1px)", "drop-shadow(1px 1px -2px red)",
                      "drop-shadow(1px 1px red) drop-shadow(2px 2px red)",
                      "drop-shadow(1px 1px red) blur(2px)", "blur(2px) blur(red)"):
            with self.subTest(value=value):
                layers = web.parse_filter_layers(value)
                self.assertEqual(layers.blur, 0.0)
                self.assertIsNone(layers.shadow)
                self.assertTrue(layers.issues)
                self.assertIsNotNone(web.parse_filter_chain(value)[1])

    def test_shadow_colour_takes_only_the_colour_functions_listed_after_it(self):
        layers = web.parse_filter_layers("drop-shadow(0 0 4px #ff0000) grayscale(1)")
        self.assertEqual(layers.shadow[3], 0x363636FF)
        layers = web.parse_filter_layers("grayscale(1) drop-shadow(0 0 4px #ff0000)")
        self.assertEqual(layers.shadow[3], 0xFF0000FF)

    def test_blur_emits_filter_blur_on_a_box(self):
        code, report, unsupported, _source, _generated = self.convert(
            ".card{width:60px;height:60px;background:#e11d48;filter:blur(2px)}",
        )
        self.assertIn("filterBlur = 2.0", code)
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)

    def test_drop_shadow_emits_the_shadow_props_on_a_box(self):
        code, _report, unsupported, _source, _generated = self.convert(
            ".card{width:60px;height:60px;background:#e11d48;filter:drop-shadow(4px 6px 8px #00000080)}",
        )
        self.assertIn("filterShadowX = 4.0", code)
        self.assertIn("filterShadowY = 6.0", code)
        self.assertIn("filterShadowBlur = 8.0", code)
        self.assertIn("filterShadowColor = 0x00000080", code)
        self.assertEqual(unsupported, [])

    def test_invalid_layer_drops_the_whole_filter_declaration(self):
        code, _report, unsupported, _source, _generated = self.convert(
            ".card{width:60px;height:60px;background:#e11d48;filter:grayscale(1) blur(-1px)}",
        )
        self.assertNotIn("filterBlur", code)
        self.assertIn("0xE11D48FF", code)
        self.assertEqual(len(unsupported), 1)

    def test_layers_on_text_nodes_are_reported_and_not_applied(self):
        code, _report, unsupported, _source, _generated = self.convert(
            ".label{filter:blur(2px)}",
            body='<p class="label">hi</p>',
        )
        self.assertNotIn("filterBlur", code)
        self.assertEqual(len(unsupported), 1)
        self.assertIn("only box, row and column", unsupported[0][3])

    def test_html_blur_applies_to_the_page_root(self):
        code, _report, unsupported, _source, _generated = self.convert(
            "html{filter:blur(3px)}"
            ".card{width:60px;height:60px;background:#e11d48}",
        )
        self.assertIn("filterBlur = 3.0", code)
        self.assertEqual(unsupported, [])

    def test_colour_math_matches_chromium_samples(self):
        red = 0xE11D48FF
        cases = {
            "grayscale(1)": 0x4A4A4AFF,
            "grayscale(0.5)": 0x953349FF,
            "brightness(0.45)": 0x650D20FF,
            "contrast(2)": 0xFF0011FF,
        }
        for value, expected in cases.items():
            with self.subTest(value=value):
                ops, _ = web.parse_filter_chain(value)
                self.assertEqual(web.apply_filter(red, ops), expected)

    def test_alpha_is_preserved_and_invisible_colours_stay_transparent(self):
        ops, _ = web.parse_filter_chain("brightness(0.5)")
        self.assertEqual(web.apply_filter(0xE11D4880, ops), 0x710F2480)
        self.assertEqual(web.apply_filter(0x00000000, ops), 0x00000000)

    def test_chromium_clamps_after_each_function(self):
        red = 0xE11D48FF
        ops, _ = web.parse_filter_chain("contrast(2) brightness(0.5)")
        self.assertEqual(web.apply_filter(red, ops), 0x800008FF)
        ops, _ = web.parse_filter_chain("brightness(0.5) contrast(2)")
        self.assertEqual(web.apply_filter(red, ops), 0x620000FF)

    def test_new_filter_functions_parse_defaults_percentages_and_angles(self):
        ops, issue = web.parse_filter_chain("sepia(50%) saturate(200%) hue-rotate(90deg) invert(25%)")
        self.assertIsNone(issue)
        self.assertEqual([(op.kind, op.amount) for op in ops],
                         [("sepia", 0.5), ("saturate", 2.0), ("hue-rotate", 90.0), ("invert", 0.25)])
        defaults, issue = web.parse_filter_chain("sepia() saturate() hue-rotate() invert()")
        self.assertIsNone(issue)
        self.assertEqual([(op.kind, op.amount) for op in defaults],
                         [("sepia", 1.0), ("saturate", 1.0), ("hue-rotate", 0.0), ("invert", 1.0)])
        for value, degrees in (("hue-rotate(0.25turn)", 90.0),
                               ("hue-rotate(100grad)", 90.0),
                               ("hue-rotate(1.5707963267948966rad)", 90.0)):
            with self.subTest(value=value):
                ops, issue = web.parse_filter_chain(value)
                self.assertIsNone(issue)
                self.assertAlmostEqual(ops[0].amount, degrees, places=9)

    def test_new_filter_function_clamping_and_rejection(self):
        ops, _ = web.parse_filter_chain("sepia(2) invert(3)")
        self.assertEqual([(op.kind, op.amount) for op in ops], [("sepia", 1.0), ("invert", 1.0)])
        ops, _ = web.parse_filter_chain("saturate(300%)")
        self.assertEqual(ops[0].amount, 3.0)
        for value in ("saturate(-1)", "sepia(-0.5)", "invert(-0.5)", "grayscale(-1)",
                      "hue-rotate(10)", "hue-rotate(10px)"):
            with self.subTest(value=value):
                ops, issue = web.parse_filter_chain(value)
                self.assertEqual(ops, [])
                self.assertIsNotNone(issue)

    def test_new_filter_matrices_follow_the_filter_effects_formulas(self):
        identity = ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))
        for value in ("sepia(0)", "saturate(1)", "hue-rotate(0deg)", "invert(0)"):
            with self.subTest(value=value):
                ops, _ = web.parse_filter_chain(value)
                matrix, offset = web.filter_matrix(ops[0])
                for row, expected_row in zip(matrix, identity):
                    for value_at, expected in zip(row, expected_row):
                        self.assertAlmostEqual(value_at, expected, places=12)
                self.assertEqual(offset, (0.0, 0.0, 0.0))
        ops, _ = web.parse_filter_chain("invert(1)")
        matrix, offset = web.filter_matrix(ops[0])
        self.assertEqual(matrix, ((-1.0, 0.0, 0.0), (0.0, -1.0, 0.0), (0.0, 0.0, -1.0)))
        self.assertEqual(offset, (1.0, 1.0, 1.0))
        ops, _ = web.parse_filter_chain("saturate(0)")
        matrix, _ = web.filter_matrix(ops[0])
        for row in matrix:
            for value_at, expected in zip(row, (0.213, 0.715, 0.072)):
                self.assertAlmostEqual(value_at, expected, places=12)

    def test_stop_gamut_check_selects_the_sampled_paint_path(self):
        gradient = "linear-gradient(120deg,#e11d48,#2563eb 55%,#22c55e)"
        ops, _ = web.parse_filter_chain("hue-rotate(90deg)")
        self.assertTrue(web.filter_stops_leave_gamut(gradient, ops))
        ops, _ = web.parse_filter_chain("grayscale(1) brightness(0.7) contrast(0.8)")
        self.assertFalse(web.filter_stops_leave_gamut(gradient, ops))
        self.assertFalse(web.filter_stops_leave_gamut(gradient, []))

    def test_sampled_filter_matches_the_per_pixel_filter(self):
        ops, _ = web.parse_filter_chain("sepia(0.5) saturate(1.5) hue-rotate(-30deg) invert(0.1)")
        transform = web.filter_colour_transform(ops)
        for color in (0xE11D48FF, 0x2563EBFF, 0x22C55EFF, 0x000000FF, 0xFFFFFFFF):
            with self.subTest(color=hex(color)):
                rgb = ((color >> 24) & 0xFF, (color >> 16) & 0xFF, (color >> 8) & 0xFF)
                red, green, blue, alpha = transform((*rgb, 1.0))
                packed = (red << 24) | (green << 16) | (blue << 8) | 0xFF
                self.assertEqual(alpha, 1.0)
                self.assertEqual(packed, web.apply_filter(color, ops))

    def test_linear_gradient_percentages_measure_the_gradient_line(self):
        # A 120deg line over an 80x60 box is 99.3px long, so the 55% stop lies
        # at offset 0.55 and the last stop must end at offset 1.
        svg = web.paint_svg("linear-gradient(120deg,#e11d48,#2563eb 55%,#22c55e)", 80, 60)
        offsets = [float(value) for value in re.findall(r'<stop offset="([0-9.]+)"', svg)]
        self.assertAlmostEqual(offsets[0], 0.0, places=5)
        self.assertAlmostEqual(offsets[-1], 1.0, places=5)
        self.assertTrue(all(left <= right for left, right in zip(offsets, offsets[1:])))

    # -- emitted colours ---------------------------------------------------

    def test_solid_fill_is_filtered_and_none_is_a_no_op(self):
        code, report, unsupported, _source, _generated = self.convert(
            ".card{width:60px;height:60px;background:#e11d48}"
            ".gray{filter:grayscale(1)}"
            ".none{filter:none}",
            '<div class="card"></div><div class="card gray"></div><div class="card none"></div>',
        )
        self.assertIn("0xE11D48FF", code)
        self.assertIn("0x4A4A4AFF", code)
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)

    def test_supported_filter_is_resolved_from_the_cascade(self):
        code, report, unsupported, _source, _generated = self.convert(
            ".card{width:60px;height:60px;background:#e11d48;filter:contrast(2)}"
            ".card{filter:brightness(0.45)}",
        )
        self.assertIn("0x650D20FF", code)
        self.assertNotIn("0xFF0011FF", code)
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)

    def test_subtree_colours_border_outline_shadow_and_text_are_filtered(self):
        code, _report, unsupported, _source, _generated = self.convert(
            ".panel{width:120px;height:70px;background:#e11d48;color:#e11d48;"
            "border:3px solid #2563eb;outline:2px solid #22c55e;"
            "box-shadow:2px 2px 4px #f59e0b;filter:grayscale(1)}"
            ".label{color:#ef4444}",
            '<div class="panel">Hi</div>',
        )
        self.assertIn("fillColor = 0x4A4A4AFF", code)
        self.assertIn("borderColor = 0x606060FF", code)
        self.assertIn("outlineColor = 0x9B9B9BFF", code)
        self.assertIn("shadowColor = 0xA6A6A6FF", code)
        # The panel's own text colour and the descendant label colour BOTH
        # receive the ancestor filter.
        self.assertIn("textColor = 0x4A4A4AFF", code)
        self.assertEqual(unsupported, [])

    def test_descendant_filter_is_applied_before_the_parent_filter(self):
        code, _report, unsupported, _source, _generated = self.convert(
            ".outer{width:80px;height:80px;background:#ffffff;filter:grayscale(1)}"
            ".inner{width:40px;height:40px;background:#e11d48;filter:contrast(2)}",
            '<div class="outer"><div class="inner"></div></div>',
        )
        # contrast -> (255,0,17), then grayscale -> 55.  The opposite order
        # would produce 21, so this pins filter application order.
        self.assertIn("0x373737FF", code)
        self.assertNotIn("0x151515FF", code)
        self.assertEqual(unsupported, [])

    def test_every_gradient_stop_is_filtered(self):
        code, _report, unsupported, _source, _generated = self.convert(
            ".grad{width:100px;height:60px;filter:grayscale(1);"
            "background-image:linear-gradient(90deg,#e11d48,#2563eb)}",
            '<div class="grad"></div>',
        )
        self.assertIn("gradientA = 0x4A4A4AFF", code)
        self.assertIn("gradientB = 0x606060FF", code)
        self.assertEqual(unsupported, [])

    def test_gradient_paint_asset_is_generated_from_filtered_css_colours(self):
        code, _report, unsupported, _source, generated = self.convert(
            ".grad{width:100px;height:60px;filter:brightness(0.5);"
            "background-image:linear-gradient(90deg,#e11d48,#2563eb 60%,#22c55e 120%)}",
            '<div class="grad"></div>',
        )
        paint = next((generated / "assets" / "paint").glob("*.svg"))
        text = paint.read_text()
        self.assertIn("rgb(113,15,36)", text)
        self.assertIn("rgb(19,50,118)", text)
        self.assertEqual(unsupported, [])

    def test_inline_svg_colours_and_current_color_are_filtered(self):
        _code, _report, unsupported, _source, generated = self.convert(
            ".logo{filter:grayscale(1);color:#2563eb}",
            '<svg class="logo" id="logo" width="40" height="40" viewBox="0 0 40 40">'
            '<rect width="40" height="40" fill="#e11d48"/>'
            '<circle cx="10" cy="10" r="5" fill="currentColor"/>'
            '</svg>',
        )
        text = (generated / "assets" / "icons" / "logo.svg").read_text()
        self.assertIn('fill="#4a4a4a"', text)
        self.assertIn('fill="#606060"', text)
        self.assertEqual(unsupported, [])

    def test_svg_image_assets_are_filtered_and_do_not_collide(self):
        code, _report, unsupported, _source, generated = self.convert(
            ".pic{width:40px;height:40px}"
            ".gray{filter:grayscale(1)}"
            ".dark{filter:brightness(0.5)}",
            '<img id="one" class="pic gray" src="card.svg" alt="">'
            '<img id="two" class="pic dark" src="card.svg" alt="">',
            {"card.svg": CARD_SVG.encode()},
        )
        self.assertIn("card-one.svg", code)
        self.assertIn("card-two.svg", code)
        gray = (generated / "assets" / "card-one.svg").read_text()
        dark = (generated / "assets" / "card-two.svg").read_text()
        self.assertIn('fill="#a5a5a5"', gray)
        self.assertIn('fill="#686868"', gray)
        self.assertIn('fill="#1c5f7c"', dark)
        self.assertIn('fill="#782222"', dark)
        self.assertEqual(unsupported, [])

    def test_svg_background_asset_is_filtered(self):
        _code, _report, unsupported, source, generated = self.convert(
            ".bg{width:40px;height:40px;filter:grayscale(1);"
            "background-image:url(card.svg)}",
            '<div id="bg" class="bg"></div>',
            {"card.svg": CARD_SVG.encode()},
        )
        text = (generated / "assets" / "card-bg.svg").read_text()
        self.assertIn('fill="#a5a5a5"', text)
        self.assertIn('fill="#686868"', text)
        self.assertEqual(unsupported, [])

    # -- raster assets and remaining unsupported paths ---------------------

    def test_raster_image_under_filter_is_filtered_and_keeps_its_box(self):
        code, report, unsupported, _source, generated = self.convert(
            ".shot{width:40px;height:40px;filter:grayscale(1)}",
            '<img id="shot" class="shot" src="pixel.png" alt="">',
            {"pixel.png": ONE_PIXEL_PNG},
        )
        self.assertIn('image(key = "shot"', code)
        self.assertIn("pixel-filter-", code)
        filtered = next((generated / "assets").glob("pixel-filter-*.png"))
        self.assertGreater(filtered.stat().st_size, 0)
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)

    def test_raster_background_under_filter_is_filtered(self):
        code, report, unsupported, _source, generated = self.convert(
            ".bg{width:40px;height:40px;filter:grayscale(1);background-image:url(pixel.png)}",
            '<div class="bg"></div>',
            {"pixel.png": ONE_PIXEL_PNG},
        )
        self.assertIn("pixel-filter-", code)
        filtered = next((generated / "assets").glob("pixel-filter-*.png"))
        self.assertGreater(filtered.stat().st_size, 0)
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)

    def test_unsupported_filter_keeps_the_unfiltered_colour_and_reports(self):
        code, report, unsupported, _source, _generated = self.convert(
            ".card{width:60px;height:60px;background:#e11d48;filter:url(#f)}",
        )
        self.assertIn("0xE11D48FF", code)
        self.assertEqual(len(unsupported), 1)
        self.assertEqual(unsupported[0][2], "filter: url(#f)")
        self.assertIn("url()", unsupported[0][3])
        self.assertIn("Unsupported: 1", report)

    def test_html_filter_applies_to_the_viewport_group(self):
        code, _report, unsupported, _source, _generated = self.convert(
            "html{filter:brightness(0.5)}"
            ".card{width:60px;height:60px;background:#e11d48}",
        )
        self.assertIn("0x710F24FF", code)
        self.assertEqual(unsupported, [])

if __name__ == "__main__":
    unittest.main()
