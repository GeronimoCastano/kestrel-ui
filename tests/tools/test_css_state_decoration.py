"""Hover colours and the full text-decoration shorthand.

The converter used to accept `:hover { border-color; color }` without
emitting either value, and it read only the line keywords from the
`text-decoration` shorthand. These tests pin the emitted native properties and
the cascade order that produces them.
"""
import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_state_decoration_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


class StateDecorationTests(unittest.TestCase):
    def convert(self, css: str, body: str = '<div class="card">Hover</div>'):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(f"<body>{body}</body>", encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        converter = web.Converter(source, out, 300, 140)
        converter.convert()
        return ((out / "app.kes").read_text(), (out / "REPORT.md").read_text(),
                converter.unsupported)

    def text_line(self, code: str) -> str:
        lines = [line for line in code.splitlines() if 'text("Hover"' in line]
        self.assertTrue(lines, code)
        return lines[0]

    # -- hover border and text colour -------------------------------------

    def test_hover_border_and_text_colour_reach_the_native_node(self):
        code, report, unsupported = self.convert(
            ".card{width:120px;height:60px;padding:8px;border:4px solid #111827;color:#111827}"
            ".card:hover{border-color:#e11d48;color:#2563eb}")
        self.assertIn("hoverBorderColor = 0xE11D48FF", code)
        self.assertIn("hoverTextColor = 0x2563EBFF", code)
        self.assertIn("hoverTextColor = 0x2563EBFF", self.text_line(code))
        self.assertIn("Unsupported: 0", report)
        self.assertEqual(unsupported, [])

    def test_hover_border_shorthand_supplies_the_colour(self):
        code, _, unsupported = self.convert(
            ".card{width:120px;height:60px;border:4px solid #111827}"
            ".card:hover{border:2px dashed #38bdf8}")
        self.assertIn("hoverBorderColor = 0x38BDF8FF", code)
        # The hover width and style do not convert, so the shorthand is reported, not dropped.
        self.assertEqual([entry[2] for entry in unsupported], ["border: 2px dashed #38bdf8"])

    def test_hover_border_colour_is_inherited_to_direct_text(self):
        code, _, unsupported = self.convert(
            ".card{width:120px;height:60px;color:#111827}"
            ".card:hover{color:#2563eb}")
        self.assertIn("hoverTextColor = 0x2563EBFF", self.text_line(code))
        self.assertEqual(unsupported, [])

    def test_per_side_hover_border_colours_convert_to_their_sides(self):
        code, report, unsupported = self.convert(
            ".card{width:120px;height:60px;border:4px solid #111827}"
            ".card:hover{border-color:#e11d48 #2563eb}")
        # Engine order is left, top, right, bottom; the shorthand gives top and bottom #e11d48.
        self.assertIn("hoverBorderSideColors = [0x2563EBFF, 0xE11D48FF, 0x2563EBFF, 0xE11D48FF]", code)
        self.assertNotIn("hoverBorderColor", code)
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)

    def test_single_side_hover_border_converts_one_side(self):
        code, report, unsupported = self.convert(
            ".card{width:120px;height:60px;border:4px solid #111827}"
            ".card:hover{border-top-color:#e11d48}")
        self.assertIn("hoverBorderSideColors = [0x00000000, 0xE11D48FF, 0x00000000, 0x00000000]", code)
        self.assertNotIn("hoverBorderColor", code)
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)

    def test_side_colour_the_engine_cannot_paint_is_reported(self):
        code, _, unsupported = self.convert(
            ".card{width:120px;height:60px;border:4px solid #111827}"
            ".card:hover{border-top-color:currentColor}")
        self.assertNotIn("hoverBorderSideColors", code)
        self.assertTrue(any("one side" in entry[3] for entry in unsupported), unsupported)

    def test_hover_on_an_empty_box_keeps_its_border_colour(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;border:4px solid #111827}"
            ".card:hover{border-color:#e11d48}", body='<div class="card"></div>')
        self.assertIn("hoverBorderColor = 0xE11D48FF", code)
        self.assertEqual(unsupported, [])

    # -- text-decoration shorthand ---------------------------------------

    def test_shorthand_sets_line_style_colour_and_thickness_in_any_order(self):
        code, _, unsupported = self.convert(
            ".card{text-decoration:3px wavy overline #2563eb}")
        line = self.text_line(code)
        self.assertIn("textDecoration = 4", line)
        self.assertIn("decorationStyle = 4", line)
        self.assertIn("decorationColor = 0x2563EBFF", line)
        self.assertIn("decorationThickness = 3.00", line)
        self.assertEqual(unsupported, [])

    def test_shorthand_resets_omitted_components_to_initial_values(self):
        code, _, unsupported = self.convert(
            ".card{text-decoration-style:dotted;text-decoration-color:red;"
            "text-decoration-thickness:6px;text-decoration:underline}")
        line = self.text_line(code)
        self.assertIn("textDecoration = 1", line)
        self.assertNotIn("decorationStyle", line)
        self.assertNotIn("decorationColor", line)
        self.assertNotIn("decorationThickness", line)
        self.assertEqual(unsupported, [])

    def test_longhand_after_the_shorthand_overrides_it(self):
        code, _, _ = self.convert(
            ".card{text-decoration:underline red 2px;text-decoration-style:dashed;"
            "text-decoration-thickness:5px;text-decoration-color:#16a34a}")
        line = self.text_line(code)
        self.assertIn("decorationStyle = 2", line)
        self.assertIn("decorationThickness = 5.00", line)
        self.assertIn("decorationColor = 0x16A34AFF", line)

    def test_none_clears_an_earlier_underline(self):
        code, _, _ = self.convert(
            ".card{text-decoration:underline}.card{text-decoration:none}")
        self.assertNotIn("textDecoration", self.text_line(code))

    def test_multiple_line_keywords_include_overline(self):
        code, _, _ = self.convert(
            ".card{text-decoration:underline overline line-through dotted #e11d48}")
        self.assertIn("textDecoration = 7", self.text_line(code))

    def test_percentage_thickness_uses_the_font_size(self):
        code, _, _ = self.convert(
            ".card{font-size:20px;text-decoration:underline;text-decoration-thickness:50%}")
        self.assertIn("decorationThickness = 10.00", self.text_line(code))

    def test_invalid_shorthand_reports_and_changes_nothing(self):
        code, report, unsupported = self.convert(
            ".card{text-decoration:underline}.card{text-decoration:underline sparkle}")
        self.assertIn("textDecoration = 1", self.text_line(code))
        # The converter replays cached rows for each element, and the report writer drops repeats.
        rows = {tuple(entry) for entry in unsupported}
        self.assertEqual(len(rows), 1)
        self.assertIn("unsupported text-decoration shorthand", next(iter(rows))[3])
        self.assertIn("Unsupported: 1", report)

    def test_current_color_decoration_follows_the_hover_text_colour(self):
        code, _, _ = self.convert(
            ".card{color:#111827;text-decoration:underline}"
            ".card:hover{color:#2563eb}")
        line = self.text_line(code)
        self.assertIn("textDecoration = 1", line)
        self.assertNotIn("decorationColor", line)
        self.assertIn("hoverTextColor = 0x2563EBFF", line)

    # -- wavy --------------------------------------------------------------

    def test_wavy_emits_a_wave_style_instead_of_falling_back_to_solid(self):
        code, report, unsupported = self.convert(
            ".card{text-decoration:underline wavy #2563eb 2px}")
        line = self.text_line(code)
        self.assertIn("decorationStyle = 4", line)
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)

    # -- outline on a row --------------------------------------------------

    def test_outline_on_a_flex_row_stays_on_the_row_builder(self):
        code, report, unsupported = self.convert(
            ".card{display:flex;width:120px;height:40px;gap:4px;"
            "outline:3px solid #16a34a;outline-offset:2px}",
            body='<div class="card"><span>a</span><span>b</span></div>')
        rows = [line for line in code.splitlines() if line.strip().startswith("row(")]
        self.assertTrue(rows, code)
        self.assertIn("outlineWidth = 3.00", rows[0])
        self.assertIn("outlineColor = 0x16A34AFF", rows[0])
        self.assertIn("outlineOffset = 2.00", rows[0])
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)


    def test_third_shadow_layer_converts(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111;"
            "box-shadow:0 1px 2px #000000,0 2px 4px #111111,0 3px 6px #222222}",
            body='<div class="card"></div>')
        self.assertIn("shadow3Color = 0x222222FF", code)
        self.assertIn("shadow3Y = 3.0", code)
        self.assertIn("shadow3Blur = 6.0", code)
        self.assertEqual(unsupported, [])

    def test_fourth_shadow_layer_is_an_extra_layer(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111;"
            "box-shadow:0 1px 2px #000000,0 2px 4px #111111,0 3px 6px #222222,0 4px 8px #333333}",
            body='<div class="card"></div>')
        self.assertIn("shadow3Color = 0x222222FF", code)
        self.assertIn("extraShadows = [ShadowLayer(0x333333FF, 0.0, 4.0, 8.0, 0.0, false)]", code)
        self.assertEqual([entry for entry in unsupported if "box-shadow" in entry[2]], [])

    def test_ninth_shadow_layer_is_reported_not_dropped(self):
        layers = ",".join(f"0 {i}px {i + 1}px #{i * 17:06x}" for i in range(1, 10))
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111;box-shadow:" + layers + "}",
            body='<div class="card"></div>')
        self.assertEqual(code.count("ShadowLayer(0x"), 5)
        self.assertTrue(any("first eight shadow layers" in entry[3] for entry in unsupported), unsupported)

    def test_hover_flex_basis_converts(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{flex-basis:40px}",
            body='<div class="card"></div>')
        self.assertIn("hoverFlexBasis = 40.0", code)
        self.assertEqual(unsupported, [])

    def test_active_flex_basis_converts(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:active{flex-basis:12px}",
            body='<div class="card"></div>')
        self.assertIn("activeFlexBasis = 12.0", code)
        self.assertEqual(unsupported, [])

    def test_hover_auto_flex_basis_converts_to_auto(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111;flex-basis:30px}"
            ".card:hover{flex-basis:auto}",
            body='<div class="card"></div>')
        self.assertIn("hoverFlexBasis = -2.0", code)
        self.assertFalse(any(entry[2].startswith("flex-basis") for entry in unsupported), unsupported)

    def test_active_auto_flex_basis_converts_to_auto(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111;flex-basis:30px}"
            ".card:active{flex-basis:auto}",
            body='<div class="card"></div>')
        self.assertIn("activeFlexBasis = -2.0", code)
        self.assertFalse(any(entry[2].startswith("flex-basis") for entry in unsupported), unsupported)

    def test_hover_percent_flex_basis_is_reported_not_converted(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{flex-basis:50%}",
            body='<div class="card"></div>')
        self.assertNotIn("hoverFlexBasis", code)
        self.assertTrue(any("converts only a px length" in entry[3] for entry in unsupported), unsupported)

    def test_hover_flex_shorthand_is_reported_not_dropped(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{flex:0 0 40px}",
            body='<div class="card"></div>')
        self.assertNotIn("hoverFlexBasis", code)
        self.assertTrue(any("flex" in entry[2] and "has no native state argument" in entry[3]
                            for entry in unsupported), unsupported)

    def test_hover_rotate_and_scale_convert(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{transform:rotate(12deg) scale(.5)}",
            body='<div class="card"></div>')
        self.assertIn("hoverRotate = 0.209440", code)
        self.assertIn("hoverVisualScale = 0.500000", code)
        self.assertEqual(unsupported, [])

    def test_hover_skew_is_reported_and_rotate_still_converts(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{transform:skew(10deg) rotate(12deg)}",
            body='<div class="card"></div>')
        self.assertIn("hoverRotate = 0.209440", code)
        self.assertTrue(any("skew, matrix and perspective" in entry[3] for entry in unsupported), unsupported)

    def test_translate_before_a_turn_converts(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{transform:translateX(10px) rotate(12deg)}",
            body='<div class="card"></div>')
        self.assertIn("hoverTranslateX = 10.0", code)
        self.assertIn("hoverRotate = 0.209440", code)
        self.assertEqual(unsupported, [])

    def test_translate_after_a_turn_is_reported_not_converted(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{transform:rotate(12deg) translateX(10px)}",
            body='<div class="card"></div>')
        self.assertNotIn("hoverRotate", code)
        self.assertNotIn("hoverTranslateX", code)
        self.assertTrue(any("translate after a rotate or scale" in entry[3] for entry in unsupported), unsupported)

    def test_non_uniform_hover_scale_is_reported(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{transform:scale(1.2,.8)}",
            body='<div class="card"></div>')
        self.assertNotIn("hoverVisualScale", code)
        self.assertTrue(any("one uniform scale" in entry[3] for entry in unsupported), unsupported)

    def test_rotate_x_is_reported_not_dropped(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{transform:rotateX(45deg)}",
            body='<div class="card"></div>')
        self.assertNotIn("hoverRotate", code)
        self.assertTrue(any("rotateX() has no native state transform" in entry[3] for entry in unsupported),
                        unsupported)

    def test_scale_x_is_reported_not_dropped(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{transform:scaleX(.5)}",
            body='<div class="card"></div>')
        self.assertNotIn("hoverVisualScale", code)
        self.assertTrue(any("scaleX() has no native state transform" in entry[3] for entry in unsupported),
                        unsupported)

    def test_individual_rotate_combines_with_a_transform(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{rotate:12deg;transform:scale(.5)}",
            body='<div class="card"></div>')
        self.assertIn("hoverRotate = 0.209440", code)
        self.assertIn("hoverVisualScale = 0.500000", code)
        self.assertEqual(unsupported, [])

    def test_two_rotations_in_one_transform_are_reported(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111}"
            ".card:hover{transform:rotate(10deg) rotate(20deg)}",
            body='<div class="card"></div>')
        self.assertNotIn("hoverRotate", code)
        self.assertTrue(any("one angle and one uniform scale" in entry[3] for entry in unsupported),
                        unsupported)

    def test_base_transform_with_a_foreign_function_becomes_one_matrix(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111;transform:translateX(10px) rotateX(45deg)}",
            body='<div class="card"></div>')
        self.assertIn("transformMatrix = Matrix2D(", code)
        self.assertNotIn("offsetX", code)
        self.assertEqual([entry for entry in unsupported if entry[2].startswith("transform:")], [])

    def test_base_translate_after_a_turn_is_converted_in_css_order(self):
        # translateX(10px) runs first, so the box moves 10 px along its turned axis: (9.8, 2.1).
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111;transform:rotate(12deg) translateX(10px)}",
            body='<div class="card"></div>')
        self.assertIn("offsetX = 9.8", code)
        self.assertIn("offsetY = 2.1", code)
        self.assertIn("rotate = 12.000000", code)
        self.assertEqual([entry for entry in unsupported if entry[2].startswith("transform:")], [])

    def test_outline_with_a_ten_pixel_width_is_not_mistaken_for_zero(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111;outline:10px solid #e11d48}",
            body='<div class="card"></div>')
        self.assertIn("outlineWidth = 10.00", code)
        self.assertIn("outlineColor = 0xE11D48FF", code)
        self.assertEqual(unsupported, [])

    # -- descendant hover scope -------------------------------------------

    def test_descendant_hover_names_the_hovered_ancestor(self):
        code, _, unsupported = self.convert(
            ".card{width:120px;height:60px}.title{width:40px;height:20px;background:#111}"
            ".card:hover .title{width:80px;background:#f00}",
            body='<div class="card"><div class="title">Hi</div></div>')
        scope = code.split('hoverScope = "', 1)[1].split('"', 1)[0]
        self.assertIn(f'key = "{scope}"', code)
        self.assertIn("hoverWidth = 80.0", code)
        self.assertIn("hoverFillColor = 0xFF0000FF", code)
        self.assertEqual(unsupported, [])

    def test_descendant_active_scope_applies_through_the_card(self):
        code, _, unsupported = self.convert(
            ".card{width:120px;height:60px}.title{width:40px;height:20px;background:#111}"
            ".card:active .title{background:#f00}",
            body='<div class="card"><div class="title">Hi</div></div>')
        self.assertIn('activeScope = "', code)
        self.assertIn("activeFillColor = ", code)
        self.assertFalse(any("ancestor" in entry[3] for entry in unsupported), unsupported)

    # -- text-shadow -------------------------------------------------------

    def test_text_shadow_on_text_converts_without_a_report(self):
        code, report, unsupported = self.convert(
            ".card{width:120px;height:30px;color:#111;text-shadow:1px 2px 3px #112233}")
        self.assertIn("textShadowColor = 0x112233FF", code)
        self.assertIn("textShadowX = 1.00", code)
        self.assertIn("textShadowY = 2.00", code)
        self.assertIn("textShadowBlur = 3.00", code)
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)

    def test_text_shadow_on_a_button_is_reported_not_dropped(self):
        code, _, unsupported = self.convert(
            ".btn{width:80px;height:24px;text-shadow:1px 1px 0 #0000ff}",
            body='<button class="btn">Go</button>')
        self.assertNotIn("textShadowColor", code)
        self.assertTrue(any(entry[2].startswith("text-shadow:") and entry[3] == "no text node carries this text shadow"
                            for entry in unsupported), unsupported)

    def test_text_shadow_on_a_box_without_text_is_reported(self):
        code, _, unsupported = self.convert(
            ".card{width:60px;height:40px;background:#111;text-shadow:1px 1px 0 #e11d48}",
            body='<div class="card"></div>')
        self.assertNotIn("textShadowColor", code)
        self.assertTrue(any(entry[3] == "no text node carries this text shadow" for entry in unsupported),
                        unsupported)

    def test_text_shadow_on_a_hover_rule_stays_reported(self):
        code, _, unsupported = self.convert(
            ".card{width:120px;height:30px;color:#111}"
            ".card:hover{text-shadow:4px 4px 2px #abcdef}")
        self.assertNotIn("hoverTextShadow", code)
        self.assertTrue(any(entry[2].startswith("text-shadow:") and entry[3] == "hover has no native state argument"
                            for entry in unsupported), unsupported)


    def test_text_shadow_inherits_to_text_below_its_box(self):
        code, _, unsupported = self.convert(
            ".card{width:200px;height:60px;color:#111;text-shadow:1px 1px 0 #00ff00}"
            ".title{width:120px;height:20px}",
            body='<div class="card"><div class="title">Hi there</div></div>')
        lines = [line for line in code.splitlines() if 'text("Hi there"' in line]
        self.assertTrue(lines, code)
        self.assertIn("textShadowColor = 0x00FF00FF", lines[0])
        # The box carries no text of its own, but the rule reaches the text it contains.
        self.assertEqual(unsupported, [])

    def test_inline_child_with_its_own_text_shadow_is_reported(self):
        code, _, unsupported = self.convert(
            ".para{width:200px;height:20px;color:#111;text-shadow:2px 2px 0 #00ff00}"
            ".em{text-shadow:1px 1px 0 #123456}",
            body='<p class="para">Plain <span class="em">inline</span> words</p>')
        self.assertTrue(any("inside text" in entry[3] for entry in unsupported), unsupported)

    def test_inline_child_that_inherits_the_text_shadow_is_not_reported(self):
        code, _, unsupported = self.convert(
            ".para{width:200px;height:20px;color:#111;text-shadow:2px 2px 0 #00ff00}",
            body='<p class="para">Same <span>kept</span> run</p>')
        self.assertFalse(any("inside text" in entry[2] for entry in unsupported), unsupported)


if __name__ == "__main__":
    unittest.main()
