"""Observable HTML/CSS transfer behavior, independent of display access."""
import importlib.util
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_tests_subject", Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py"
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


class TextTransfer(unittest.TestCase):
    def convert(self, html, css=""):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        converter = web.Converter(source, out, 800, 600)
        converter.convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    def test_each_side_border_keeps_its_colour(self):
        code, _ = self.convert(
            "<body><div class='note'>note</div></body>",
            ".note {border:1px solid #333;border-left:3px solid #7c5cff;"
            "border-top:2px solid #22aa66;border-bottom:2px solid #dd8844;}")
        self.assertIn("borderLeftColor = 0x7C5CFFFF", code)
        self.assertIn("borderTopColor = 0x22AA66FF", code)
        self.assertIn("borderBottomColor = 0xDD8844FF", code)

    def test_first_font_family_wins_over_fallback(self):
        code, report = self.convert(
            "<body><h1 class='hero'>First light</h1></body>",
            ".hero {font-family: Inter, system-ui, sans-serif}")
        self.assertNotIn("fontFamily = 3", code)
        self.assertIn("Unsupported: 0", report)
        sans, _ = self.convert(
            "<body><h1 class='hero'>First light</h1></body>",
            ".hero {font-family: Arial}")
        self.assertIn("fontFamily = 3", sans)

    def test_letter_spacing_units_resolve_against_font_size(self):
        code, _ = self.convert(
            "<body><div class='tight'>Tight</div><div class='wide'>Wide</div></body>",
            ".tight{font-size:20px;letter-spacing:-.01em}.wide{font-size:10px;letter-spacing:.5rem}")
        self.assertIn("letterSpacing = -0.20", code)
        self.assertIn("letterSpacing = 8.00", code)

    def test_mono_font_family_uses_the_mono_face(self):
        code, _ = self.convert(
            "<body><div class='mono'>TRANSITION 240MS</div></body>",
            ".mono {font-family: 'JetBrains Mono', Menlo, monospace; font-size:9px;}")
        self.assertIn("fontFamily = 1", code)

    def test_serif_font_family_reaches_native_text(self):
        code, _ = self.convert(
            "<body><h1 class='hero'>First light</h1></body>",
            ".hero {font-family: Georgia, 'Times New Roman', serif; font-size:48px;}")
        self.assertIn("fontFamily = 2", code)

    def test_percentage_grid_track_uses_container_width(self):
        code, _ = self.convert(
            "<body><div class='grid'><div class='a'></div><div class='b'></div></div></body>",
            ".grid {display:grid;grid-template-columns:42% minmax(0,1fr);width:400px;}"
            ".a,.b{height:20px;}")
        self.assertIn('cell-0-0", width = 168.0', code)

    def test_styled_inline_span_emits_box_properties(self):
        code, _ = self.convert(
            "<body><span class='count'>8</span></body>",
            ".count {font-size:10px;padding:0 5px;border:1px solid #e8e8e8;border-radius:4px;background:#ebebeb;}")
        # A span in a line of text draws its box on its own text span: padding, border and radius.
        self.assertIn("padX = 5.0", code)
        self.assertIn("radius = 4.0", code)
        self.assertIn("border = 1.0", code)

    def test_light_one_pixel_border_keeps_its_css_width(self):
        code, _ = self.convert(
            "<body><div class='tile'></div></body>",
            ".tile {width:60px;height:40px;border:1px solid rgba(255,255,255,.14);border-radius:12px;}")
        self.assertIn("borderWidth = 1.0", code)
        self.assertNotIn("borderWidth = 0.8", code)

    def test_button_serif_family_reaches_builder(self):
        code, _ = self.convert(
            "<body><button class='mark'>Tf</button></body>",
            ".mark {font-family: Georgia, serif;font-size:18px;}")
        self.assertIn("fontFamily = 2", code)

    def test_empty_flex_item_emits_shrink(self):
        code, _ = self.convert(
            "<body><div class='row'><div class='a'></div><div class='b'></div></div></body>",
            ".row{display:flex;width:100px}.a{width:60px;height:10px;background:#111}"
            ".b{width:60px;height:10px;background:#222;flex-shrink:.5}")
        self.assertIn("shrink = 1", code)
        self.assertIn("shrink = 0.5", code)

    def test_svg_raster_scale_only_with_viewbox(self):
        def serialize(markup):
            parser = web.TreeParser()
            parser.feed(markup)
            root = next(child for child in parser.root.children if isinstance(child, web.Element))
            return web.serialize_svg(root, "#ffffff", decorate=False, raster_scale=2.0)
        scaled = serialize('<svg xmlns="http://www.w3.org/2000/svg" width="48" height="36" '
                           'viewBox="0 0 48 36"><rect width="48" height="36"/></svg>')
        unscaled = serialize('<svg xmlns="http://www.w3.org/2000/svg" width="48" height="36">'
                             '<rect width="48" height="36"/></svg>')
        self.assertIn('width="96"', scaled)
        self.assertIn('height="72"', scaled)
        self.assertIn('width="48"', unscaled)
        self.assertIn('height="36"', unscaled)

    def test_svg_gradient_unitless_coords_become_percent(self):
        parser = web.TreeParser()
        parser.feed('<svg xmlns="http://www.w3.org/2000/svg" width="48" height="36">'
                    '<defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1">'
                    '<stop offset="0" stop-color="#0ea5e9"/><stop offset="1" stop-color="#f472b6"/>'
                    '</linearGradient></defs><rect width="48" height="36" fill="url(#g)"/></svg>')
        root = next(child for child in parser.root.children if isinstance(child, web.Element))
        svg = web.serialize_svg(root, "#ffffff", decorate=False)
        self.assertIn('x2="100%"', svg)
        self.assertIn('y2="100%"', svg)
        self.assertNotIn("stroke-width", svg)

    def test_img_margin_wraps_image(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text('<body><img class="p" src="pic.svg"></body>', encoding="utf-8")
        (source / "style.css").write_text(".p{width:48px;height:36px;margin:12px;border-radius:8px;object-fit:cover;object-position:25% 75%}",
                                         encoding="utf-8")
        (source / "pic.svg").write_text('<svg xmlns="http://www.w3.org/2000/svg" width="48" height="36">'
                                        '<rect width="48" height="36" fill="#0ea5e9"/></svg>',
                                        encoding="utf-8")
        web.Converter(source, out, 90, 70).convert()
        code = (out / "app.kes").read_text()
        self.assertIn('box(key = "img-2"', code)
        self.assertIn("marginLeft = 12.0", code)
        self.assertIn("radius = 8.0", code)
        self.assertIn("objectPositionX = 0.2500", code)
        self.assertIn("objectPositionY = 0.7500", code)
        self.assertIn('key = "img-2-image"', code)
        self.assertIn("fit = 1", code)

    def test_image_aspect_ratio(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text('<body><img class="r" src="pic.svg"></body>', encoding="utf-8")
            (source / "style.css").write_text(
                ".r{width:120px;height:auto;aspect-ratio:2/1;object-fit:cover}", encoding="utf-8")
            (source / "pic.svg").write_text(
                '<svg xmlns="http://www.w3.org/2000/svg" width="40" height="80">'
                '<rect width="40" height="80" fill="#0ea5e9"/></svg>', encoding="utf-8")
            web.Converter(source, out, 300, 200).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("aspectRatio = 2.0000", code)
            self.assertNotIn("height = 240", code)
            (source / "style.css").write_text(
                ".r{width:60px;height:80px;object-fit:cover;border-radius:50%}", encoding="utf-8")
            web.Converter(source, out, 300, 200).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("radiusPercentX = 0.5000", code)
            self.assertIn("radiusPercentY = 0.5000", code)

    def test_background_shorthand_covers_empty_box(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                '<body><div class="a"></div><div class="b"></div><div class="c"></div>'
                '<div class="d"></div></body>', encoding="utf-8")
            (source / "style.css").write_text(
                ".a{width:40px;height:30px;background:url(pic.svg) center/cover no-repeat}"
                ".b{width:40px;height:30px;background-image:url(pic.svg);background-size:contain;"
                "background-repeat:no-repeat}"
                ".c{width:40px;height:30px;background:url(pic.svg) center/40% 50% no-repeat}"
                ".d{width:40px;height:30px;background:url(pic.svg) center no-repeat}",
                encoding="utf-8")
            (source / "pic.svg").write_text(
                '<svg xmlns="http://www.w3.org/2000/svg" width="8" height="8">'
                '<rect width="8" height="8" fill="#0ea5e9"/></svg>', encoding="utf-8")
            web.Converter(source, out, 100, 80).convert()
            code = (out / "app.kes").read_text()
            self.assertIn('key = "div-2-bg"', code)
            self.assertIn("fit = 1", code)
            self.assertIn('key = "div-3-bg"', code)
            self.assertIn("fit = 2", code)
            self.assertIn("objectPositionX = 0.5000", code)
            self.assertIn("objectPositionX = 0.0000", code)
            self.assertIn('key = "div-4-bg"', code)
            self.assertIn("width = 16.0", code)
            self.assertIn("height = 15.0", code)
            self.assertIn("position = 3", code)
            self.assertIn('key = "div-5-bg"', code)
            self.assertIn("fit = 3", code)

    def test_static_keyframes_emit_runtime_calls(self):
        code, report = self.convert(
            "<body><div class='k'></div></body>",
            ".k{width:40px;height:20px;border-radius:4px;background:#0ea5e9;animation:pulse 400ms linear infinite}"
            "@keyframes pulse{0%{width:40px;opacity:1;border-radius:4px}"
            "50%{width:80px;opacity:.5;border-radius:20px}100%{width:40px;opacity:1;border-radius:4px}}")
        self.assertNotIn("import c", code)
        self.assertIn("nodeKeyframesTimed(app", code)
        self.assertIn("kfStops0", code)
        self.assertEqual(code.count("nodeKeyframesTimed("), 6)
        self.assertNotIn("unsafe", code)
        self.assertNotIn("kui_", code)
        for prop in (25, 26, 27, 28):
            self.assertIn(f", {prop}, kfStops", code)
        self.assertNotIn("no @keyframes rule", report)

    def test_transform_keyframes_emit_rotation_and_scale(self):
        code, _ = self.convert(
            "<body><div id='x'>x</div></body>",
            "#x { width: 20px; height: 20px; animation: turn 1s linear; }"
            "@keyframes turn { 0% { transform: rotate(0deg) scale(1) translateX(0px); }"
            " 100% { transform: rotate(360deg) scale(1.5) translateX(10px); } }")
        self.assertIn("nodeKeyframesTimed(app", code)
        self.assertRegex(code, r"nodeKeyframesTimed\([^\n]*, 31,")
        self.assertRegex(code, r"nodeKeyframesTimed\([^\n]*, 30,")
        self.assertRegex(code, r"nodeKeyframesTimed\([^\n]*, 75,")

    def test_transition_longhands_override_shorthand(self):
        code, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:20px;height:20px;background:#111;"
            "transition:background-color 240ms ease;transition-delay:40ms;"
            "transition-timing-function:ease-out}")
        self.assertIn("transitionDelayMs = 40.0", code)
        self.assertIn("transitionEasing = 6", code)

    def test_css_ease_keywords_use_bezier_modes(self):
        code, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:20px;height:20px;background:#111;transition:background-color 240ms ease}")
        self.assertIn("transitionEasing = 4", code)

    def test_empty_box_emits_transform_parameters(self):
        code, _ = self.convert(
            "<body><span class='t'></span></body>",
            ".t{display:block;width:40px;height:30px;background:#0ea5e9;"
            "transform:translate(4px,6px) scale(1.2) rotate(10deg)}")
        self.assertIn("offsetX = 4.0", code)
        self.assertIn("offsetY = 6.0", code)
        self.assertIn("visualScale = 1.2000", code)
        self.assertIn("rotate = 10.000000", code)

    def test_empty_box_emits_box_shadow(self):
        code, _ = self.convert(
            "<body><span class='s'></span></body>",
            ".s{display:block;width:40px;height:20px;background:#111;box-shadow:0 6px 14px #000000aa}")
        self.assertIn("shadowColor = 0x000000AA", code)
        self.assertIn("shadowY = 6.0", code)
        self.assertIn("shadowBlur = 14.0", code)

    def test_empty_box_emits_per_side_borders(self):
        code, _ = self.convert(
            "<body><span class='s'></span></body>",
            ".s{display:block;width:40px;height:20px;background:#111;border-left:4px solid #f472b6;border-top:1px solid #38bdf8}")
        self.assertIn("borderSideLeft = 4.0", code)
        self.assertIn("borderLeftColor = 0xF472B6FF", code)
        self.assertIn("borderTopColor = 0x38BDF8FF", code)

    def test_align_self_is_emitted(self):
        code, _ = self.convert(
            "<body><div class='c'><div class='i'></div></div></body>",
            ".c{display:flex;flex-direction:column;width:100px;height:100px}"
            ".i{width:20px;height:20px;align-self:center;background:#fff}")
        self.assertIn("alignSelf = 2", code)

    def test_repeating_gradient_uses_native_period(self):
        code, _ = self.convert(
            "<body><div class='s'></div></body>",
            ".s{width:40px;height:12px;background:repeating-linear-gradient(90deg,#0ea5e9 0 6px,#0f172a 6px 12px)}")
        self.assertNotIn("assets/paint/", code)
        self.assertIn("gradientMode = 1", code)
        self.assertIn("gradientRepeat = 12.0000", code)
        image = web.paint_repeating_png(
            "repeating-linear-gradient(90deg,#0ea5e9 0 6px,#0f172a 6px 12px)", 40, 12)
        self.assertIsNotNone(image)
        self.assertEqual(image.size, (120, 36))
        self.assertEqual(image.getpixel((5, 18))[:3], (14, 165, 233))
        self.assertEqual(image.getpixel((25, 18))[:3], (15, 23, 42))

    def test_conic_conversion_uses_native_gradient(self):
        code, _ = self.convert(
            "<body><div class='c'></div></body>",
            ".c{width:40px;height:40px;background:conic-gradient(from 30deg,#0ea5e9,#f59e0b,#22c55e,#0ea5e9)}")
        self.assertIn("gradientMode = 3", code)
        self.assertIn("gradientAngle = 30.0", code)
        self.assertIn("gradientCPos = 0.3333", code)
        self.assertNotIn("assets/paint/div-2.png", code)

    def test_conic_gradient_paints_all_stops(self):
        svg = web.paint_svg("conic-gradient(from 30deg at 50% 50%,#0ea5e9,#f59e0b,#22c55e,#0ea5e9)", 40, 40)
        self.assertIsNotNone(svg)
        self.assertRegex(svg, r"rgb\(14,16[45],23[23]\)")
        self.assertRegex(svg, r"rgb\(33,19[56],9[45]\)")
        self.assertIn("rgb(244,158,11)", svg)

    def test_two_layer_gradient_uses_native_stack(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {width: 40px; height: 24px; "
            "background: radial-gradient(circle at 30% 30%,#fbbf24 0 18%,transparent 19%),"
            "linear-gradient(90deg,#0ea5e9,#7c3aed)}")
        self.assertIn("layer-0", code)
        self.assertIn("gradientMode = 2", code)
        self.assertNotIn("paint/", code)

    def test_percentage_translate_centres_fixed_node(self):
        code, _ = self.convert(
            "<body><div class='child'></div></body>",
            ".child {position: fixed; left: 50%; top: 50%; width: 20px; height: 10px;"
            " transform: translate(-50%, -50%)}")
        self.assertIn("left = 390.0", code)
        self.assertIn("top = 295.0", code)

    def test_percentage_insets_resolve_against_viewport(self):
        code, _ = self.convert(
            "<body><div class='child'></div></body>",
            ".child {position: fixed; left: 25%; top: 50%; width: 20px; height: 10px}")
        self.assertIn("left = 200.0", code)
        self.assertIn("top = 300.0", code)

    def test_block_siblings_collapse_vertical_margins(self):
        code, _ = self.convert(
            "<body><div class='a'>A</div><div class='b'>B</div></body>",
            "*{margin:0}body{padding:0}.a{margin:8px;background:#334155}"
            ".b{margin:8px;background:#475569}")
        self.assertEqual(code.count("marginBottom = 8.0"), 1)
        self.assertNotIn("marginTop = 8.0", code)
        self.assertIn('key = "div-3"', code)

    def test_flex_children_keep_vertical_margins(self):
        code, _ = self.convert(
            "<body><div class='p'><div class='a'>A</div><div class='b'>B</div></div></body>",
            "*{margin:0}body{padding:0}.p{display:flex;flex-direction:column}"
            ".a{margin:8px;background:#334155}.b{margin:8px;background:#475569}")
        self.assertEqual(code.count("marginTop = 8.0"), 2)

    def test_hsl_colours_reach_native_gradient(self):
        code, _ = self.convert(
            "<body><div class='wheel'></div></body>",
            ".wheel {width: 40px; height: 40px; border-radius: 50%;"
            "background: conic-gradient(hsl(0 100% 50%),hsl(120 100% 50%),hsl(240 100% 50%))}")
        self.assertIn("gradientMode = 3", code)
        self.assertIn("gradientA = 0xFF0000FF", code)
        self.assertIn("gradientB = 0x0000FFFF", code)
        self.assertIn("gradientC = 0x00FF00FF", code)

    def test_repeating_gradient_uses_native_stripes(self):
        code, _ = self.convert(
            "<body><div class='stripes'></div></body>",
            ".stripes {width: 40px; height: 20px; "
            "background: repeating-linear-gradient(90deg,#f472b6 0 8px,#db2777 8px 16px)}")
        self.assertNotIn("assets/paint/", code)
        self.assertIn("gradientRepeat = 16.0000", code)

    def test_repeating_conic_uses_native_turns(self):
        code, _ = self.convert(
            "<body><div class='wheel'></div></body>",
            ".wheel {width: 40px; height: 40px; "
            "background: repeating-conic-gradient(#facc15 0 45deg,#1e293b 45deg 90deg)}")
        self.assertNotIn("assets/paint/", code)
        self.assertIn("gradientMode = 3", code)
        self.assertIn("gradientRepeat = 90.0000", code)

    def test_repeating_ellipse_keeps_png_paint(self):
        code, _ = self.convert(
            "<body><div class='rings'></div></body>",
            ".rings {width: 40px; height: 20px; "
            "background: repeating-radial-gradient(ellipse at center,#f472b6 0 3px,#db2777 3px 6px)}")
        self.assertIn("assets/paint/", code)
        self.assertNotIn("gradientRepeat", code)

    def test_three_layer_gradient_stack(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {width: 56px; height: 36px; "
            "background: radial-gradient(circle at 30% 30%,#fbbf24 0 18%,transparent 19%),"
            "linear-gradient(90deg,#0ea5e9,#7c3aed),linear-gradient(0deg,#14532d,#022c22)}")
        self.assertIn("layer-0", code)
        self.assertIn("layer-1", code)
        self.assertNotIn("paint/", code)

    def test_color_keyframes_emit_color_runtime_calls(self):
        code, report = self.convert(
            "<body><div class='box'></div></body>",
            ".box {width: 40px; height: 40px; background:#FF0000; "
            "animation: tint 200ms linear infinite}"
            "@keyframes tint {0% {background-color:#ff0000} 100% {background-color:#0000ff}}")
        self.assertIn("nodeKeyframesColorTimed(app", code)
        self.assertNotIn("nodeKeyframesTimed(app", code)
        self.assertNotIn("keyframe property is not animated", report)

    def test_unpositioned_gradient_stops_are_evenly_spaced(self):
        prelude, stops = web.paint_stops("#0ea5e9,#f59e0b,#22c55e", 1.0, extend=False)
        positions = [start for _color, start, _end in stops]
        self.assertEqual(positions, [0.0, 0.5, 1.0])

    def test_repeating_gradient_keeps_its_period(self):
        svg = web.paint_svg("repeating-linear-gradient(90deg,#0ea5e9 0 6px,#0f172a 6px 12px)", 40, 12)
        self.assertIsNotNone(svg)
        self.assertIn('width="6.20"', svg)
        self.assertNotIn('width="34.20"', svg)

    def test_empty_box_parses_margin_shorthand(self):
        code, _ = self.convert(
            "<body><span class='m'></span></body>",
            ".m{display:block;width:20px;height:20px;margin:10px;background:#fff;}")
        self.assertIn("marginTop = 10.0", code)
        self.assertIn("marginLeft = 10.0", code)

    def test_svg_symbol_use_is_flattened(self):
        code, unsupported = self.convert(
            "<body><svg viewBox='0 0 10 10'><defs><symbol id='s'><path d='M0 0h10v10z'/></symbol></defs><use href='#s'/></svg></body>",
            "")
        self.assertIn("image(", code)

    def test_before_pseudo_becomes_first_child(self):
        code, _ = self.convert(
            "<body><div class='row'><span>Status</span></div></body>",
            ".row{display:flex;gap:8px}.row::before{content:\"\";width:8px;height:8px;border-radius:50%;background:#38bdf8}")
        self.assertLess(code.index("width = 8.0"), code.index('text("Status"'))

    def test_after_pseudo_content_becomes_text_child(self):
        code, _ = self.convert(
            "<body><div class='row'><span>Status</span></div></body>",
            ".row{display:flex;gap:8px}.row::after{content:\"!\";color:#fff}")
        self.assertGreater(code.index('text("!"'), code.index('text("Status"'))

    def test_focus_state_emits_focus_properties(self):
        code, _ = self.convert(
            "<body><input class='f' placeholder='Name'></body>",
            ".f{width:100px;height:30px;background:#111;border:1px solid #333;color:#fff}"
            ".f:focus{background:#123;border-color:#38bdf8}")
        self.assertIn("focusFillColor = 0x112233FF", code)
        self.assertIn("focusBorderColor = 0x38BDF8FF", code)

    def test_autofocus_only_when_attribute_present(self):
        code, _ = self.convert(
            "<body><input class='a'><input class='b' autofocus></body>",
            ".a,.b{width:40px;height:20px;background:#111}")
        self.assertEqual(code.count("autofocus = true"), 1)

    def test_placeholder_color_is_separate_from_text_color(self):
        code, _ = self.convert(
            "<body><input class='p' placeholder='Name'></body>",
            ".p{width:40px;height:20px;color:#fff}"
            ".p::placeholder{color:#64748b}")
        self.assertIn("textColor = 0xFFFFFFFF", code)
        self.assertIn("placeholderColor = 0x64748BFF", code)

    def test_overflow_hidden_sets_clip(self):
        code, _ = self.convert(
            "<body><div class='c'><div class='i'></div></div></body>",
            ".c{width:20px;height:20px;overflow:hidden;background:#111}"
            ".i{width:20px;height:40px;background:#f00}")
        self.assertIn("clip = true", code)

    def test_empty_box_margin_is_emitted(self):
        code, _ = self.convert(
            "<body><span class='m'></span></body>",
            ".m{display:block;width:20px;height:20px;margin-top:12px;background:#fff;}")
        self.assertIn("marginTop = 12.0", code)

    def test_aspect_ratio_sets_height_and_parameter(self):
        code, _ = self.convert(
            "<body><span class='r'></span></body>",
            ".r{display:block;width:40px;aspect-ratio:2/1;background:#fff;}")
        self.assertIn("width = 40.0", code)
        self.assertIn("height = 20.0", code)
        self.assertIn("aspectRatio = 2.0000", code)

    def test_grid_align_items_center_centers_rows(self):
        code, _ = self.convert(
            "<body><div class='grid'><span class='dot'></span></div></body>",
            ".grid{display:grid;grid-template-columns:40px;align-items:center;height:40px;}"
            ".dot{width:20px;height:20px;background:#fff;}")
        self.assertIn("align = 2", code)

    def test_rich_button_centers_its_contents(self):
        code, _ = self.convert(
            "<body><button class='b'><svg viewBox='0 0 10 10'><path d='M0 0h10v10z'/></svg>Go</button></body>",
            ".b{width:120px;height:40px;display:flex;align-items:center;justify-content:center;gap:6px;}")
        self.assertIn("justify = 2", code)

    def test_three_stop_gradient_emits_extra_native_stops(self):
        code, _ = self.convert(
            "<body><span class='g'></span></body>",
            ".g{display:block;width:80px;height:32px;border-radius:8px;"
            "background:linear-gradient(135deg,#0e7490,#7c3aed 55%,#f59e0b);}")
        self.assertIn("gradientC = 0x7C3AEDFF", code)
        self.assertIn("gradientCPos = 0.5500", code)

    def test_text_max_width_becomes_width(self):
        code, _ = self.convert("<body><p>wrap this copy</p></body>",
                              "p {font-size:13px;max-width:280px;}")
        self.assertIn("width = 280.0", code)

    def test_online_avatar_emits_status_dot(self):
        code, _ = self.convert(
            "<body><div class='avatar online'>RS</div></body>",
            ".avatar {width:32px;height:32px;border-radius:50%;background:#5865f2;color:#fff;}")
        self.assertIn("-status", code)
        self.assertIn("0x23A55AFF", code)

    def test_auto_button_width_is_left_to_the_engine(self):
        """The engine sizes a button from its label, padding and border, so no width is written."""
        code, _ = self.convert(
            "<body><button class='tab'>Posts</button></body>",
            ".tab {font-size:11px;padding:0 7px;}")
        line = next(line for line in code.splitlines() if 'button("Posts"' in line)
        self.assertIn("paddingLeft = 7.0", line)
        self.assertIn("paddingRight = 7.0", line)
        self.assertNotIn("width = ", line)

    def test_grid_auto_track_uses_text_intrinsic_width(self):
        code, _ = self.convert(
            "<body><form class='composer'><button class='icon'>A</button>"
            "<input id='draft'><kbd>Draft</kbd><button class='send'>S</button></form></body>",
            ".composer{display:grid;grid-template-columns:29px minmax(0,1fr) auto 30px;"
            "gap:7px;width:400px;padding:4px 6px;border:1px solid #333;}"
            ".icon{width:29px;height:29px}.send{width:30px}"
            ".composer kbd{font:10px/1.6 Inter;padding:0 4px;border:1px solid #444;border-radius:4px}")
        match = re.search(r'cell-0-2", width = ([0-9.]+)', code)
        self.assertIsNotNone(match)
        self.assertGreater(float(match.group(1)), 30.0)
        self.assertLess(float(match.group(1)), 40.0)

    def test_hover_and_active_visual_state_is_transferred(self):
        code, _report = self.convert(
            "<body><div class='card'>x</div></body>",
            ".card {width:100px;height:50px;transition:opacity 300ms ease, border-radius 300ms ease;}"
            ".card:hover {opacity:.5;border-radius:20px;padding:8px;background:#222222;}"
            ".card:active {opacity:.25;transform:translate(4px,6px);}")
        self.assertIn("hoverFillColor = 0x222222FF", code)
        self.assertIn("hoverOpacity = 0.5000", code)
        self.assertIn("hoverRadius = 20.0", code)
        self.assertIn("hoverPadding = 8.0", code)
        self.assertIn("activeOpacity = 0.2500", code)
        self.assertIn("activeTranslateX = 4.0", code)
        self.assertIn("activeTranslateY = 6.0", code)
        self.assertIn("transitionMs = 300.0", code)

    def test_line_height_uses_native_ratio(self):
        for css_value, expected in [("24px", "1.5"), ("1.75", "1.75"),
                                    ("150%", "1.5"), ("1.5em", "1.5")]:
            with self.subTest(css_value=css_value):
                code, report = self.convert("<body><p>Text</p></body>",
                    f"p {{font-size: 16px; line-height: {css_value};}}")
                self.assertIn(f"lineHeight = {expected}", code)
                self.assertNotIn("outside the declared subset", report)

    def test_side_border_keeps_its_edge_and_color(self):
        code, _report = self.convert(
            "<body><div class='row'>row</div></body>",
            ".row {display:flex; padding:12px; border-top:1px solid #1e2a3d;}")
        self.assertIn("borderSideTop = 1.0", code)
        self.assertIn("borderColor = 0x1E2A3DFF", code)

    def test_inset_shorthand_and_fixed_position(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {position: fixed; inset: 4px 8px 12px 16px;}")
        self.assertIn("left = 16.0", code)
        self.assertIn("top = 4.0", code)
        self.assertIn("right = 8.0", code)
        self.assertIn("bottom = 12.0", code)
        self.assertIn("position = 4", code)

    def test_button_without_border_uses_ua_outset(self):
        code, _ = self.convert(
            "<body><button class='ghost'>Sign in</button></body>",
            ".ghost {width: 92px; height: 40px; font-size: 14px}")
        self.assertIn("borderSideLeft = 2.0", code)
        self.assertIn("borderTopColor = 0x545454FF", code)
        self.assertIn("borderBottomColor = 0x000000FF", code)

    def test_button_without_font_family_uses_system_sans(self):
        code, _ = self.convert(
            "<body><button class='ghost'>Sign in</button></body>",
            ".ghost {width: 92px; height: 40px; font-size: 14px}")
        self.assertIn("fontFamily = 3", code)
        explicit, _ = self.convert(
            "<body><button class='ghost'>Sign in</button></body>",
            ".ghost {width: 92px; height: 40px; font: 600 14px Inter}")
        self.assertNotIn("fontFamily = 3", explicit)

    def test_inline_svg_resolves_parent_percent_size(self):
        code, _ = self.convert(
            "<body><button class='icon'><svg viewBox='0 0 24 24'><path d='M4 4 L20 20'/></svg></button></body>",
            ".icon {width: 38px; height: 38px; padding: 9px; border: 0; display: flex}"
            ".icon svg {width: 100%; height: 100%}")
        self.assertIn("width = 20.0, height = 20.0", code)

    def test_hsl_colours_reach_nodes_and_gradients(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {width: 40px; height: 20px; background: hsl(210 50% 40%)}")
        self.assertIn("fillColor = 0x336699FF", code)
        gradient, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {width: 40px; height: 20px; background: linear-gradient(90deg,"
            "hsl(0 100% 50%), hsl(240 100% 50%))}")
        self.assertIn("gradientA = 0xFF0000FF", gradient)
        self.assertIn("gradientB = 0x0000FFFF", gradient)

    def test_absolute_css_length_units(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {width: 1in; height: 72pt; margin: 6pc}")
        self.assertIn("width = 96.0", code)
        self.assertIn("height = 96.0", code)
        self.assertIn("paddingTop = 96.0", code)
        self.assertIn("marginLeft = 96.0", code)

    def test_modern_rgb_colours_and_alpha(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {width: 40px; height: 20px; background: rgb(100% 0% 0% / 50%)}")
        self.assertIn("fillColor = 0xFF000080", code)

    def test_input_placeholder_is_not_the_value(self):
        code, _ = self.convert(
            "<body><input placeholder='Name'></body>",
            "body{margin:0}")
        self.assertIn('input("", key = "input-2"', code)
        self.assertIn('placeholderText = "Name"', code)

    def test_password_input_is_secure(self):
        code, _ = self.convert(
            "<body><input type='password'></body>",
            "body{margin:0}")
        self.assertIn("secure = true", code)

    def test_checkbox_is_a_stateful_control(self):
        code, report = self.convert(
            "<body><input type='checkbox'></body>",
            "body{margin:0}")
        self.assertIn("let mut checked0 := false", code)
        self.assertIn("checked0 = !checked0", code)
        self.assertIn('role = "checkbox"', code)
        self.assertNotIn('<input type="checkbox">', report)

    def test_filled_svg_skips_the_stroke_decoration(self):
        code, _ = self.convert(
            "<body><svg viewBox='0 0 24 24'><path d='M0 0h24v24z' fill='currentColor'/></svg></body>",
            "body{margin:0}")
        match = re.search(r'path = "([^"]+\.svg)"', code)
        self.assertIsNotNone(match)
        asset = (Path(__file__).resolve().parents[2] / match.group(1)).read_text(encoding="utf-8")
        self.assertNotIn('stroke-width="1.7"', asset)
        self.assertIn('fill="#', asset)

    def test_stroke_svg_keeps_the_decoration(self):
        code, _ = self.convert(
            "<body><svg viewBox='0 0 24 24' fill='none'><path d='M0 0h24v24z' stroke='currentColor'/></svg></body>",
            "body{margin:0}")
        match = re.search(r'path = "([^"]+\.svg)"', code)
        self.assertIsNotNone(match)
        asset = (Path(__file__).resolve().parents[2] / match.group(1)).read_text(encoding="utf-8")
        self.assertIn('stroke-width="1.7"', asset)

    def test_disabled_form_controls_are_marked(self):
        code, _ = self.convert(
            "<body><button disabled>Save</button><input disabled>"
            "<button aria-disabled='true'>Later</button></body>",
            "body{margin:0}")
        self.assertEqual(code.count("disabled = true"), 3)

    def test_html_title_becomes_tooltip(self):
        code, _ = self.convert(
            "<body><div title='More detail'>Note</div></body>",
            "body{margin:0}")
        self.assertIn('tooltip = "More detail"', code)

    def test_focus_visible_style_reaches_input(self):
        code, _ = self.convert(
            "<body><input class='f' aria-label='Name'></body>",
            "body{margin:0} .f:focus-visible{background:#123456;border-color:#abcdef}")
        self.assertIn("focusVisibleFillColor = 0x123456FF", code)
        self.assertIn("focusVisibleBorderColor = 0xABCDEFFF", code)
        self.assertNotIn("focusFillColor = ", code)

    def test_disabled_opacity_is_applied(self):
        code, _ = self.convert(
            "<body><button class='b' disabled>Save</button></body>",
            "body{margin:0} .b:disabled{opacity:.5;background:#777;color:#ddd;border:2px solid #333}")
        self.assertIn("disabled = true", code)
        self.assertIn("opacity = 0.5", code)
        self.assertIn("fillColor = 0x777777FF", code)
        self.assertIn("textColor = 0xDDDDDDFF", code)

    def test_structural_roles_and_explicit_override(self):
        code, _ = self.convert(
            "<body><nav aria-label='Primary'><ul><li>One</li></ul></nav><main>Two</main>"
            "<div role='presentation'>Decorative</div></body>",
            "body{margin:0} nav,main,ul{display:block}")
        self.assertIn('label = "Primary"', code)
        for role in ("navigation", "list", "listitem", "main", "presentation"):
            self.assertIn(f'role = "{role}"', code)

    def test_heading_and_link_roles(self):
        code, _ = self.convert(
            "<body><h1>Title</h1><a href='https://example.com'>Example</a></body>",
            "body{margin:0}")
        self.assertIn('role = "heading"', code)
        self.assertIn('role = "link"', code)

    def test_image_border_is_applied(self):
        source = Path(tempfile.mkdtemp()) / "source"
        source.mkdir()
        (source / "index.html").write_text(
            "<html><body><img src='pic.svg' alt='Logo'></body></html>", encoding="utf-8")
        (source / "style.css").write_text(
            "body{margin:0} img{width:16px;height:16px;border:2px solid #123456}", encoding="utf-8")
        (source / "pic.svg").write_text(
            "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'>"
            "<rect width='16' height='16' fill='#000'/></svg>", encoding="utf-8")
        out = source.parent / "out"
        converter = web.Converter(source, out, 100, 100)
        converter.convert()
        code = (out / "app.kes").read_text(encoding="utf-8")
        self.assertIn("borderWidth = 2.0", code)
        self.assertIn("borderColor = 0x123456FF", code)

    def test_image_opacity_is_applied(self):
        source = Path(tempfile.mkdtemp()) / "source"
        source.mkdir()
        (source / "index.html").write_text(
            "<html><body><img src='pic.svg' alt='Logo' style='opacity:.4'></body></html>",
            encoding="utf-8")
        (source / "style.css").write_text("body{margin:0} img{width:16px;height:16px}", encoding="utf-8")
        (source / "pic.svg").write_text(
            "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'>"
            "<rect width='16' height='16' fill='#000'/></svg>", encoding="utf-8")
        out = source.parent / "out"
        converter = web.Converter(source, out, 100, 100)
        converter.convert()
        code = (out / "app.kes").read_text(encoding="utf-8")
        self.assertIn("opacity = 0.40", code)

    def test_decorative_images_are_hidden_from_accessibility(self):
        source = Path(tempfile.mkdtemp()) / "source"
        source.mkdir()
        (source / "index.html").write_text(
            "<html><body><img src='pic.svg' alt=''>"
            "<svg viewBox='0 0 24 24' aria-hidden='true'><path d='M0 0h24v24z' fill='currentColor'/></svg>"
            "</body></html>", encoding="utf-8")
        (source / "style.css").write_text("body{margin:0} img{width:16px;height:16px}", encoding="utf-8")
        (source / "pic.svg").write_text(
            "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'>"
            "<rect width='16' height='16' fill='#000'/></svg>", encoding="utf-8")
        out = source.parent / "out"
        converter = web.Converter(source, out, 100, 100)
        converter.convert()
        code = (out / "app.kes").read_text(encoding="utf-8")
        self.assertNotIn('role = "image"', code)

    def test_image_alt_text_reaches_accessibility(self):
        source = Path(tempfile.mkdtemp()) / "source"
        source.mkdir()
        (source / "index.html").write_text(
            "<html><body><img src='pic.svg' alt='Company logo'></body></html>", encoding="utf-8")
        (source / "style.css").write_text("body{margin:0} img{width:16px;height:16px}", encoding="utf-8")
        (source / "pic.svg").write_text(
            "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'>"
            "<rect width='16' height='16' fill='#000'/></svg>", encoding="utf-8")
        out = source.parent / "out"
        converter = web.Converter(source, out, 100, 100)
        converter.convert()
        code = (out / "app.kes").read_text(encoding="utf-8")
        self.assertIn('role = "image"', code)
        self.assertIn('label = "Company logo"', code)

    def test_input_label_is_separate_from_placeholder(self):
        code, _ = self.convert(
            "<body><input aria-label='Email address' placeholder='you@example.com'></body>",
            "body{margin:0}")
        self.assertIn('label = "Email address"', code)
        self.assertIn('placeholderText = "you@example.com"', code)

    def test_bare_input_uses_ua_box(self):
        code, _ = self.convert(
            "<body><input></body>",
            "body{margin:0}")
        self.assertIn("fillColor = 0xFFFFFFFF", code)
        self.assertIn("borderColor = 0x7D7D7DFF", code)
        self.assertIn("fontFamily = 3", code)
        self.assertIn("width = 146.7", code)

    def test_percentage_radius_uses_border_box(self):
        code, _ = self.convert(
            "<body><div class='avatar'>AC</div></body>",
            ".avatar {width: 40px; height: 40px; margin: 8px; border-radius: 50%; background: #6366f1}")
        self.assertIn("radius = 20.0", code)
        self.assertIn("paddingTop = 8.0", code)
        self.assertIn("marginLeft = 8.0", code)

    def test_corner_radius_shorthand(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {width: 64px; height: 44px; background:#38bdf8; "
            "border-radius: 18px 4px 12px 0}")
        self.assertIn("radiusTL = 18.0", code)
        self.assertIn("radiusTR = 4.0", code)
        self.assertIn("radiusBL = 0.0", code)
        self.assertIn("radiusBR = 12.0", code)

    def test_relative_position_offset(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {position: relative; left: 5px; top: 3px;}")
        self.assertIn("position = 3", code)
        self.assertIn("left = 5.0", code)
        self.assertIn("top = 3.0", code)

    def test_absolute_translate_shifts_position(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {position: absolute; left: 10px; top: 20px; transform: translate(5px, 7px);}")
        self.assertIn("left = 15.0", code)
        self.assertIn("top = 27.0", code)

    def test_translate_y_axis(self):
        code, _ = self.convert(
            "<body><div class='box'></div></body>",
            ".box {position: absolute; top: 20px; transform: translateY(7px);}")
        self.assertIn("top = 27.0", code)

    def test_text_transform_is_applied(self):
        code, _ = self.convert("<body><p class='upper'>hello</p></body>",
                                ".upper {text-transform: uppercase;}")
        self.assertIn("HELLO", code)

    def test_text_transform_inherits(self):
        code, _ = self.convert("<body><section class='upper'><p>hello</p></section></body>",
                                ".upper {text-transform: uppercase;}")
        self.assertIn("HELLO", code)

    def test_drag_and_drop_is_reported_not_silently_approximated(self):
        _code, report = self.convert("<body><div draggable=\"true\" ondragstart=\"x\">drag</div></body>")
        self.assertIn("drag and drop is not translated", report)

    def test_preformatted_text_and_inline_spacing_survive_parsing(self):
        code, report = self.convert("<body><pre>a  b\n\tc</pre><p><span>Hello</span><span>world</span></p></body>")
        self.assertIn('a  b\\n\\tc', code)
        self.assertIn('whiteSpace = 3', code)
        self.assertIn('Helloworld', code)
        self.assertNotIn('Hello world', code)
        self.assertNotIn('<pre>', report)

    def test_css_whitespace_inherits_and_preserves_nbsp(self):
        code, report = self.convert("<body><section><p>a  b\nc&nbsp;d</p></section></body>",
                                    "section { white-space: pre-wrap; color: #123456; font-size: 20px; }")
        self.assertIn('a  b\\nc\u00a0d', code)
        self.assertIn('whiteSpace = 4', code)
        self.assertIn('textColor = 0x123456FF', code)
        self.assertIn('size = 20.0', code)
        self.assertNotIn('white-space |', report)

    def test_collapsing_keeps_nonbreaking_space(self):
        code, _ = self.convert("<body><p>a&nbsp;&nbsp;b</p></body>")
        self.assertIn('a\u00a0\u00a0b', code)

    def test_unsupported_whitespace_reports_source_line(self):
        _, report = self.convert("<body><p>text</p></body>",
                                  "p {\n  color: red;\n  white-space: banana;\n}")
        self.assertIn('white-space: banana', report)
        self.assertIn('| style.css | 3 |', report)

    def test_gradient_angles_share_one_css_to_native_mapping(self):
        for css, expected in [("0deg", 0), ("45deg", 45), ("90deg", 90),
                              ("135deg", 135), ("180deg", 180), ("270deg", 270),
                              ("-45deg", 315), ("to right", 90), ("to bottom", 180)]:
            with self.subTest(css=css):
                code, _ = self.convert('<body><section>Card</section><button>Go</button></body>',
                    f'section, button {{ background: linear-gradient({css}, #112233, #445566); }}')
                self.assertEqual(code.count(f'gradientAngle = {expected:.1f}'), 2)

    def test_gap_only_affects_flex_containers(self):
        code, _ = self.convert('<body><section><p>A</p><p>B</p></section></body>',
                              'body {display: flex; gap: 3px;} section {gap: 99px;}')
        self.assertIn('gap = 3.0', code)
        self.assertNotIn('gap = 99.0', code)

    def test_default_headings_and_weight_keywords_reach_native_nodes(self):
        code, report = self.convert('<body><h1>Heading</h1><p>Body</p><span>Strong</span></body>',
                                   'p {font-weight: normal;} span {font-weight: bold;}')
        # The heading keeps its node weight; the bold span is a weight on its own text span.
        self.assertEqual(code.count('fontWeight = 700'), 1)
        self.assertIn('textSpan(0, 6, weight = 700)', code)
        self.assertIn('fontWeight = 400', code)
        self.assertNotIn('font-weight |', report)

    def test_ua_block_defaults_follow_the_html_stylesheet(self):
        code, _ = self.convert(
            "<body><h2>Title</h2><p>Text</p><ul><li>Item</li></ul><blockquote>Quote</blockquote></body>", "")
        self.assertIn("size = 24.0", code)          # h2 is 1.5em of the 16px text
        self.assertIn("marginBottom = 19.9", code)  # h2 margins are 0.83em of its own 24px
        self.assertIn("paddingTop = 19.9", code)    # that top margin collapses into the body's 8px
        self.assertEqual(code.count("marginBottom = 16.0"), 2)  # paragraph and list: 1em below
        self.assertIn("paddingLeft = 40.0", code)   # list indent
        self.assertIn("marginLeft = 40.0", code)    # quote sides
        self.assertIn("marginRight = 40.0", code)
        self.assertIn("paddingBottom = 16.0", code)  # the quote's bottom margin collapses into the body

    def test_a_later_border_shorthand_clears_an_earlier_side_border(self):
        code, _ = self.convert(
            "<body><div class='a'>A</div></body>",
            "body{margin:0}.a{border-bottom:3px solid #000;border:0}")
        self.assertNotIn("borderSideBottom", code)
        code, _ = self.convert(
            "<body><div class='a'>A</div></body>",
            "body{margin:0}*{border:0}.a{border-bottom:3px solid #000}")
        self.assertIn("borderSideBottom = 3.0", code)

    def test_a_later_longhand_overrides_a_universal_reset(self):
        code, _ = self.convert(
            "<body><div class='a'>A</div><div class='b'>B</div></body>",
            "*{margin:0;padding:0}.a{margin-bottom:10px;padding-top:4px}")
        self.assertIn("marginBottom = 10.0", code)
        self.assertIn("paddingTop = 4.0", code)
        self.assertNotIn("marginTop", code)

    def test_a_later_shorthand_replaces_an_earlier_longhand(self):
        code, _ = self.convert(
            "<body><div class='a'>A</div><div class='b'>B</div></body>",
            "body{margin:0;padding:0}.a{margin-bottom:10px;padding-top:4px}.a{margin:0;padding:0}")
        self.assertNotIn("marginBottom", code)
        self.assertNotIn("paddingTop", code)

    def test_relative_weight_is_resolved_before_inheritance(self):
        code, _ = self.convert('<body><section><span>Strong</span></section></body>',
                              'body {font-weight: 300;} section {font-weight: bolder;}')
        self.assertIn('fontWeight = 400', code)
        self.assertNotIn('fontWeight = 700', code)

    def test_flex_direction_and_shrink_follow_css_formatting_context(self):
        code, _ = self.convert('<body><section><button>A</button><button style="flex-shrink:0">B</button></section></body>',
                              'section {display:flex; width:100px;} button {width:80px;}')
        self.assertIn('row(', code)
        self.assertIn('shrink = 1', code)
        self.assertIn('shrink = 0', code)
        self.assertEqual(web.flex_shrink(web.Style({"flex": "1 0 auto"})), 0)
        self.assertEqual(web.flex_shrink(web.Style({"flex": "none"})), 0)

    def test_automatic_minimum_is_for_non_scrollable_column_flex_items(self):
        code, report = self.convert('<body><section>A</section><div>B</div><main>C</main></body>',
            'body {display:flex; flex-direction:column;} div {overflow-y:auto;} main {min-height:0;}')
        self.assertEqual(code.count('minHeight = -1'), 1)
        self.assertNotIn('min-height |', report)

    def test_explicit_minimum_and_centered_text_do_not_force_width(self):
        code, _ = self.convert('<body><section><h1>Title</h1><p>Text</p></section></body>',
            'section {display:flex; flex-direction:column; align-items:center; min-height:24px;}')
        self.assertIn('minHeight = 24', code)
        self.assertNotIn('width = 800', code)

    def test_shadow_offsets_preserve_unitless_zero_and_transparent_color(self):
        self.assertEqual(web.shadow(web.Style({'box-shadow':'0 20px 60px #6366f133'})),
                         (0x6366F133, 0, 20, 60, 0))
        self.assertEqual(web.shadow(web.Style({'box-shadow':'0 0 12px #0000'})), (0, 0, 0, 12, 0))

    def test_emitted_source_map_tracks_sibling_identity_deterministically(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text('<body><div>A</div><div id="second">B</div></body>')
            web.Converter(source, out, 800, 600).convert()
            first = (out / "MAP.json").read_bytes()
            web.Converter(source, out, 800, 600).convert()
            self.assertEqual((out / "MAP.json").read_bytes(), first)
            import json
            mapping = json.loads(first)
            second = next(node for node in mapping if node["key"] == "second")
            self.assertEqual(second["selector"], 'body:nth-of-type(1) > div:nth-of-type(2)')

    def test_empty_leaf_keeps_opacity(self):
        code, _ = self.convert(
            "<body><div class='t'></div></body>",
            ".t{width:60px;height:30px;background:#22c55e;opacity:.45}")
        self.assertIn("opacity = 0.4500", code)

    def test_radial_gradient_keeps_all_stops(self):
        code, _ = self.convert(
            "<body><div class='r'></div></body>",
            ".r{width:60px;height:40px;background:radial-gradient(circle at 30% 40%,#f59e0b,#7c3aed 70%,#0f172a)}")
        self.assertIn("gradientMode = 2", code)
        self.assertIn("gradientA = 0xF59E0BFF", code)
        self.assertIn("gradientC = 0x7C3AEDFF", code)
        self.assertIn("gradientB = 0x0F172AFF", code)

    def test_percentage_gap(self):
        code, _ = self.convert(
            "<body><div class='row'><div class='cell'></div></div></body>",
            "body{padding:0}.row{display:flex;width:200px;height:80px;gap:10% 5%}"
            ".cell{width:90px;height:20px}")
        self.assertIn("rowGap = 8.0", code)
        self.assertIn("columnGap = 10.0", code)

    def test_percentage_flex_basis(self):
        code, _ = self.convert(
            "<body><div class='row'><div class='cell'></div></div></body>",
            "body{padding:0}.row{display:flex;width:200px;height:30px}.cell{flex:0 0 30%;height:20px}")
        self.assertIn("flexBasis = 60.0", code)

    def test_percentage_padding_and_margin(self):
        code, _ = self.convert(
            "<body><div class='p'></div></body>",
            "body{padding:0}.p{width:50%;padding:5%;margin-left:10%;height:20px;background:#222}")
        self.assertIn("width = 400.0", code)
        self.assertIn("padding = 40.0", code)
        self.assertIn("marginLeft = 80.0", code)

    def test_percentage_min_max_sizes(self):
        code, _ = self.convert(
            "<body><div class='m'></div></body>",
            "body{padding:0}.m{width:200px;max-width:50%;min-height:10%;height:20px}")
        self.assertIn("maxWidth = 400", code)
        self.assertIn("minHeight = 60", code)

    def test_box_sizing_emits_content_box(self):
        code, _ = self.convert(
            "<body><div class='box'><div class='inner'></div></div></body>",
            "body{padding:0}.box{width:100px;height:40px;padding:8px;border:4px solid #222}"
            ".inner{width:100%;height:12px;background:#eab308}")
        self.assertIn("boxSizing = 1", code)
        self.assertIn("width = 100.0", code)
        code, _ = self.convert(
            "<body><div class='box'><div class='inner'></div></div></body>",
            "body{padding:0}.box{width:100px;height:40px;padding:8px;border:4px solid #222;box-sizing:border-box}"
            ".inner{width:100%;height:12px;background:#eab308}")
        self.assertNotIn("boxSizing = 1, width = 100.0", code)
        self.assertIn("width = 76.0", code)

    def test_percentage_height_uses_parent_content_box(self):
        code, _ = self.convert(
            "<body><div class='h'></div></body>",
            "body{padding:14px;height:100%}.h{width:40px;height:10%;background:#222}")
        self.assertIn("height = 57.2", code)

    def test_flex_wrap_defaults_to_stretch_align_content(self):
        code, _ = self.convert(
            "<body><div class='w'><div class='c'></div><div class='c'></div><div class='c'></div></div></body>",
            "body{display:flex;flex-wrap:wrap;width:260px;height:300px;gap:12px}"
            ".w{display:flex;flex-wrap:wrap;width:200px;height:200px;gap:8px}"
            ".c{width:90px;height:40px}")
        self.assertIn("alignContent = 4", code)

    def test_double_border_style_on_empty_box(self):
        code, _ = self.convert(
            "<body><div class='d'></div></body>",
            ".d{width:40px;height:20px;background:#111;border:9px double #f472b6}")
        self.assertIn("borderStyle = 3", code)

    def test_double_outline_style(self):
        code, _ = self.convert(
            "<body><div class='d'></div></body>",
            ".d{width:40px;height:20px;background:#111;outline:9px double #f472b6}")
        self.assertIn("outlineStyle = 3", code)

    def test_implemented_properties_are_not_reported_unsupported(self):
        _, report = self.convert(
            "<body><div class='g'><div class='c'></div></div></body>",
            "*{box-sizing:border-box}.g{display:grid;grid-template-columns:1fr 1fr}"
            ".c{grid-column:span 2;border-bottom:2px dotted #fff;"
            "transition:opacity 200ms cubic-bezier(0.2,0.8,0.2,1)}")
        self.assertIn("Unsupported: 0", report)

    def test_object_position_keyword_order(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "pic.svg").write_text('<svg xmlns="http://www.w3.org/2000/svg" width="40" height="80"></svg>')
        (source / "index.html").write_text('<body><img src="pic.svg"></body>')
        (source / "style.css").write_text("img{width:40px;height:40px;object-fit:cover;object-position:top right}")
        web.Converter(source, out, 800, 600).convert()
        code = (out / "app.kes").read_text()
        self.assertIn("objectPositionX = 1.0000", code)
        self.assertIn("objectPositionY = 0.0000", code)

    def test_object_fit_none_and_scale_down(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "pic.svg").write_text('<svg xmlns="http://www.w3.org/2000/svg" width="40" height="80"></svg>')
        (source / "index.html").write_text(
            '<body><img class="n" src="pic.svg"><img class="s" src="pic.svg"></body>')
        (source / "style.css").write_text(
            ".n{width:120px;height:60px;object-fit:none;background:#e2e8f0}"
            ".s{width:120px;height:120px;object-fit:scale-down;background:#e2e8f0}")
        web.Converter(source, out, 800, 600).convert()
        code = (out / "app.kes").read_text()
        self.assertIn("fit = 3", code)
        self.assertIn("fit = 4", code)
        self.assertIn("fillColor = 0xE2E8F0FF", code)

    def test_modern_color_functions(self):
        self.assertEqual(web.parse_color("hwb(120 20% 20%)"), 0x33CC33FF)
        self.assertEqual(web.parse_color("oklab(0.62796 0.22486 0.12585)"), 0xFF0000FF)
        self.assertEqual(web.parse_color("oklch(0.62796 0.25768 29.23)"), 0xFF0000FF)
        self.assertEqual(web.parse_color("oklch(0.62796 0.25768 29.23 / 50%)") & 0xFF, 128)
        self.assertEqual(web.parse_color("lab(54.29% 80.8049 69.8910)"), 0xFF0000FF)
        self.assertEqual(web.parse_color("lch(54.29% 106.84 40.86)"), 0xFF0000FF)
        self.assertEqual(web.parse_color("color(srgb 1 0 0)"), 0xFF0000FF)
        self.assertEqual(web.parse_color("color(display-p3 1 0 0)"), 0xFF0000FF)
        self.assertEqual(web.parse_color("color(srgb 0 0.5 0 / 50%)"), 0x00800080)
        self.assertEqual(web.parse_color("color-mix(in srgb, red 50%, blue)"), 0x800080FF)
        self.assertEqual(web.parse_color("color-mix(in srgb, white 20%, black)"), 0x333333FF)
        self.assertEqual(web.parse_color("color-mix(in srgb, transparent, red 50%)"), 0xFF000080)
        self.assertEqual(web.parse_color("light-dark(white, black)"), 0xFFFFFFFF)
        self.assertEqual(web.parse_color("light-dark(rgb(10, 20, 30), #fff)"), 0x0A141EFF)

    def test_full_css_named_palette(self):
        code, _ = self.convert(
            "<body><div class='n'></div></body>",
            ".n{width:20px;height:20px;background:orange;border:2px solid lightgray;color:rebeccapurple}")
        self.assertIn("fillColor = 0xFFA500FF", code)
        self.assertIn("borderColor = 0xD3D3D3FF", code)

    def test_flex_reverse_directions(self):
        code, _ = self.convert(
            "<body><div class='r'><div></div></div></body>",
            ".r{display:flex;flex-direction:row-reverse;width:100px}.r div{width:10px;height:10px}")
        self.assertIn("reverse = true", code)
        code, _ = self.convert(
            "<body><div class='r'><div></div></div></body>",
            ".r{display:flex;flex-direction:column-reverse;height:100px}.r div{width:10px;height:10px}")
        self.assertIn("reverse = true", code)

    def test_place_self_shorthand(self):
        code, _ = self.convert(
            "<body><div class='g'><div class='b'></div></div></body>",
            ".g{display:grid;grid-template-columns:1fr 1fr;width:200px}"
            ".b{width:20px;height:20px;place-self:center end}")
        self.assertIn("justify = 3", code)
        self.assertIn("alignSelf = 2", code)

    def test_calc_lengths_and_shorthand(self):
        code, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:calc(100% - 20px);height:calc(50% + 10px);"
            "padding:calc(2px + 3px);background:#123456}")
        self.assertIn("width = 780.0", code)
        self.assertIn("height = 310.0", code)
        self.assertIn("padding = 5.0", code)

    def test_percentage_radius_uses_ellipse(self):
        code, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:80px;height:40px;border-radius:50%;background:#22c55e}")
        self.assertIn("radiusPercentX = 0.5000", code)
        self.assertIn("radiusPercentY = 0.5000", code)
        self.assertNotIn("radius = 20.0", code)


    def test_auto_horizontal_margins_center_blocks(self):
        code, _ = self.convert(
            "<body><div class='p'><div class='c'>x</div><div class='r'>y</div></div></body>",
            ".p{width:300px;height:100px;background:#000}"
            ".c{width:100px;margin:0 auto;background:#fff}"
            ".r{width:100px;margin-left:auto;background:#fff}")
        self.assertIn("alignSelf = 2", code)
        self.assertIn("alignSelf = 3", code)
        self.assertNotIn("auto-spacer", code)
        code, _ = self.convert(
            "<body><div class='g'><div>x</div></div></body>",
            ".g{display:flex;width:200px}.g div{width:60px;margin:0 auto;background:#fff}")
        self.assertEqual(code.count("auto-spacer"), 2)

    def test_calc_flex_basis(self):
        code, _ = self.convert(
            "<body><div class='g'><div>x</div></div></body>",
            ".g{display:flex;width:200px}"
            ".g div{flex:1 0 calc(50% - 10px);background:#fff}")
        self.assertIn("flexBasis = 90.0", code)
        self.assertIn("grow = 1.0", code)

    def test_gradient_corner_direction_and_center(self):
        code, _ = self.convert(
            "<body><div class='a'></div><div class='b'></div></body>",
            ".a{width:120px;height:90px;background:linear-gradient(to bottom right,#fff,#000)}"
            ".b{width:120px;height:90px;background:radial-gradient(circle at top right,#f97316,#7c2d12)}")
        self.assertIn("gradientAngle = 143.1", code)
        self.assertIn("gradientCenterX = 1.0000", code)
        self.assertIn("gradientCenterY = 0.0000", code)
        code, _ = self.convert(
            "<body><div class='c'></div></body>",
            ".c{width:120px;height:90px;background:"
            "linear-gradient(to bottom right,#ef4444 0%,#22c55e 50%,#3b82f6 100%)}")
        self.assertIn("gradientAngle = 143.1", code)
        code, _ = self.convert(
            "<body><div class='e'></div><div class='c'></div></body>",
            ".e{width:120px;height:90px;background:radial-gradient(#fbbf24,#0f172a)}"
            ".c{width:120px;height:90px;background:radial-gradient(circle,#fbbf24,#0f172a)}")
        self.assertEqual(code.count("gradientRadialEllipse = 1"), 1)
        code, _ = self.convert(
            "<body><div class='n'></div><div class='f'></div></body>",
            ".n{width:120px;height:90px;background:radial-gradient(closest-side,#fff,#000)}"
            ".f{width:120px;height:90px;background:radial-gradient(farthest-side,#fff,#000)}")
        self.assertIn("gradientRadialSize = 1", code)
        self.assertIn("gradientRadialSize = 3", code)

    def test_media_min_width_resolves_for_viewport(self):
        for width, expected in ((300, "width = 80.0"), (800, "width = 120.0")):
            with tempfile.TemporaryDirectory() as temp:
                source, out = Path(temp) / "source", Path(temp) / "out"
                source.mkdir()
                (source / "index.html").write_text(
                    "<body><div class='b'><div>x</div></div></body>", encoding="utf-8")
                (source / "style.css").write_text(
                    ".b{width:80px;height:20px;background:#f00}"
                    "@media (min-width:600px){.b{width:120px;background:#00f}}",
                    encoding="utf-8")
                web.Converter(source, out, width, 100).convert()
                code = (out / "app.kes").read_text()
                self.assertIn(expected, code)
        for width, expected in ((300, "width = 100.0"), (390, "width = 60.0")):
            with tempfile.TemporaryDirectory() as temp:
                source, out = Path(temp) / "source", Path(temp) / "out"
                source.mkdir()
                (source / "index.html").write_text(
                    "<body><div class='b'><div>x</div></div></body>", encoding="utf-8")
                (source / "style.css").write_text(
                    ".b{width:60px;height:20px;background:#f00}"
                    "@media (300px <= width <= 320px){.b{width:100px;background:#0f0}}",
                    encoding="utf-8")
                web.Converter(source, out, width, 100).convert()
                code = (out / "app.kes").read_text()
                self.assertIn(expected, code)

    def test_individual_transform_properties(self):
        code, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#fff;"
            "translate:10px 5px;scale:1.5;rotate:45deg}")
        self.assertIn("offsetX = 10.0", code)
        self.assertIn("offsetY = 5.0", code)
        self.assertIn("visualScale = 1.5000", code)
        self.assertIn("rotate = 45.000000", code)
        code, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:20px;height:20px;background:#fff;rotate:100grad}")
        self.assertIn("rotate = 90.000000", code)
        code, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:20px;height:20px;background:#fff;transform:translate3d(10px,5px,0)}")
        self.assertIn("offsetX = 10.0", code)
        self.assertIn("offsetY = 5.0", code)

    def test_visibility_hides_nonempty_container(self):
        code, _ = self.convert(
            "<body><div class='h'><div class='c'></div></div></body>",
            ".h{width:80px;height:70px;background:#ef4444;visibility:hidden}"
            ".c{width:20px;height:20px;background:#38bdf8}")
        self.assertIn("opacity = 0.00", code)

    def test_font_shorthand_beats_inherited_size(self):
        code, _ = self.convert(
            "<body><p class='a'>x</p></body>",
            "body{font-size:12px}.a{font:20px Inter,sans-serif}")
        self.assertIn("size = 20.0", code)

    def test_logical_properties_expand_for_ltr(self):
        code, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{inline-size:120px;block-size:20px;background:#22c55e;"
            "padding-inline:6px;padding-block:2px;margin-inline:auto;"
            "border-inline:2px solid #0f172a}")
        self.assertIn("width = 120.0", code)
        self.assertIn("height = 20.0", code)
        self.assertIn("paddingLeft = 6.0", code)
        self.assertIn("paddingTop = 2.0", code)
        self.assertIn("alignSelf = 2", code)
        self.assertIn("borderSideLeft = 2.0", code)
        self.assertIn("borderSideRight = 2.0", code)
        code, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:20px;height:20px;background:#fff;"
            "border-inline-start:4px solid #f472b6;border-block-end:1px solid rgb(56,189,248)}")
        self.assertIn("borderSideLeft = 4.0", code)
        self.assertIn("borderLeftColor = 0xF472B6FF", code)
        self.assertIn("borderSideBottom = 1.0", code)
        self.assertIn("borderBottomColor = 0x38BDF8FF", code)

    def test_current_color_resolves_for_background_and_border(self):
        code, _ = self.convert(
            "<body><div class='p'><div class='c'>x</div></div></body>",
            ".p{color:#ef4444}"
            ".c{width:20px;height:20px;background:currentColor;border:1px solid currentColor}")
        self.assertIn("fillColor = 0xEF4444FF", code)
        self.assertIn("borderColor = 0xEF4444FF", code)

    def test_calc_and_percent_insets(self):
        code, _ = self.convert(
            "<body><div class='p'><div class='c'></div></div></body>",
            ".p{position:relative;width:300px;height:100px;background:#000}"
            ".c{position:absolute;left:calc(50% - 10px);top:25%;"
            "width:20px;height:20px;background:#fff}")
        self.assertIn("left = 140.0", code)
        self.assertIn("top = 25.0", code)

    def test_calc_translate(self):
        code, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:100px;height:50px;background:#123456;"
            "transform:translate(calc(50% - 10px), 5px)}")
        self.assertIn("offsetX = 40.0", code)
        self.assertIn("offsetY = 5.0", code)

    def test_calc_gap_and_radius(self):
        code, _ = self.convert(
            "<body><div class='b'></div><div class='g'><div></div><div></div></div></body>",
            ".b{width:20px;height:20px;border-radius:calc(2px + 3px);background:#123456}"
            ".g{display:flex;gap:calc(4px + 2px);width:100px}.g div{width:10px;height:10px;background:#fff}")
        self.assertIn("radius = 5.0", code)
        self.assertIn("gap = 6.0", code)

    def test_grid_item_justification(self):
        code, _ = self.convert(
            "<body><div class='g'><div class='a'></div><div class='b'></div></div></body>",
            ".g{display:grid;grid-template-columns:1fr 1fr;width:200px;justify-items:center}"
            ".a{width:20px;height:20px}.b{width:20px;height:20px;justify-self:end}")
        self.assertIn("justify = 2", code)
        self.assertIn("justify = 3", code)

    def test_inset_shorthand_sets_all_edges(self):
        code, _ = self.convert(
            "<body><div class='o'></div></body>",
            ".o{position:absolute;inset:10px 20px 30px 40px;width:50px;height:20px;background:#111}")
        self.assertIn("left = 40.0", code)
        self.assertIn("right = 20.0", code)
        self.assertIn("top = 10.0", code)
        self.assertIn("bottom = 30.0", code)

    def test_font_relative_text_lengths(self):
        code, _ = self.convert(
            "<body><p class='s'>Spacing</p></body>",
            ".s{font-size:20px;word-spacing:0.5em;text-indent:1.5rem}")
        self.assertIn("wordSpacing = 10.00", code)
        self.assertIn("textIndent = 24.00", code)

    def test_text_shadow_is_emitted(self):
        code, _ = self.convert(
            "<body><p class='s'>Shadow</p></body>",
            ".s{font-size:20px;color:#fff;text-shadow:0 2px 4px rgba(0,0,0,.5)}")
        self.assertIn("textShadowColor = 0x00000080", code)
        self.assertIn("textShadowY = 2.00", code)
        self.assertIn("textShadowBlur = 4.00", code)

    def test_visibility_hidden_keeps_layout(self):
        code, _ = self.convert(
            "<body><div class='h'></div></body>",
            ".h{width:40px;height:20px;background:#ef4444;visibility:hidden}")
        self.assertIn("opacity = 0.00", code)
        self.assertIn("width = 40.0", code)

    def test_transform_transition_leaves_layout_and_basis_snapped(self):
        code, _ = self.convert(
            "<body><div class='t'></div></body>",
            ".t{width:40px;height:20px;background:#111;transition:transform 200ms}"
            ".t:hover{transform:translateX(10px)}")
        self.assertIn("transitionLayout = false", code)
        self.assertNotIn("transitionTransform = false", code)
        self.assertIn("transitionBasis = false", code)

    def test_flex_basis_transition_animates_only_basis(self):
        code, _ = self.convert(
            "<body><div class='t'></div></body>",
            ".t{width:40px;height:20px;background:#111;flex-basis:40px;transition:flex-basis 200ms}"
            ".t:hover{flex-basis:80px}")
        self.assertIn("hoverFlexBasis = 80.0", code)
        self.assertNotIn("transitionBasis = false", code)
        self.assertIn("transitionLayout = false", code)
        self.assertIn("transitionTransform = false", code)

    def test_width_transition_does_not_animate_rotation(self):
        code, _ = self.convert(
            "<body><div class='t'></div></body>",
            ".t{width:40px;height:20px;background:#111;transition:width 200ms}"
            ".t:hover{width:60px;transform:rotate(12deg)}")
        self.assertNotIn("transitionLayout = false", code)
        self.assertIn("transitionTransform = false", code)
        self.assertIn("transitionBasis = false", code)

    def test_min_width_transition_enables_layout(self):
        code, _ = self.convert(
            "<body><div class='t'></div></body>",
            ".t{width:40px;height:20px;background:#111;min-width:10px;transition:min-width 200ms}"
            ".t:hover{min-width:30px}")
        self.assertNotIn("transitionLayout = false", code)

    def test_steps_transition(self):
        code, _ = self.convert(
            "<body><div class='t'></div></body>",
            ".t{width:40px;height:20px;background:#111;"
            "transition:opacity 200ms steps(4, jump-both)}.t:hover{opacity:.5}")
        self.assertIn("transitionEasing = 9", code)
        self.assertIn("transitionSteps = 4", code)
        self.assertIn("transitionStepsJump = 3", code)

    def test_custom_cubic_bezier_transition(self):
        code, _ = self.convert(
            "<body><div class='t'></div></body>",
            ".t{width:40px;height:20px;background:#111;"
            "transition:opacity 200ms cubic-bezier(0.2, 0.8, 0.2, 1)}"
            ".t:hover{opacity:.5}")
        self.assertIn("transitionEasing = 8", code)
        self.assertIn("transitionBezierX1 = 0.2000", code)
        self.assertIn("transitionBezierY2 = 1.0000", code)

    def test_input_keeps_italic(self):
        code, _ = self.convert(
            "<body><input class='i' value='x'></body>",
            ".i{width:100px;height:30px;font-style:italic}")
        self.assertIn("italic = true", code)

    def test_button_label_keeps_italic(self):
        code, _ = self.convert(
            "<body><button class='b'>Go</button></body>",
            ".b{width:80px;height:30px;font-style:italic;background:#111;color:#fff}")
        self.assertIn("italic = true", code)

    def test_italic_font_style_is_emitted(self):
        code, _ = self.convert(
            "<body><p class='i'>Italic</p></body>",
            ".i{font-style:italic;font-size:20px;color:#111}")
        self.assertIn("italic = true", code)

    def test_empty_box_keeps_outline(self):
        code, _ = self.convert(
            "<body><div class='o'></div></body>",
            ".o{width:40px;height:20px;background:#111;outline:3px solid #38bdf8;outline-offset:2px}")
        self.assertIn("outlineWidth = 3.00", code)
        self.assertIn("outlineColor = 0x38BDF8FF", code)
        self.assertIn("outlineOffset = 2.00", code)

class TransitionScoping(unittest.TestCase):
    def test_fill_is_only_animated_when_declared(self):
        self.assertTrue(web.transition_covers_fill(web.Style({'transition': 'background-color 200ms'})))
        self.assertTrue(web.transition_covers_fill(web.Style({'transition': 'all 200ms'})))
        self.assertFalse(web.transition_covers_fill(web.Style({'transition': 'width 200ms'})))
        self.assertFalse(web.transition_covers_fill(web.Style({'transition': 'border-color 200ms'})))
        self.assertFalse(web.transition_covers_fill(web.Style({'transition-property': 'color'})))
        self.assertTrue(web.transition_covers(web.Style({'transition': 'opacity 200ms'}), ("opacity",)))
        self.assertFalse(web.transition_covers(web.Style({'transition': 'width 200ms'}), ("opacity",)))
        self.assertTrue(web.transition_covers(web.Style({'transition': 'border-radius 200ms'}), ("border-radius", "radius")))
        self.assertFalse(web.transition_covers(web.Style({'transition': 'opacity 200ms'}), ("border-radius", "radius")))
        self.assertTrue(web.transition_covers(web.Style({'transition': 'width 200ms'}), ("width", "transform")))
        self.assertFalse(web.transition_covers(web.Style({'transition': 'opacity 200ms'}), ("width", "transform")))
        self.assertTrue(web.transition_covers(web.Style({'transition': 'box-shadow 200ms'}), ("box-shadow", "shadow")))
        self.assertFalse(web.transition_covers(web.Style({'transition': 'width 200ms'}), ("box-shadow", "shadow")))


class TransformOrigin(unittest.TestCase):
    def test_origin_reaches_generated_node(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='o'>x</div></body>")
            (source / "style.css").write_text(".o {transform: rotate(20deg); transform-origin: 0% 0%;}")
            web.Converter(source, out, 400, 200).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("transformOriginX = 0.0000", code)
            self.assertIn("transformOriginY = 0.0000", code)
            (source / "style.css").write_text(".o {transform: rotate(20deg); transform-origin: 10px 5px;}")
            web.Converter(source, out, 400, 200).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("transformOriginXPx = 10.0", code)
            self.assertIn("transformOriginYPx = 5.0", code)
            (source / "style.css").write_text(".o {transform: rotate(20deg); transform-origin: 10px 25%;}")
            web.Converter(source, out, 400, 200).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("transformOriginXPx = 10.0", code)
            self.assertIn("transformOriginY = 0.2500", code)

    def test_live_conversion_binds_transform_and_origin(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div id='box'>x</div><script>document.getElementById('box')</script></body>")
            (source / "style.css").write_text("#box {width:20px;height:20px;transform:rotate(10deg)}")
            root = Path(__file__).resolve().parents[2]
            result = subprocess.run(
                [sys.executable, str(root / "tools/web2kui/web2kui.py"), str(source),
                 "-o", str(out), "--width", "400", "--height", "200", "--live"],
                cwd=root, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertEqual(result.returncode, 0, result.stdout)
            code = (out / "app.kes").read_text()
            self.assertIn('"transform", 31', code)
            self.assertIn('"transform-origin", 154', code)
            self.assertIn('"cursor", 74', code)

    def test_nth_expressions(self):
        parser = web.TreeParser()
        parser.feed("<body><div>1</div><div>2</div><div>3</div><div>4</div></body>")
        body = parser.root.children[0]
        items = [child for child in body.children if isinstance(child, web.Element)]
        self.assertTrue(web.selector_matches(items[0], "div:nth-child(odd)"))
        self.assertFalse(web.selector_matches(items[1], "div:nth-child(odd)"))
        self.assertTrue(web.selector_matches(items[1], "div:nth-child(even)"))
        self.assertTrue(web.selector_matches(items[2], "div:nth-child(2n+1)"))
        self.assertFalse(web.selector_matches(items[3], "div:nth-child(2n+1)"))
        self.assertTrue(web.selector_matches(items[1], "div:nth-of-type(2n)"))
        self.assertTrue(web.selector_matches(items[-1], "div:nth-last-child(1)"))
        self.assertTrue(web.selector_matches(items[-1], "div:nth-last-of-type(odd)"))
        self.assertFalse(web.selector_matches(items[0], "div:only-child"))

    def test_has_relative_selectors(self):
        parser = web.TreeParser()
        parser.feed("<body><section><div class='card'><span class='badge'>b</span></div>"
                    "<div class='plain'></div></section></body>")
        section = parser.root.children[0].children[0]
        card = [child for child in section.children if isinstance(child, web.Element)][0]
        self.assertTrue(web.selector_matches(card, ".card:has(> .badge)"))
        self.assertTrue(web.selector_matches(card, ".card:has(.badge)"))
        self.assertFalse(web.selector_matches(card, ".card:has(> .missing)"))
        self.assertTrue(web.selector_matches(card, ":has(+ .plain)"))
        self.assertFalse(web.selector_matches(card, ":has(+ .missing)"))

    def test_is_and_where_selectors(self):
        parser = web.TreeParser()
        parser.feed("<body><div class='alpha'>x</div></body>")
        body = parser.root.children[0]
        element = [child for child in body.children if isinstance(child, web.Element)][0]
        self.assertTrue(web.selector_matches(element, "div:is(.alpha, .beta)"))
        self.assertFalse(web.selector_matches(element, "div:is(.beta, .gamma)"))
        self.assertTrue(web.selector_matches(element, "div:where(.alpha)"))
        self.assertFalse(web.selector_matches(element, "div:where(.beta)"))

    def test_link_and_visited_selectors(self):
        parser = web.TreeParser()
        parser.feed("<body><a href='https://example.com'>x</a></body>")
        body = parser.root.children[0]
        anchor = [child for child in body.children if isinstance(child, web.Element)][0]
        self.assertTrue(web.selector_matches(anchor, "a:link"))
        self.assertFalse(web.selector_matches(anchor, "a:visited"))

    def test_cascade_layers(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><span>a</span></body>")
            (source / "style.css").write_text(
                "@layer base, components;"
                "@layer base {span {color: #ff0000;}}"
                "@layer components {span {color: #00ff00;}}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("0x00FF00FF", code)
            self.assertNotIn("0xFF0000FF", code)
            (source / "style.css").write_text(
                "@layer base, components;"
                "@layer base {span {color: #ff0000 !important;}}"
                "@layer components {span {color: #00ff00;}}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("0xFF0000FF", code)
            self.assertNotIn("0x00FF00FF", code)

    def test_important_cascade(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><span class='x' style='color:#0000ff'>a</span></body>")
            (source / "style.css").write_text(
                "span {color: #ff0000 !important;} .x {color: #00ff00;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("0xFF0000FF", code)
            self.assertNotIn("0x00FF00FF", code)

    def test_scoped_custom_properties(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='card'><span class='inside'>in</span></div>"
                "<span class='outside'>out</span></body>")
            (source / "style.css").write_text(
                ":root {--tone: #ff0000;} .card {--tone: #00ff00;}"
                ".inside {color: var(--tone);} .outside {color: var(--tone);}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("0x00FF00FF", code)
            self.assertIn("0xFF0000FF", code)

    def test_multiple_and_inset_shadows(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='card'><span>x</span></div></body>")
            (source / "style.css").write_text(
                ".card {width: 80px; height: 40px; box-shadow: 0 2px 4px #000000, 0 0 0 2px #ffffff inset;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("shadowColor = ", code)
            self.assertIn("shadow2Color = ", code)
            self.assertIn("shadow2Inset = true", code)

    def test_scroll_containers_keep_their_own_offsets(self):
        for live in (False, True):
            with self.subTest(live=live), tempfile.TemporaryDirectory() as temp:
                source, out = Path(temp) / "source", Path(temp) / "out"
                source.mkdir()
                (source / "index.html").write_text(
                    "<body><div class='s'><p>tall content</p><p>more</p></div>"
                    "<script>document.body.dataset.ready='1'</script></body>")
                (source / "style.css").write_text(".s {overflow-y: auto; height: 60px;}")
                root = Path(__file__).resolve().parents[2]
                command = [sys.executable, str(root / "tools/web2kui/web2kui.py"), str(source),
                           "-o", str(out), "--width", "200", "--height", "100"]
                if live:
                    command.append("--live")
                result = subprocess.run(command, cwd=root, text=True,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                self.assertEqual(result.returncode, 0, result.stdout)
                code = (out / "app.kes").read_text(encoding="utf-8")
                keys = re.search(r'let scrollKeys := \["([^"]+)"\]', code)
                self.assertIsNotNone(keys, code)
                key = keys.group(1)
                self.assertIn(f'key = "{key}"', code)
                self.assertIn(f'scrollY = offsets.y("{key}")', code)
                self.assertIn(f'scrollX = offsets.x("{key}")', code)
                self.assertIn("import kui.scroll.{ScrollOffsets}", code)
                self.assertIn("let mut scrollOffsets := ScrollOffsets()", code)
                self.assertIn("public function view(offsets : ScrollOffsets) : Node", code)
                self.assertIn("render(app, view(scrollOffsets))", code)
                self.assertIn("    scrollOffsets.clamp(app, scrollKeys)\n", code)
                self.assertIn("scrollOffsets.wheel(app, scrollKeys, -eventDy(app) * 48.0, eventDx(app) * 48.0)", code)
                self.assertNotIn("scrollLimit", code)
                self.assertNotIn("hScrollOffset", code)

    def test_pages_without_scroll_containers_get_no_scroll_code(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><p>short</p><script>document.body.dataset.ready='1'</script></body>")
            root = Path(__file__).resolve().parents[2]
            result = subprocess.run(
                [sys.executable, str(root / "tools/web2kui/web2kui.py"), str(source),
                 "-o", str(out), "--width", "200", "--height", "100"],
                cwd=root, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertEqual(result.returncode, 0, result.stdout)
            code = (out / "app.kes").read_text(encoding="utf-8")
            for name in ("scrollKeys", "scrollOffsets", "ScrollOffsets", "scrollLimit", "wheel(", "clamp(", "eventDy"):
                self.assertNotIn(name, code)
            self.assertIn("public function view() : Node", code)
            self.assertIn("render(app, view())", code)

    def test_horizontal_scroll_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='s'><span>wide content</span></div><script>document.body.dataset.ready='1'</script></body>")
            (source / "style.css").write_text(
                ".s {overflow-x: auto; width: 80px;} span {white-space: nowrap;}")
            root = Path(__file__).resolve().parents[2]
            result = subprocess.run(
                [sys.executable, str(root / "tools/web2kui/web2kui.py"), str(source),
                 "-o", str(out), "--width", "200", "--height", "100", "--live"],
                cwd=root, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertEqual(result.returncode, 0, result.stdout)
            code = (out / "app.kes").read_text()
            self.assertIn('scrollX = offsets.x("', code)
            self.assertIn("eventDx(app)", code)
            self.assertNotIn("unsafe", code)
            self.assertNotIn("kui_", code)
            self.assertNotIn("import c", code)
            self.assertIn("scrollOffsets.wheel(app, scrollKeys, -eventDy(app) * 48.0, eventDx(app) * 48.0)", code)
            self.assertNotIn("hScrollOffset", code)

    def test_vertical_wheel_moves_content_the_way_the_wheel_turns(self):
        # SDL reports a wheel turn away from the user as a positive dy, which scrolls the content up, so the
        # offset falls. The chat app does the same (apps/chat/app.kes).
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='s'><p>tall content</p><p>more</p><p>and more</p></div>"
                "<script>document.body.dataset.ready='1'</script></body>")
            (source / "style.css").write_text(".s {overflow-y: auto; height: 40px;} p {height: 30px;}")
            root = Path(__file__).resolve().parents[2]
            result = subprocess.run(
                [sys.executable, str(root / "tools/web2kui/web2kui.py"), str(source),
                 "-o", str(out), "--width", "200", "--height", "100", "--live"],
                cwd=root, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertEqual(result.returncode, 0, result.stdout)
            code = (out / "app.kes").read_text()
            self.assertIn("scrollOffsets.wheel(app, scrollKeys, -eventDy(app) * 48.0", code)
            self.assertNotIn("scrollOffsets.wheel(app, scrollKeys, eventDy(app)", code)

    def test_nested_and_sibling_containers_each_get_their_own_key(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='outer'><div class='inner'><p>inner text</p><p>more</p></div>"
                "<p>outer text</p></div><div class='side'><p>side text</p><p>more</p></div>"
                "<script>document.body.dataset.ready='1'</script></body>")
            (source / "style.css").write_text(
                ".outer {overflow-y: auto; height: 80px;} .inner {overflow-y: auto; height: 40px;} "
                ".side {overflow-y: auto; height: 40px;}")
            root = Path(__file__).resolve().parents[2]
            result = subprocess.run(
                [sys.executable, str(root / "tools/web2kui/web2kui.py"), str(source),
                 "-o", str(out), "--width", "200", "--height", "200", "--live"],
                cwd=root, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertEqual(result.returncode, 0, result.stdout)
            code = (out / "app.kes").read_text(encoding="utf-8")
            listed = re.search(r"let scrollKeys := \[([^\]]+)\]", code)
            self.assertIsNotNone(listed, code)
            keys = re.findall(r'"([^"]+)"', listed.group(1))
            self.assertEqual(len(keys), 3, code)
            self.assertEqual(len(set(keys)), 3, code)
            for key in keys:
                self.assertIn(f'scrollY = offsets.y("{key}")', code)

    def test_wrapping_modes_are_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><p class='a'>longword</p><p class='b'>x</p></body>")
            (source / "style.css").write_text(
                ".a {overflow-wrap: anywhere;} .b {word-break: break-all;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("overflowWrap = 2", code)
            self.assertIn("wordBreak = 1", code)

    def test_two_value_gap_uses_axis_gap(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='row'><span>a</span><span>b</span></div>"
                "<div class='col'><span>c</span><span>d</span></div></body>")
            (source / "style.css").write_text(
                ".row {display:flex; gap: 4px 20px;} .col {display:flex; flex-direction:column; gap: 4px 20px;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("rowGap = 4.0", code)
            self.assertIn("columnGap = 20.0", code)

    def test_border_style_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='d'>x</div></body>")
            (source / "style.css").write_text(".d {border: 2px dashed #ffffff; width: 40px; height: 20px;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("borderStyle = 2", code)
            (source / "style.css").write_text(".d {border: 6px double #ffffff; width: 40px; height: 20px;}")
            web.Converter(source, out, 200, 100).convert()
            self.assertIn("borderStyle = 3", (out / "app.kes").read_text())

    def test_side_border_styles_are_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='s'></div></body>")
            (source / "style.css").write_text(
                ".s {width:40px;height:20px;border-left:4px solid #ef4444;"
                "border-bottom:6px dotted #22d3ee;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("borderBottomStyle = 1", code)
            self.assertNotIn("borderLeftStyle = 1", code)

    def test_max_size_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='m'>x</div></body>")
            (source / "style.css").write_text(".m {max-width: 120px; max-height: 80px;}")
            web.Converter(source, out, 400, 200).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("maxWidth = 120", code)
            self.assertIn("maxHeight = 80", code)

    def test_outline_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='o'>x</div></body>")
            (source / "style.css").write_text(
                ".o {outline: 2px dashed #f59e0b; outline-offset: 3px; width: 40px; height: 20px;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("outlineWidth = 2.00", code)
            self.assertIn("outlineOffset = 3.00", code)
            self.assertIn("outlineColor = 0xF59E0BFF", code)
            self.assertIn("outlineStyle = 2", code)

    def test_text_indent_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><p class='i'>indented</p></body>")
            (source / "style.css").write_text(".i {text-indent: 12px;}")
            web.Converter(source, out, 200, 100).convert()
            self.assertIn("textIndent = 12.00", (out / "app.kes").read_text())

    def test_word_spacing_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><p class='w'>two words</p></body>")
            (source / "style.css").write_text(".w {word-spacing: 4px;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("wordSpacing = 4.00", code)

    def test_text_decoration_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><p class='u'>under</p><p class='s'>strike</p></body>")
            (source / "style.css").write_text(
                ".u {text-decoration: underline; text-decoration-color: #ff0000; text-decoration-thickness: 3px; text-underline-offset: 2px;} .s {text-decoration-line: line-through; text-decoration-style: dashed;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("textDecoration = 1", code)
            self.assertIn("textDecoration = 2", code)
            self.assertIn("decorationColor = 0xFF0000FF", code)
            self.assertIn("decorationThickness = 3.00", code)
            self.assertIn("decorationOffset = 2.00", code)
            self.assertIn("decorationStyle = 2", code)

    def test_grid_auto_fit_columns(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='grid'><div>a</div><div>b</div><div>c</div></div></body>")
            (source / "style.css").write_text(
                ".grid {display: grid; grid-template-columns: repeat(auto-fit, minmax(100px, 1fr));}")
            web.Converter(source, out, 300, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("cell-0-2", code)

    def test_grid_column_start_places_item(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='grid'><div class='wide'>wide</div><div>narrow</div></div></body>")
            (source / "style.css").write_text(
                ".grid {display: grid; grid-template-columns: repeat(3, 1fr);}"
                ".wide {grid-column: 2 / span 2;}")
            web.Converter(source, out, 300, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("grow = 2.0", code)
            self.assertIn("grow = 1.0", code)

    def test_grid_column_span_grows_item(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='grid'><div class='wide'>wide</div><div>narrow</div></div></body>")
            (source / "style.css").write_text(
                ".grid {display: grid; grid-template-columns: repeat(3, 1fr);}"
                ".wide {grid-column: span 2;}")
            web.Converter(source, out, 300, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("grow = 2.0", code)
            self.assertIn("grow = 1.0", code)

    def test_wrapped_flex_item_keeps_intrinsic_min_height(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='wrap'><div class='chip'></div><div class='chip'></div><div class='chip'></div></div></body>")
            (source / "style.css").write_text(
                "body {display:flex; flex-direction:column; height:100%;}"
                ".wrap {display:flex; flex-flow:row wrap; width:300px; gap:10px;}"
                ".chip {width:120px; height:28px;}")
            web.Converter(source, out, 420, 260).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("minHeight = 66", code)

    def test_flex_flow_shorthand(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='f'><span>a</span><span>b</span></div></body>")
            (source / "style.css").write_text(".f {display: flex; flex-flow: row wrap;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("flexWrap = 1", code)

    def test_flex_order_reorders_children(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='row'><span class='a'>first</span><span class='b'>second</span></div></body>")
            (source / "style.css").write_text(
                ".row {display: flex;} .a {order: 2;} .b {order: 1;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertLess(code.index('"second"'), code.index('"first"'))
            (source / "index.html").write_text(
                "<body><div class='row'><span class='a'>first</span><span class='b'>second</span></div>"
                "<script>document.body.dataset.ready='1'</script></body>")
            root = Path(__file__).resolve().parents[2]
            live_out = Path(temp) / "live"
            result = subprocess.run(
                [sys.executable, str(root / "tools/web2kui/web2kui.py"), str(source),
                 "-o", str(live_out), "--width", "200", "--height", "100", "--live"],
                cwd=root, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertEqual(result.returncode, 0, result.stdout)
            live = (live_out / "app.kes").read_text()
            self.assertLess(live.index("second"), live.index("first"))

    def test_flex_wrap_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='row'><span>a</span><span>b</span></div></body>")
            (source / "style.css").write_text(".row {display:flex; flex-wrap: wrap;} span {width:80px;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("flexWrap = 1", code)

    def test_flex_basis_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='row'><div class='a'>a</div><div class='b'>b</div></div></body>")
            (source / "style.css").write_text(
                ".row {display: flex;} .a {flex: 1 1 120px;} .b {flex-basis: 80px;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("flexBasis = 120.0", code)
            self.assertIn("flexBasis = 80.0", code)

    def test_attribute_selector_operators(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div data-kind='alpha-one'>one</div><div data-kind='beta two'>two</div></body>")
            (source / "style.css").write_text(
                "div[data-kind^='alpha'][data-kind$='one'] {background: #ff0000;} div[data-kind~='two'] {background: #00ff00;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("0xFF0000FF", code)
            self.assertIn("0x00FF00FF", code)

    def test_structural_pseudo_classes(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='empty'></div><div class='filled'><span>s</span></div></body>")
            (source / "style.css").write_text(
                "div:empty {background: #ff0000;} div:nth-of-type(2) {color: #0000ff;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("0xFF0000FF", code)
            self.assertIn("0x0000FFFF", code)

    def test_not_selector_lists(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text(
                "<body><div class='keep'>k</div><div class='drop'>d</div><div class='other'>o</div></body>")
            (source / "style.css").write_text(
                "div:not(.drop, .other) {color: #ff0000;} div {color: #00ff00;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("0xFF0000FF", code)
            self.assertIn("0x00FF00FF", code)

    def test_z_index_is_emitted(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='under'>x</div><div class='over'>y</div></body>")
            (source / "style.css").write_text(
                ".under {position: absolute; z-index: 1;} .over {position: absolute; z-index: 5;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("zIndex = 1", code)
            self.assertIn("zIndex = 5", code)

    def test_viewport_relative_lengths(self):
        web.set_length_viewport(200, 100)
        self.assertEqual(web.parse_length("50vw"), 100.0)
        self.assertEqual(web.parse_length("10vh"), 10.0)
        self.assertEqual(web.parse_length("10vmin"), 10.0)
        self.assertEqual(web.parse_length("10vmax"), 20.0)
        self.assertEqual(web.parse_length("2ch"), 16.0)
        web.set_length_font_context(20.0, 30.0)
        self.assertEqual(web.parse_length("2lh"), 60.0)
        self.assertEqual(web.parse_length("2cap"), 28.0)
        self.assertEqual(web.parse_length("2ic"), 40.0)
        self.assertEqual(web.parse_length("50cqw"), 100.0)
        self.assertEqual(web.parse_length("50cqh"), 50.0)
        self.assertEqual(web.parse_length("min(50vw, 60px)"), 60.0)
        self.assertEqual(web.parse_length("max(50vw, 60px)"), 100.0)
        self.assertEqual(web.parse_length("clamp(10px, 50vw, 80px)"), 80.0)

    def test_custom_cursor_asset_is_copied(self):
        from PIL import Image
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            Image.new("RGBA", (8, 8), (255, 0, 0, 255)).save(source / "cursor.png")
            (source / "index.html").write_text("<body><div class='c'>x</div></body>")
            (source / "style.css").write_text(
                ".c {cursor: url('cursor.png') 2 3, pointer;}")
            web.Converter(source, out, 200, 100).convert()
            code = (out / "app.kes").read_text()
            self.assertIn("cursorImage = ", code)
            self.assertIn("cursorHotspotX = 2.0", code)
            self.assertIn("cursorHotspotY = 3.0", code)
            self.assertTrue(any((out / "assets").glob("*.png")))
            root = Path(__file__).resolve().parents[2]
            live_out = Path(temp) / "live"
            result = subprocess.run(
                [sys.executable, str(root / "tools/web2kui/web2kui.py"), str(source),
                 "-o", str(live_out), "--width", "200", "--height", "100", "--live"],
                cwd=root, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertEqual(result.returncode, 0, result.stdout)
            live = (live_out / "app.kes").read_text()
            self.assertIn('"cursor", "url(', live)
            self.assertIn("assets/", live)

    def test_cursor_keywords_map_to_native_codes(self):
        with tempfile.TemporaryDirectory() as temp:
            source, out = Path(temp) / "source", Path(temp) / "out"
            source.mkdir()
            (source / "index.html").write_text("<body><div class='c'>x</div></body>")
            (source / "style.css").write_text(".c {cursor: wait;}")
            web.Converter(source, out, 200, 100).convert()
            self.assertIn("cursor = 10", (out / "app.kes").read_text())
            (source / "style.css").write_text(".c {cursor: none;}")
            web.Converter(source, out, 200, 100).convert()
            self.assertIn("cursor = 20", (out / "app.kes").read_text())

    def test_keyword_and_percentage_origins(self):
        self.assertEqual(web.transform_origin(web.Style({'transform-origin': 'left top'})), (0.0, 0.0))
        self.assertEqual(web.transform_origin(web.Style({'transform-origin': 'bottom right'})), (1.0, 1.0))
        self.assertEqual(web.transform_origin(web.Style({'transform-origin': '25% 75%'})), (0.25, 0.75))
        self.assertIsNone(web.transform_origin(web.Style({'transform-origin': '10px 20px'})))
        self.assertEqual(web.transform_origin_px(web.Style({'transform-origin': '10px 20px'})), (10.0, 20.0))
        self.assertIsNone(web.transform_origin_px(web.Style({'transform-origin': '25% 75%'})))
        self.assertEqual(web.transform_origin_axes(web.Style({'transform-origin': '10px 25%'})),
                         ((10.0, True), (0.25, False)))


class FloatPlacement(unittest.TestCase):
    """Floats become absolute children; the text after them wraps around their margin boxes."""
    BASE_CSS = (".wrap{width:272px}.float{width:88px;height:72px}"
                ".copy{margin:0;font-size:12px;line-height:18px}")

    def convert(self, html, css=""):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(source, out, 800, 600).convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    def test_left_float_insets_the_paragraph_beside_it(self):
        code, _ = self.convert(
            "<body><section class='wrap'><div class='float left'></div><p class='copy'>beside</p></section></body>",
            self.BASE_CSS + ".left{float:left;margin-right:10px}")
        self.assertIn("left = 0.0, top = 0.0", code)
        self.assertIn("wrapFloats = [98.0, 72.0, 0.0, 0.0]", code)
        self.assertIn("position = 3", code)

    def test_right_float_insets_the_right_side(self):
        code, _ = self.convert(
            "<body><section class='wrap'><div class='float right'></div><p class='copy'>beside</p></section></body>",
            self.BASE_CSS + ".right{float:right;margin-left:10px}")
        float_line = next(line for line in code.splitlines() if "width = 88.0" in line)
        self.assertIn("right = 0.0", float_line)
        self.assertIn("top = 0.0", float_line)
        self.assertNotIn("left = ", float_line)
        self.assertIn("wrapFloats = [0.0, 0.0, 98.0, 72.0]", code)

    def test_second_float_on_one_side_stacks_past_the_first(self):
        code, _ = self.convert(
            "<body><section class='wrap'><div class='float a'></div><div class='float b'></div>"
            "<p class='copy'>beside</p></section></body>",
            self.BASE_CSS + ".a,.b{float:left;margin-right:10px}")
        self.assertIn("left = 0.0, top = 0.0", code)
        self.assertIn("left = 98.0, top = 0.0", code)
        self.assertIn("wrapFloats = [196.0, 72.0, 0.0, 0.0]", code)

    def test_container_padding_offsets_the_float_and_keeps_the_inset(self):
        code, _ = self.convert(
            "<body><section class='wrap'><div class='float left'></div><p class='copy'>beside</p></section></body>",
            ".wrap{width:244px;padding:14px}.float{width:88px;height:72px}"
            ".copy{margin:0;font-size:12px;line-height:18px}"
            ".left{float:left;margin-right:10px}")
        self.assertIn("left = 14.0, top = 14.0", code)
        self.assertIn("wrapFloats = [98.0, 72.0, 0.0, 0.0]", code)

    def test_clear_moves_the_next_block_below_the_float(self):
        css = self.BASE_CSS + ".left{float:left;margin-right:10px}.gap{height:10px}"
        cleared, _ = self.convert(
            "<body><section class='wrap'><div class='float left'></div>"
            "<div class='gap clear'></div><p class='copy'>below</p></section></body>",
            css + ".clear{clear:both}")
        self.assertNotIn("wrapFloats", cleared)
        uncleared, _ = self.convert(
            "<body><section class='wrap'><div class='float left'></div>"
            "<div class='gap'></div><p class='copy'>below</p></section></body>", css)
        self.assertIn("wrapFloats = [98.0, 62.0, 0.0, 0.0]", uncleared)

    def test_float_after_text_of_unknown_height_is_placed_at_the_top_and_reported(self):
        code, report = self.convert(
            "<body><section class='wrap'><p class='copy'>intro</p><div class='float left'></div></section></body>",
            self.BASE_CSS + ".left{float:left;margin-right:10px}")
        self.assertIn("left = 0.0, top = 0.0", code)
        self.assertIn("approximated", report)

    def test_hidden_float_takes_no_space_and_wraps_nothing(self):
        code, _ = self.convert(
            "<body><section class='wrap'><div class='float left' hidden></div><p class='copy'>plain</p></section></body>",
            self.BASE_CSS + ".left{float:left;margin-right:10px}")
        self.assertNotIn("wrapFloats", code)

    def test_float_inside_a_flex_container_is_reported_as_ignored(self):
        code, report = self.convert(
            "<body><section class='wrap row'><div class='float left'></div><p class='copy'>flex</p></section></body>",
            self.BASE_CSS + ".row{display:flex}.left{float:left;margin-right:10px}")
        self.assertNotIn("wrapFloats", code)
        self.assertIn("a float inside a flex or grid container is laid out as an item", report)


class BackdropFilter(unittest.TestCase):
    """backdrop-filter blur and saturate reach the engine as box arguments."""
    BASE_CSS = ".panel{width:272px;height:190px;padding:16px;background:#e2e8f0;display:flex}"
    GLASS = ".glass{width:109px;height:120px;border-radius:10px;background:rgba(255,255,255,0.32)}"

    def convert(self, html, css=""):
        return FloatPlacement.convert(self, html, css)

    def test_blur_and_saturate_reach_the_box(self):
        code, _ = self.convert(
            "<body><div class='panel'><div class='glass blur'></div></div></body>",
            self.BASE_CSS + self.GLASS + ".blur{backdrop-filter:blur(6px) saturate(0.35)}")
        self.assertIn("backdropBlur = 6.0", code)
        self.assertIn("backdropSaturate = 0.35", code)

    def test_saturate_alone_sets_only_saturate(self):
        code, _ = self.convert(
            "<body><div class='panel'><div class='glass tint'></div></div></body>",
            self.BASE_CSS + self.GLASS + ".tint{backdrop-filter:saturate(180%)}")
        self.assertIn("backdropSaturate = 1.8", code)
        self.assertNotIn("backdropBlur", code)

    def test_blurs_add_in_quadrature(self):
        plan = web.parse_backdrop_filter("blur(3px) blur(4px)")
        self.assertAlmostEqual(plan.blur, 5.0)

    def test_unsupported_functions_are_reported(self):
        code, report = self.convert(
            "<body><div class='panel'><div class='glass dim'></div></div></body>",
            self.BASE_CSS + self.GLASS + ".dim{backdrop-filter:url(#lens)}")
        self.assertNotIn("backdropBlur", code)
        self.assertNotIn("backdropSaturate", code)
        self.assertNotIn("backdropMatrix", code)
        self.assertIn("url() has no engine equivalent", report)

    def test_colour_functions_compose_in_order(self):
        # brightness(1.2) then invert(1): the inversion of 1.2 c is 1 - 1.2 c.
        code, report = self.convert(
            "<body><div class='panel'><div class='glass'></div></div></body>",
            self.BASE_CSS + self.GLASS + ".glass{backdrop-filter:brightness(1.2) invert(1)}")
        self.assertIn("backdropMatrix = [-1.2, 0.0, 0.0, 0.0, -1.2, 0.0, 0.0, 0.0, -1.2, 1.0, 1.0, 1.0]", code)
        self.assertNotIn("has no engine equivalent", report)

    def test_grayscale_is_the_luminance_matrix(self):
        plan = web.parse_backdrop_filter("grayscale(100%)")
        self.assertEqual(plan.matrix[:3], [0.2126, 0.7152, 0.0722])
        self.assertEqual(plan.matrix[9:], [0.0, 0.0, 0.0])

    def test_opacity_adds_nothing_over_an_opaque_backdrop(self):
        plan = web.parse_backdrop_filter("opacity(50%)")
        self.assertIsNone(plan.matrix)
        self.assertEqual(plan.issues, [])

    def test_hue_rotate_accepts_each_angle_unit(self):
        self.assertAlmostEqual(web.parse_hue_angle("90deg"), 90.0)
        self.assertAlmostEqual(web.parse_hue_angle("0.25turn"), 90.0)
        self.assertAlmostEqual(web.parse_hue_angle("100grad"), 90.0)
        self.assertAlmostEqual(web.parse_hue_angle("1.5707963rad"), 90.0, places=4)
        self.assertIsNone(web.parse_hue_angle("45"))

    def test_negative_amounts_are_reported(self):
        plan = web.parse_backdrop_filter("brightness(-0.5)")
        self.assertEqual(plan.issues, ["brightness(-0.5) is not a valid amount"])

    def test_other_nodes_are_reported_not_converted(self):
        code, report = self.convert(
            "<body><p class='lens'>text</p></body>",
            ".lens{backdrop-filter:blur(4px)}")
        self.assertNotIn("backdropBlur", code)
        self.assertIn("only box, row and column nodes", report)

    def test_none_adds_nothing(self):
        code, _ = self.convert(
            "<body><div class='panel'><div class='glass'></div></div></body>",
            self.BASE_CSS + self.GLASS + ".glass{backdrop-filter:none}")
        self.assertNotIn("backdropBlur", code)
        self.assertNotIn("backdropSaturate", code)


class DrawOnDemand(unittest.TestCase):
    """A generated native app draws a frame only when something needs one."""

    def convert(self, html):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text("", encoding="utf-8")
        web.Converter(source, out, 800, 600).convert()
        return (out / "app.kes").read_text(encoding="utf-8")

    def test_loop_renders_on_redraw_animation_or_headless(self):
        code = self.convert("<body><p>Static</p></body>")
        self.assertIn("if redraw || animating(app) || headless(app) {", code)
        self.assertIn("let mut wait := if animating(app) || headless(app) then 16.0 else -1.0", code)
        self.assertIn("redraw = true", code)

    def test_session_import_names_headless(self):
        code = self.convert("<body><p>Static</p></body>")
        imports = code.split("\n", 1)[0]
        self.assertTrue(imports.startswith("import kui.session.{"))
        self.assertIn("headless", imports)


def roman_numeral_check(number):
    return web.roman_numeral(number, False)


class ConverterGapReports(unittest.TestCase):
    """Gaps the converter reports or fixes. Nothing here writes assets into the repository."""

    SPRITE = ("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
              "<symbol id='dot'><rect width='6' height='6' fill='#f00'/></symbol>"
              "<use href='#dot' x='10' y='10'/></svg>")

    def convert(self, html, css="", files=None, live=False):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        if "<body" not in html:
            # A bare fragment is a page body: the converter needs a body element.
            html = f"<!doctype html><html><body>{html}</body></html>"
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        for name, text in (files or {}).items():
            (source / name).write_text(text, encoding="utf-8")
        web.Converter(source, out, 800, 600, live=live).convert()
        return (out / "app.kes").read_text(encoding="utf-8"), (out / "REPORT.md").read_text(encoding="utf-8")

    def svg_root(self, text):
        parser = web.TreeParser()
        parser.feed(text)
        return next(child for child in parser.root.children
                    if isinstance(child, web.Element) and child.tag.lower() == "svg")

    def test_web_api_in_app_js_needs_a_bridge_for_static_output(self):
        _, report = self.convert("<body><p>x</p></body>", files={"app.js": "new WebSocket('ws://example.test/');\n"})
        self.assertIn("web API WebSocket needs a runtime bridge", report)

    def test_web_api_in_app_js_fails_at_runtime_for_live_output(self):
        _, report = self.convert("<body><p>x</p></body>",
                                 files={"app.js": "new WebSocket('ws://example.test/');\n"}, live=True)
        self.assertIn("web API WebSocket is not provided by the QuickJS host", report)

    def test_host_provided_web_apis_are_not_reported(self):
        _, report = self.convert("<body><p>x</p></body>",
                                 files={"app.js": "fetch('/api');\nnew XMLHttpRequest();\nnew TextEncoder();\n"})
        self.assertNotIn("web API fetch()", report)
        self.assertNotIn("web API XMLHttpRequest", report)
        self.assertNotIn("web API TextEncoder", report)

    def test_drag_file_picker_storage_and_worker_apis_are_reported(self):
        _, report = self.convert("<body><p>x</p></body>",
                                 files={"app.js": "el.addEventListener('drop', e => e.dataTransfer);\n"
                                                  "const picked = input.files;\n"
                                                  "indexedDB.open('db');\n"
                                                  "new Worker('w.js');\n"})
        self.assertIn("web API drag and drop (dataTransfer) needs a runtime bridge", report)
        self.assertIn("web API drag and drop events needs a runtime bridge", report)
        self.assertIn("web API file picker (input.files) needs a runtime bridge", report)
        self.assertIn("web API indexedDB needs a runtime bridge", report)
        self.assertIn("web API Worker needs a runtime bridge", report)

    def test_commented_web_api_and_member_names_are_not_reported(self):
        _, report = self.convert("<body><p>x</p></body>",
                                 files={"app.js": "// new WebSocket('ws://example.test/')\nconst location = [];\n"
                                                  "location.push(1);\n"})
        self.assertNotIn("web API WebSocket", report)
        self.assertNotIn("web API location", report)

    def test_input_type_drawn_as_text_is_reported(self):
        _, report = self.convert("<body><input type='date' value='2026-01-01'></body>")
        self.assertIn('<input type="date">', report)

    def test_style_and_script_text_do_not_leak_into_the_page(self):
        code, _ = self.convert("<body><style>.x{color:red}</style><script>var leak = 1;</script><p>Shown</p></body>")
        self.assertIn("Shown", code)
        self.assertNotIn("var leak", code)
        self.assertNotIn(".x{color:red}", code)

    def test_template_and_closed_dialog_are_hidden(self):
        code, _ = self.convert("<body><template><p>Hidden</p></template><dialog><p>Closed</p></dialog>"
                               "<p>Shown</p></body>")
        self.assertIn("Shown", code)
        self.assertNotIn("Hidden", code)
        self.assertNotIn("Closed", code)

    def test_closed_details_toggle_their_body(self):
        code, report = self.convert("<body><details><summary>Summary</summary><p>Body text</p></details></body>")
        self.assertIn("Summary", code)
        self.assertIn("Body text", code)
        self.assertIn("let mut detailsOpen0 := false", code)
        self.assertIn("if detailsOpen0 then [", code)
        self.assertIn("detailsOpen0 = !detailsOpen0", code)
        self.assertNotIn("<details>", report)

    def test_link_text_inside_a_paragraph_is_kept(self):
        code, _ = self.convert("<body><p>See <a href='#x'>the link</a> now</p></body>")
        self.assertIn("the link", code)

    def test_layered_gradient_with_a_repeating_layer_converts(self):
        code, _ = self.convert(
            "<body><div class='g'>Box</div></body>",
            ".g{width:100px;height:40px;background:linear-gradient(red,blue),"
            "repeating-linear-gradient(90deg,#000 0 5px,#fff 5px 10px)}")
        self.assertIn("Box", code)

    def test_css_imports_are_inlined_recursively(self):
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp)
            (base / "a.css").write_text('@import url("b.css");\n.a{color:red}', encoding="utf-8")
            (base / "b.css").write_text(".b{color:blue}", encoding="utf-8")
            text = web.inline_css_imports('@import url("a.css");', base, [])
        self.assertIn(".a{color:red}", text)
        self.assertIn(".b{color:blue}", text)

    def test_data_url_png_decodes_to_its_bytes(self):
        decoded = web.decode_data_image("data:image/png;base64,iVBORw0KGgo=")
        self.assertIsNotNone(decoded)
        suffix, payload = decoded
        self.assertEqual(suffix, ".png")
        self.assertEqual(payload, bytes.fromhex("89504e470d0a1a0a"))
        self.assertIsNone(web.decode_data_image("data:image/png,raw"))

    def test_font_inherit_is_not_an_unsupported_shorthand(self):
        _, report = self.convert("<body><div class='a'><div class='b'>Text</div></div></body>",
                                 ".a{font-family:serif;font-size:20px}.b{font:inherit}")
        self.assertNotIn("unsupported font shorthand", report)

    def test_translate_x_percent_uses_the_box_width(self):
        code, _ = self.convert("<body><div class='t'></div></body>",
                               ".t{width:100px;height:20px;transform:translateX(50%)}")
        self.assertIn("offsetX = 50.0", code)

    def test_sprite_symbol_is_inlined_at_its_offset_without_a_viewbox(self):
        root = self.svg_root(self.SPRITE)
        out = web.serialize_svg(root, "#000000", symbols=web.svg_symbol_table(root))
        self.assertNotIn("<symbol", out)
        self.assertIn('transform="translate(10 10)"', out)
        self.assertIn("<rect", out)

    def test_definitions_nanosvg_would_draw_are_not_emitted(self):
        root = self.svg_root("<svg viewBox='0 0 24 24'><mask id='m'><rect width='24' height='24' fill='#fff'/></mask>"
                             "<clipPath id='k'><rect width='12' height='12'/></clipPath>"
                             "<rect width='4' height='4'/></svg>")
        out = web.serialize_svg(root, "#000000", symbols={})
        self.assertNotIn("<mask", out)
        self.assertNotIn("<clipPath", out)
        self.assertNotIn('fill="#fff"', out)
        self.assertNotIn('width="12"', out)
        self.assertIn('<rect width="4" height="4"/>', out)

    def test_svg_gaps_are_reported_at_the_element_that_needs_them(self):
        root = self.svg_root("<svg viewBox='0 0 24 24'>"
                             "<defs><pattern id='pt'><rect width='2' height='2'/></pattern></defs>"
                             "<rect width='10' height='10' fill='url(#pt)' mask='url(#m)' clip-path='url(#k)'/>"
                             "<text x='0' y='23'>T</text><foreignObject width='4' height='4'><p>H</p></foreignObject>"
                             "<use href='#missing'/></svg>")
        rows = {row[2]: row[4] for row in web.svg_gap_rows(root, "icon.svg", {})}
        self.assertEqual(rows['mask="url(#m)"'], "unmasked")
        self.assertEqual(rows['clip-path="url(#k)"'], "unclipped")
        self.assertEqual(rows['fill="url(#pt)"'], "unpainted")
        self.assertEqual(rows["<text>"], "dropped")
        self.assertEqual(rows["<foreignobject>"], "skipped")
        self.assertEqual(rows['<use href="#missing">'], "dropped")

    def test_definition_only_sprite_is_hidden_without_a_report(self):
        code, report = self.convert("<body><svg><symbol id='a'><rect width='4' height='4'/></symbol></svg></body>")
        self.assertNotIn("image(", code)
        self.assertNotIn("hidden icon library", report)

    def test_icon_library_class_with_drawn_content_is_reported(self):
        _, report = self.convert("<body><svg class='icons'><rect width='4' height='4'/></svg></body>")
        self.assertIn("hidden icon library svg has drawn content", report)


    def test_external_link_sends_click_to_open_url(self):
        app, report = self.convert('<a href="https://example.com/docs">Docs</a>')
        self.assertIn('openUrl(app, "https://example.com/docs")', app)
        self.assertIn("eventMsgIs(app, 1001)?", app)
        self.assertIn('msg = 1001, role = "link"', app)
        self.assertNotIn("not clickable", report)

    def test_mail_link_opens_through_the_system(self):
        app, _ = self.convert('<a href="mailto:me@example.com">Mail</a>')
        self.assertIn('openUrl(app, "mailto:me@example.com")', app)

    def test_anchor_reveals_target_in_scroll_container(self):
        app, report = self.convert('<a href="#bottom">Jump</a><div style="height:100px;overflow:auto">'
                                   '<p>one</p><p id="bottom">bottom</p></div>')
        self.assertIn('scrollOffsets.reveal(app, scrollKeys, "bottom")', app)
        self.assertNotIn("is inert", report)

    def test_anchor_without_scroll_container_is_reported(self):
        app, report = self.convert('<a href="#top">Top</a><p id="top">x</p>')
        self.assertNotIn("scrollOffsets.reveal", app)
        self.assertIn("the page has no scroll container to move; the link is inert", report)

    def test_anchor_to_missing_id_is_reported(self):
        app, report = self.convert('<a href="#missing">x</a>')
        self.assertNotIn("eventMsgIs", app)
        self.assertIn("no element in this page has that id; the link is inert", report)

    def test_other_document_link_is_reported_and_inert(self):
        app, report = self.convert('<a href="other.html">Other</a>')
        self.assertNotIn("openUrl", app)
        self.assertIn("link target is not converted (another document, script or file URL); the link is inert",
                      report)

    def test_script_url_is_reported_and_inert(self):
        app, report = self.convert('<a href="javascript:void(0)">Run</a>')
        self.assertNotIn("openUrl", app)
        self.assertIn("link target is not converted", report)

    def test_anchor_without_href_is_not_a_link(self):
        app, report = self.convert('<a>plain</a>')
        self.assertNotIn('role = "link"', app)
        self.assertNotIn("is inert", report)

    def test_link_inside_paragraph_is_a_clickable_span(self):
        app, report = self.convert('<p>Read <a href="https://example.com">the docs</a>.</p>')
        self.assertIn("Read the docs.", app)
        self.assertIn("textSpan(5, 13, flags = SPAN_UNDERLINE, color = 0x0000EEFF, message = ", app)
        self.assertIn('openUrl(app, "https://example.com")', app)
        self.assertNotIn("not clickable", report)


    def test_undecodable_raster_is_reported(self):
        app, report = self.convert('<img src="bad.png" width="40" height="40">', files={"bad.png": "not a png"})
        self.assertIn("image bytes do not decode; the engine draws a placeholder", report)
        self.assertIn('path = "', app)


    def test_unordered_items_get_browser_default_markers(self):
        app, report = self.convert('<ul><li>one<ul><li>two<ul><li>three</li></ul></li></ul></li></ul>')
        self.assertIn('"\u2022"', app)
        self.assertIn('"\u25e6"', app)
        self.assertIn('"\u25aa"', app)
        self.assertIn('key = "', app)
        self.assertNotIn("marker style is not drawn", report)

    def test_ordered_items_number_from_start_and_value(self):
        app, _ = self.convert('<ol start="3"><li>a</li><li value="10">b</li><li>c</li></ol>')
        self.assertIn('"3."', app)
        self.assertIn('"10."', app)
        self.assertIn('"11."', app)

    def test_reversed_ordered_list_counts_down(self):
        app, _ = self.convert('<ol reversed><li>a</li><li>b</li><li>c</li></ol>')
        self.assertIn('"3."', app)
        self.assertIn('"2."', app)
        self.assertIn('"1."', app)

    def test_list_style_none_draws_no_marker(self):
        app, _ = self.convert('<ul style="list-style: none"><li>plain</li></ul>')
        self.assertNotIn('-marker"', app)
        self.assertNotIn("\u2022", app)

    def test_roman_and_alphabetic_styles(self):
        app, _ = self.convert('<ol style="list-style-type: upper-roman"><li>a</li><li>b</li><li>c</li>'
                              '<li>d</li></ol>')
        self.assertIn('"I."', app)
        self.assertIn('"IV."', app)
        self.assertEqual(roman_numeral_check(4), "iv")

    def test_unknown_list_style_is_reported(self):
        _, report = self.convert('<ul style="list-style-type: georgian"><li>a</li></ul>')
        self.assertIn("marker style is not drawn; the default marker is used", report)


class InlineRuns(unittest.TestCase):
    """Inline text inside a paragraph, heading, table cell or inline element becomes styled runs."""

    def convert(self, html, css=""):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        if "<body" not in html:
            html = f"<!doctype html><html><body>{html}</body></html>"
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(source, out, 800, 600).convert()
        return (out / "app.kes").read_text(encoding="utf-8"), (out / "REPORT.md").read_text(encoding="utf-8")

    def test_bold_and_italic_runs_are_spans(self):
        app, _ = self.convert("<p>Plain <strong>bold</strong> and <em>italic</em></p>")
        self.assertIn("textSpan(6, 10, weight = 700)", app)
        self.assertIn("textSpan(15, 21, flags = SPAN_ITALIC)", app)

    def test_underline_and_strike_runs(self):
        app, _ = self.convert("<p><s>old</s> <u>new</u></p>")
        self.assertIn("flags = SPAN_STRIKE", app)
        self.assertIn("flags = SPAN_UNDERLINE", app)

    def test_sub_and_sup_use_the_browser_shift(self):
        app, _ = self.convert("<p>H<sub>2</sub>O x<sup>2</sup></p>")
        self.assertIn("shift = -4.2", app)
        self.assertIn("shift = 6.33333", app)
        self.assertIn("fontSize = 13.3333", app)

    def test_mark_and_code_take_the_browser_defaults(self):
        app, _ = self.convert("<p><mark>hot</mark> <code>x()</code></p>")
        self.assertIn("color = 0x000000FF, background = 0xFFFF00FF", app)
        self.assertIn("family = 1, fontSize = 13.0", app)

    def test_block_link_is_blue_and_underlined(self):
        app, _ = self.convert('<div><a href="https://example.com">home</a></div>')
        # The link is a run of the block's one text, so its colour, underline and message ride its span.
        self.assertIn("color = 0x0000EEFF", app)
        self.assertIn("flags = SPAN_UNDERLINE", app)
        self.assertIn("message = 1001", app)

    def test_author_colour_beats_the_link_default(self):
        app, _ = self.convert('<p><a href="https://example.com" style="color: #123456">home</a></p>')
        self.assertIn("color = 0x123456FF", app)
        self.assertNotIn("0x0000EEFF", app)

    def test_text_inside_an_inline_element_keeps_its_runs(self):
        app, _ = self.convert("<div><span>Hello <b>there</b></span></div>")
        self.assertIn("textSpan(6, 11, weight = 700)", app)

    def test_table_cell_keeps_bold(self):
        app, _ = self.convert("<table><tr><td><b>cell</b></td></tr></table>")
        self.assertIn("textSpan(0, 4, weight = 700)", app)

    def test_line_break_starts_a_line_with_its_own_runs(self):
        app, _ = self.convert("<p>line one<br>line <b>two</b></p>")
        self.assertIn('"line one"', app)
        self.assertIn('"line two"', app)
        self.assertIn("textSpan(5, 8, weight = 700)", app)

    def test_quotes_alternate_around_nested_q(self):
        app, _ = self.convert("<p>He said <q>hi <q>there</q></q></p>")
        self.assertIn("“hi ‘there’”", app)

    def test_more_runs_than_the_engine_holds_are_reported(self):
        html = "<p>" + "".join(f"<b>w{i}</b> " for i in range(70)) + "</p>"
        app, report = self.convert(html)
        self.assertEqual(app.count("textSpan("), 64)
        self.assertIn("more than 64 styled runs", report)

    def test_image_inside_text_stays_in_its_line(self):
        app, report = self.convert('<p>Look <img src="x.png" alt="x"> here</p>')
        self.assertIn("flexWrap = 1", app)
        self.assertNotIn("is not drawn inside a text run yet", report)

    def test_box_over_several_runs_is_approximated(self):
        _, report = self.convert('<p>Go <span class="pill"><b>new</b> item</span></p>',
                                 ".pill { background: #FFEB3B; padding: 2px 6px; border-radius: 6px; }")
        self.assertIn("is drawn around each run", report)


class FormControls(unittest.TestCase):
    """Checkboxes, radio buttons, selects, details and text areas keep their state in Kestrel variables."""

    def convert(self, html, css="", live=False):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(f"<!doctype html><html><body>{html}</body></html>", encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(source, out, 800, 600, live=live).convert()
        return (out / "app.kes").read_text(encoding="utf-8"), (out / "REPORT.md").read_text(encoding="utf-8")

    def test_details_open_attribute_starts_the_body_open(self):
        code, _ = self.convert("<details open><summary>S</summary><p>B</p></details>")
        self.assertIn("let mut detailsOpen0 := true", code)

    def test_summary_row_toggles_the_body(self):
        code, _ = self.convert("<details><summary>S</summary><p>B</p></details>")
        self.assertIn('role = "button"', code)
        self.assertIn("detailsOpen0 = !detailsOpen0", code)
        self.assertIn("view(detailsOpen0)", code)

    def test_checked_attribute_starts_the_checkbox_on(self):
        code, _ = self.convert("<input type='checkbox' checked>")
        self.assertIn("let mut checked0 := true", code)

    def test_disabled_checkbox_has_no_click_message(self):
        code, _ = self.convert("<input type='checkbox' disabled>")
        self.assertIn('msg = 0, role = "checkbox"', code)
        self.assertNotIn("checked0 = !checked0", code)

    def test_label_wrapping_a_checkbox_is_one_clickable_row(self):
        code, _ = self.convert("<label><input type='checkbox'> Keep me</label>")
        self.assertIn('role = "checkbox"', code)
        self.assertIn('text("Keep me"', code)
        self.assertIn("checked0 = !checked0", code)

    def test_radio_group_shares_one_variable(self):
        code, _ = self.convert("<input type='radio' name='size' value='s'>"
                               "<input type='radio' name='size' value='m' checked>")
        self.assertIn("let mut radioGroup0 := 1", code)
        self.assertIn("radioGroup0 = 0", code)
        self.assertIn("radioGroup0 = 1", code)
        self.assertEqual(code.count("let mut radioGroup"), 1)

    def test_select_shows_the_selected_option_and_lists_the_rest_while_open(self):
        code, _ = self.convert("<select><option>A</option><option selected>B</option></select>")
        self.assertIn('let mut selectValue0 := "B"', code)
        self.assertIn("let mut selectOpen0 := false", code)
        self.assertIn('role = "combobox"', code)
        self.assertIn('selectValue0 = "A"', code)
        self.assertIn("selectOpen0 = !selectOpen0", code)

    def test_select_without_options_is_reported(self):
        _, report = self.convert("<select></select>")
        self.assertIn("the select has no options", report)

    def test_textarea_is_a_multiline_input(self):
        code, report = self.convert("<textarea rows='3' cols='20'>Hi</textarea>")
        self.assertIn('"Hi"', code)
        self.assertIn("multiline = true", code)
        self.assertNotIn("| `<textarea>` |", report)

    def test_submit_button_draws_its_value_and_is_reported_inert(self):
        code, report = self.convert("<input type='submit' value='Go'>")
        self.assertIn('button("Go"', code)
        self.assertIn("| inert |", report)

    def test_colour_input_is_a_swatch_and_reported(self):
        code, report = self.convert("<input type='color' value='#112233'>")
        self.assertIn("fillColor = 0x112233FF", code)
        self.assertIn("the colour picker is not available", report)

    def test_file_input_is_drawn_and_reported(self):
        code, report = self.convert("<input type='file'>")
        self.assertIn('button("Choose file"', code)
        self.assertIn("no file picker yet", report)

    def test_live_page_declares_the_same_state(self):
        code, _ = self.convert("<input type='checkbox'>", live=True)
        self.assertIn("let mut checked0 := false", code)
        self.assertIn("checked0 = !checked0", code)


    def test_range_is_a_slider_bound_to_its_value(self):
        code, report = self.convert('<input type="range" min="0" max="10" value="4" aria-label="Volume">')
        self.assertIn("import kui.bindings.{SliderBinding}", code)
        self.assertRegex(code, r'SliderBinding\("input-\d+", "Volume", value = 0\.400000, '
                               r'notches = 10\.000000, inset = 8\.0\)')
        self.assertIn("slider0.applyEvent(app, 0)", code)
        self.assertNotIn("| approximated", report)

    def test_disabled_range_is_drawn_at_its_value_without_input(self):
        code, _ = self.convert('<input type="range" min="0" max="10" value="7" disabled>')
        self.assertNotIn("SliderBinding(", code)
        self.assertIn("disabled = true", code)
        self.assertIn("grow = 0.7000", code)

    def test_range_start_value_snaps_to_the_step(self):
        code, _ = self.convert('<input type="range" min="0" max="10" step="2" value="5">')
        # The step is 2, so the span of 10 holds 5 notches. The value 5 sits between the notches 4 and 6,
        # and rounds up to 6, which is 0.6 of the track.
        self.assertIn("value = 0.600000, notches = 5.000000", code)

    def test_range_with_step_any_is_continuous(self):
        code, _ = self.convert('<input type="range" min="0" max="1" step="any" value="0.25">')
        self.assertIn("value = 0.250000, notches = 0.000000", code)

    def test_range_css_width_sets_the_track_width(self):
        code, _ = self.convert('<input type="range" style="width: 200px">')
        self.assertIn("width = 200.0", code)

    def test_control_inside_a_paragraph_stays_in_order(self):
        code, report = self.convert('<p>Volume <input type="range" min="0" max="10" value="4"> tail</p>')
        view = code[code.index("public function view"):]
        self.assertIn("flexWrap = 1", view)
        self.assertLess(view.index("Volume"), view.index('role = "slider"'))
        self.assertLess(view.index('role = "slider"'), view.index("tail"))
        self.assertNotIn("left out", report)

    def test_label_with_a_text_input_keeps_both_parts_in_one_row(self):
        code, _ = self.convert('<label>Email <input type="text" value="a@b.c"></label>')
        self.assertIn('text("Email', code)
        self.assertIn("flexWrap = 1", code)

    def test_button_inside_a_paragraph_is_drawn_in_its_line(self):
        code, _ = self.convert("<p>Press <button>Go</button> now</p>")
        self.assertIn("flexWrap = 1", code)
        self.assertIn('button("Go"', code)


class CustomFonts(unittest.TestCase):
    """@font-face files: each loads into an engine slot, text picks a face by family, weight and style, and
    a file the converter cannot use is reported. The converter writes assets only into the output folder."""

    FONT = Path(__file__).resolve().parents[2] / "assets/fonts/JetBrainsMono-Regular.ttf"

    def convert(self, html, css, fonts=None, live=False):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        if "<body" not in html:
            html = f"<!doctype html><html><body>{html}</body></html>"
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        for name, path in (fonts or {}).items():
            (source / name).write_bytes(path.read_bytes())
        web.Converter(source, out, 800, 600, live=live).convert()
        code = (out / "app.kes").read_text(encoding="utf-8")
        report = (out / "REPORT.md").read_text(encoding="utf-8")
        return code, report, out

    def test_face_loads_into_slot_seventeen_and_text_draws_from_it(self):
        css = ('@font-face { font-family: "Brand Mono"; src: url(brand.ttf) format("truetype"); }\n'
               'body { font-family: "Brand Mono", monospace; }')
        code, report, out = self.convert("<p>abc</p>", css, {"brand.ttf": self.FONT})
        loads = re.findall(r'fontLoad\(app, (\d+), "([^"]+)", (\d+), (true|false)\)', code)
        self.assertEqual([(slot, weight, italic) for slot, _, weight, italic in loads], [("17", "400", "false")])
        self.assertTrue((Path(web.ROOT) / loads[0][1]).resolve().is_file())
        self.assertIn("fontFamily = 117", code)
        self.assertIn("fontLoad", code.splitlines()[0])
        self.assertRegex(code, r'openWindow\("[^"]*", 800, 600, 0\)\?')
        self.assertNotIn("@font-face", report)

    def test_bold_and_italic_faces_take_their_own_slots(self):
        css = ('@font-face { font-family: Brand; src: url(regular.ttf); }\n'
               '@font-face { font-family: Brand; src: url(bold.ttf); font-weight: 700; }\n'
               '@font-face { font-family: Brand; src: url(slant.ttf); font-style: italic; }\n'
               'body { font-family: Brand; }\n.b { font-weight: 700; }\n.i { font-style: italic; }')
        html = '<p>plain</p><p class="b">bold</p><p class="i">slanted</p>'
        fonts = {name: self.FONT for name in ("regular.ttf", "bold.ttf", "slant.ttf")}
        code, _, _ = self.convert(html, css, fonts)
        loads = re.findall(r'fontLoad\(app, (\d+), "[^"]+", (\d+), (true|false)\)', code)
        self.assertEqual(loads, [("17", "400", "false"), ("18", "700", "false"), ("19", "400", "true")])
        self.assertRegex(code, r'text\("plain"[^\n]*fontFamily = 117')
        self.assertRegex(code, r'text\("bold"[^\n]*fontWeight = 700[^\n]*fontFamily = 118')
        self.assertRegex(code, r'text\("slanted"[^\n]*italic = true[^\n]*fontFamily = 119')

    def test_css_weight_matching_orders_faces_as_font_matching_does(self):
        faces = [web.CustomFace(400, 400, False, 17), web.CustomFace(700, 700, False, 18)]
        pick = lambda weight, italic=False: web.match_custom_face(faces, weight, italic)
        self.assertEqual([pick(w) for w in (100, 300, 400, 500)], [17, 17, 17, 17])
        self.assertEqual([pick(w) for w in (600, 700, 800, 900)], [18, 18, 18, 18])
        variable = [web.CustomFace(100, 900, False, 19)]
        self.assertEqual(web.match_custom_face(variable, 650, False), 19)
        styles = [web.CustomFace(400, 400, False, 20), web.CustomFace(400, 400, True, 21)]
        self.assertEqual(web.match_custom_face(styles, 400, True), 21)
        self.assertEqual(web.match_custom_face(styles, 400, False), 20)
        twins = [web.CustomFace(400, 400, False, 22), web.CustomFace(400, 400, False, 23)]
        self.assertEqual(web.match_custom_face(twins, 400, False), 23)

    def test_font_face_rules_read_their_weight_style_and_urls(self):
        rule = web.font_face_rule({"font-family": '"Brand"', "src": 'local("Brand"), url(brand.woff2) format("woff2")',
                                   "font-weight": "100 900", "font-style": "oblique 10deg"}, 3)
        self.assertEqual((rule.family, rule.low, rule.high, rule.italic, rule.urls),
                         ("brand", 100, 900, True, ("brand.woff2",)))
        self.assertIsNone(web.font_face_rule({"font-family": "Brand", "src": 'local("Brand")'}, 3))
        self.assertIsNone(web.font_face_rule({"src": "url(brand.ttf)"}, 3))
        self.assertEqual(web.font_weight_range("bold"), (700, 700))
        self.assertEqual(web.font_weight_range("normal"), (400, 400))

    def test_missing_font_file_is_reported_and_text_uses_the_sans_face(self):
        css = ('@font-face { font-family: Brand; src: url(missing.woff2) format("woff2"); }\n'
               'body { font-family: Brand, sans-serif; }')
        code, report, _ = self.convert("<p>abc</p>", css)
        self.assertNotIn("fontLoad", code)
        self.assertIn("fontFamily = 3", code)
        self.assertRegex(report, r"@font-face brand[^\n]*approximated")

    def test_unicode_range_is_reported_and_the_face_still_loads(self):
        css = ('@font-face { font-family: Brand; src: url(brand.ttf); unicode-range: U+0000-00FF; }\n'
               'body { font-family: Brand; }')
        code, report, _ = self.convert("<p>abc</p>", css, {"brand.ttf": self.FONT})
        self.assertIn("fontLoad(app, 17", code)
        self.assertRegex(report, r"unicode-range[^\n]*approximated")

    def test_only_twenty_three_faces_load(self):
        css = "".join(f'@font-face {{ font-family: Fam{i}; src: url(brand.ttf); }}\n' for i in range(24))
        code, report, _ = self.convert("<p>abc</p>", css, {"brand.ttf": self.FONT})
        self.assertEqual(len(re.findall(r"fontLoad\(app, ", code)), 23)
        self.assertIn("fontLoad(app, 39,", code)
        self.assertIn("only 23 font faces load", report)

    def test_the_live_template_loads_the_faces_too(self):
        css = '@font-face { font-family: Brand; src: url(brand.ttf); }\nbody { font-family: Brand; }'
        code, _, _ = self.convert("<p>abc</p>", css, {"brand.ttf": self.FONT}, live=True)
        self.assertIn("fontLoad(app, 17,", code)
        self.assertIn("fontFamily = 117", code)

    def test_pages_without_font_faces_load_nothing(self):
        code, _, _ = self.convert("<p>abc</p>", "p { color: red; }")
        self.assertNotIn("fontLoad", code)


if __name__ == "__main__":
    unittest.main()
