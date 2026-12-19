"""Converter gaps found by the Stage 1 probe: var() fallbacks, math lengths, hover sizes,
sticky positioning, conic stops with explicit positions, the app title option and report rows."""
import importlib.util
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "web2kui_stage1_gap_tests_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


class Stage1ConverterGapTests(unittest.TestCase):
    def convert(self, html, css, **options):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        converter = web.Converter(source, out, 800, 600, **options)
        converter.convert()
        converter.write_report()
        return (out / "app.kes").read_text(), converter, out

    def construct_rows(self, converter, fragment):
        return [entry for entry in converter.unsupported if fragment in entry[2]]

    def test_var_fallback_is_used_and_not_reported(self):
        code, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:var(--w, 40px);height:20px;background:#22c55e}")
        self.assertIn("width = 40.0", code)
        self.assertEqual(self.construct_rows(converter, "var("), [])

    def test_min_and_clamp_over_pixel_lengths_are_emitted(self):
        code, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:min(50px,80px);height:clamp(10px,20px,30px);background:#22c55e}")
        self.assertIn("width = 50.0", code)
        self.assertIn("height = 20.0", code)
        self.assertEqual(self.construct_rows(converter, "min("), [])

    def test_min_over_a_percentage_without_a_basis_is_reported(self):
        code, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:min(50px,30%);height:20px;background:#22c55e}")
        self.assertNotIn("width = ", code.split("view(")[1].split("\n")[0])
        rows = list(set(self.construct_rows(converter, "width: min(")))
        self.assertEqual(len(rows), 1)
        self.assertIn("percentage", rows[0][3])

    def test_sticky_is_emitted_with_its_top_inset(self):
        code, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{position:sticky;top:0;width:10px;height:10px;background:#22c55e}")
        self.assertIn("position = 2", code)
        self.assertIn("top = 0.0", code)
        self.assertNotIn("position = 3", code)
        self.assertEqual(set(self.construct_rows(converter, "position: sticky")), set())

    def test_hover_size_reaches_an_empty_box(self):
        code, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:20px;background:#22c55e}.e:hover{width:80px;height:10px}")
        self.assertIn("hoverWidth = 80.0", code)
        self.assertIn("hoverHeight = 10.0", code)

    def test_active_opacity_reaches_an_empty_box(self):
        code, _, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:20px;background:#22c55e}.e:active{opacity:.5}")
        self.assertIn("activeOpacity = 0.5000", code)

    def test_hover_percentage_width_is_reported_not_dropped(self):
        _, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:20px;background:#22c55e}.e:hover{width:50%}")
        self.assertEqual(len(self.construct_rows(converter, "width: 50%")), 1)

    def test_conic_with_explicit_stops_is_rasterized(self):
        code, _, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:80px;height:40px;background:conic-gradient(#0ea5e9 0deg 120deg,"
            "#f59e0b 120deg 240deg,#22c55e 240deg 360deg)}")
        self.assertNotIn("gradientCPos", code)

    def test_conic_hard_stops_with_hsl_colours_are_rasterized(self):
        code, _, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:80px;height:40px;background:conic-gradient(hsl(200 90% 50%) 0deg 120deg,"
            "hsl(40 95% 50%) 120deg 240deg,hsl(140 70% 45%) 240deg 360deg)}")
        self.assertNotIn("gradientMode = 3", code)
        self.assertIn("image(", code)

    def test_smooth_conic_stays_native(self):
        code, _, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:80px;height:40px;background:conic-gradient(from 30deg,#0ea5e9,#f59e0b,#22c55e,#0ea5e9)}")
        self.assertIn("gradientMode = 3", code)

    def test_app_title_is_an_option(self):
        code, _, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:20px;background:#22c55e}",
            app_name="Parity gate rest")
        self.assertIn('openWindow("Parity gate rest"', code)

    def test_flex_grow_reaches_a_button(self):
        code, _, _ = self.convert(
            "<body><div class='row'><button class='g'>Details</button></div></body>",
            ".row{display:flex}.g{flex:1 0 auto;height:44px}")
        line = next(line for line in code.splitlines() if 'button("Details"' in line)
        self.assertIn("grow = 1.0", line)

    def test_symbol_use_keeps_position_size_and_opacity(self):
        code, _, _ = self.convert(
            "<body><svg class='logo' viewBox='0 0 24 24'><defs><symbol id='b' viewBox='0 0 24 24'>"
            "<path d='M0 0h24v24H0z' fill='currentColor'/></symbol></defs>"
            "<use href='#b' x='12' y='12' width='12' height='12' opacity='0.5'/></svg></body>",
            ".logo{width:24px;height:24px;color:#7dd3fc}")
        asset = re.search(r'path = "(evidence/S2/generated/[^"]+\.svg)"', code).group(1)
        generated = ROOT / asset.split("/assets/")[0]
        self.addCleanup(shutil.rmtree, generated, True)
        text = (ROOT / asset).read_text(encoding="utf-8")
        self.assertIn("translate(12 12) scale(0.5)", text)
        self.assertIn('opacity="0.5"', text)

    def test_dashed_border_is_reported_as_approximated(self):
        code, converter, out = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:20px;background:#22c55e;border:2px dashed #38bdf8}")
        self.assertIn("borderStyle = 2", code)
        rows = {entry for entry in converter.approximations if "border-style: dashed" in entry[2]}
        self.assertEqual(len(rows), 1)
        self.assertEqual(next(iter(rows))[4], "approximated")
        self.assertEqual(self.construct_rows(converter, "border-style"), [])
        report = (out / "REPORT.md").read_text(encoding="utf-8")
        self.assertIn("Unsupported: 0", report)
        self.assertIn("## Approximated", report)

    def test_border_colour_transition_on_an_empty_box_is_reported_as_approximated(self):
        code, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:40px;background:#f00;border:2px solid #111;transition:border-color 300ms}"
            ".e:hover{border-color:#e11d48}")
        self.assertIn("hoverBorderColor = 0xE11D48FF", code)
        rows = [entry for entry in converter.unsupported
                if "hover border colour changes at once" in entry[3]]
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0][4], "approximated")

    def test_range_input_converts_to_a_native_slider(self):
        code, converter, _ = self.convert(
            "<body><input class='e' type='range' value='30'></body>",
            ".e{width:120px;height:4px}")
        self.assertIn('SliderBinding("input-2"', code)
        self.assertIn('role = "slider"', code)
        self.assertEqual([entry for entry in converter.approximations if 'type="range"' in entry[2]], [])

    def test_text_colour_transition_is_reported_as_approximated(self):
        code, converter, _ = self.convert(
            "<body><p class='e'>Hello</p></body>",
            ".e{color:#111827;transition:color 300ms}.e:hover{color:#2563eb}")
        self.assertIn("hoverTextColor = 0x2563EBFF", code)
        rows = [entry for entry in converter.unsupported if "hover text colour changes at once" in entry[3]]
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0][4], "approximated")

    def test_active_text_colour_converts_on_the_text_node(self):
        code, converter, _ = self.convert(
            "<body><p class='e'>Hello</p></body>",
            ".e{color:#111827}.e:active{color:#f00}")
        self.assertIn("activeTextColor = 0xFF0000FF", code)
        scope = re.search(r'activeScope = "([^"]+)"', code).group(1)
        self.assertIn(f'key = "{scope}"', code)
        self.assertEqual([entry for entry in converter.unsupported if "text colour under :active" in entry[3]], [])

    def test_active_border_colour_converts_on_a_box(self):
        code, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:20px;background:#22c55e;border:2px solid #111}.e:active{border-color:#f00}")
        self.assertIn("activeBorderColor = 0xFF0000FF", code)

    def test_active_border_shorthand_supplies_the_colour_and_reports_the_rest(self):
        code, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:20px;background:#22c55e;border:2px solid #111}.e:active{border:4px dashed #f00}")
        self.assertIn("activeBorderColor = 0xFF0000FF", code)
        self.assertTrue(any("width and style have no native active state" in entry[3]
                            for entry in converter.unsupported), converter.unsupported)

    def test_per_side_active_border_colour_converts_to_its_side(self):
        code, converter, _ = self.convert(
            "<body><div class='e'></div></body>",
            ".e{width:40px;height:20px;background:#22c55e}.e:active{border-left-color:#f00}")
        self.assertIn("activeBorderSideColors = [0xFF0000FF, 0x00000000, 0x00000000, 0x00000000]", code)
        self.assertFalse(any("one side" in entry[3] for entry in converter.unsupported))

    def test_ancestor_active_colour_on_text_names_its_scope(self):
        code, converter, _ = self.convert(
            "<body><div class='card'><p class='t'>Label</p></div></body>",
            ".card:active .t{color:#f472b6}")
        self.assertIn("activeTextColor = 0xF472B6FF", code)
        scope = re.search(r'activeScope = "([^"]+)"', code).group(1)
        self.assertIn(f'key = "{scope}"', code)
        self.assertEqual([entry for entry in converter.unsupported if ":active on an ancestor" in entry[3]], [])

    def test_sibling_active_rule_converts_on_the_following_box(self):
        code, converter, _ = self.convert(
            "<body><span class='b'>Go</span><div class='g'></div></body>",
            ".g{width:40px;height:20px;background:#22c55e}.b:active + .g{background:#2e1065}")
        self.assertIn("activeFillColor = ", code)
        scope = re.search(r'activeScope = "([^"]+)"', code).group(1)
        self.assertIn(f'key = "{scope}"', code)

    def test_child_active_rule_converts_with_its_parent_scope(self):
        code, converter, _ = self.convert(
            "<body><div class='card'><div class='clip'></div></div></body>",
            ".clip{width:40px;height:20px;background:#22c55e}.card:active > .clip{background:#3b2a4f}")
        self.assertIn("activeFillColor = ", code)
        scope = re.search(r'activeScope = "([^"]+)"', code).group(1)
        self.assertIn(f'key = "{scope}"', code)

    def test_inherited_hover_text_colour_names_the_element_that_declares_it(self):
        code, converter, _ = self.convert(
            "<body><p class='e'>Hello</p></body>",
            ".e:hover{color:#f00}")
        self.assertIn("hoverTextColor = 0xFF0000FF", code)
        scope = re.search(r'hoverScope = "([^"]+)"', code).group(1)
        self.assertIn(f'key = "{scope}"', code)

    def test_hover_text_colour_on_wrapped_lines_is_reported_not_dropped(self):
        code, converter, _ = self.convert(
            "<body><p class='e'>First line<br>Second line</p></body>",
            ".e{color:#111827;width:200px}.e:hover{color:#2563eb}")
        self.assertNotIn("hoverTextColor", code)
        rows = [entry for entry in converter.unsupported if entry[2] == "color: #2563EB on :hover"]
        self.assertEqual(len(rows), 1)
        self.assertIn("not converted for this element", rows[0][3])

    def test_hover_text_colour_inside_a_paragraph_becomes_a_span_colour(self):
        code, converter, _ = self.convert(
            "<body><p>Say <span class='e'>hi</span> there</p></body>",
            ".e{color:#111827}.e:hover{color:#2563eb}")
        self.assertNotIn("hoverTextColor", code)
        self.assertIn("textSpan(4, 6, color = 0x111827FF, hoverColor = 0x2563EBFF)", code)
        self.assertEqual([entry for entry in converter.unsupported if entry[2] == "color on :hover"], [])

    def test_active_text_colour_inside_a_paragraph_becomes_a_span_colour(self):
        code, converter, _ = self.convert(
            "<body><p>Say <span class='e'>hi</span> there</p></body>",
            ".e{color:#111827}.e:active{color:#dc2626}")
        self.assertNotIn("activeTextColor", code)
        self.assertIn("textSpan(4, 6, color = 0x111827FF, activeColor = 0xDC2626FF)", code)

    def test_hover_colour_of_a_parent_run_reaches_its_child_run(self):
        code, _, _ = self.convert(
            "<body><p>Say <span class='outer'><b>hi</b></span> there</p></body>",
            ".outer:hover{color:#2563eb}")
        self.assertIn("textSpan(4, 6, weight = 700, hoverColor = 0x2563EBFF)", code)

    def test_child_run_with_its_own_colour_keeps_that_colour_on_hover(self):
        code, _, _ = self.convert(
            "<body><p>Say <span class='outer'><b class='c'>hi</b></span> there</p></body>",
            ".outer:hover{color:#2563eb}.c{color:#111827}")
        self.assertIn("textSpan(4, 6, weight = 700, color = 0x111827FF)", code)
        self.assertNotIn("hoverColor", code)

    def test_inline_child_margin_moves_its_text_as_a_span_margin(self):
        code, converter, _ = self.convert(
            "<body><p>Ada <span class='t'>Today</span></p></body>",
            ".t{margin-left:6px}")
        self.assertIn("textSpan(4, 9, marginLeft = 6.0)", code)
        self.assertEqual(self.construct_rows(converter, "margin"), [])

    def test_inline_child_margin_on_both_sides_keeps_each_edge(self):
        code, _, _ = self.convert(
            "<body><p>Ada <span class='t'>Today</span> now</p></body>",
            ".t{margin:0 4px}")
        self.assertIn("textSpan(4, 9, marginLeft = 4.0, marginRight = 4.0)", code)

    def test_nested_inline_margins_add_up_on_the_run_they_share(self):
        code, _, _ = self.convert(
            "<body><p>Ada <span class='o'><span class='i'>Today</span></span></p></body>",
            ".o{margin-left:2px}.i{margin-left:4px}")
        self.assertIn("textSpan(4, 9, marginLeft = 6.0)", code)

    def test_inline_child_vertical_margins_do_not_move_the_text(self):
        code, _, _ = self.convert(
            "<body><p>Ada <span class='t'>Today</span></p></body>",
            ".t{margin-top:10px;margin-bottom:10px}")
        # The body's own default margin is 8px on every side, so only the paragraph's text is checked.
        text_lines = "".join(line for line in code.splitlines() if '"Ada' in line)
        self.assertTrue(text_lines)
        self.assertNotIn("marginLeft", text_lines)
        self.assertNotIn("marginRight", text_lines)

    def test_margin_beside_collapsed_whitespace_is_reported(self):
        _, converter, _ = self.convert(
            "<body><p>Ada <span class='t'> </span>Lovelace</p></body>",
            ".t{margin-left:6px}")
        self.assertEqual(len([entry for entry in converter.unsupported if entry[3] == web.MARGIN_LOST]), 1)

    def test_margin_of_an_empty_inline_box_is_reported(self):
        code, converter, _ = self.convert(
            "<body><p>Ada <span class='t'></span>Lovelace</p></body>",
            ".t{margin:0 6px}")
        text_lines = "".join(line for line in code.splitlines() if '"Ada' in line)
        self.assertTrue(text_lines)
        self.assertNotIn("marginLeft", text_lines)
        self.assertEqual([entry[2] for entry in converter.unsupported if entry[3] == web.MARGIN_LOST],
                         ["<span> margin"])

    def test_message_time_keeps_its_gap_after_the_name(self):
        code, _, _ = self.convert(
            "<body><p><span class='n'>Ada Lovelace</span> <span class='time'>Today at 10:24</span></p></body>",
            ".time{margin-left:6px}")
        self.assertIn("textSpan(13, 27, marginLeft = 6.0)", code)

    def test_state_colour_named_by_another_element_inside_text_is_reported(self):
        code, converter, _ = self.convert(
            "<body><div class='card'><p>Say <span class='e'>hi</span></p></div></body>",
            ".card:hover .e{color:#2563eb}")
        self.assertNotIn("hoverColor", code)
        rows = [entry for entry in converter.unsupported
                if entry[2] == "color on :hover of another element"]
        self.assertEqual(len(rows), 1)

    def test_inline_span_styles_in_a_paragraph_become_text_runs(self):
        code, converter, _ = self.convert(
            "<body><p>Say <span class='e'>hi</span> and <strong>there</strong></p></body>",
            ".e{color:#f00;font-weight:700}")
        self.assertIn("Say hi and there", code)
        self.assertIn("textSpan(4, 6, weight = 700, color = 0xFF0000FF)", code)
        self.assertIn("textSpan(11, 16, weight = 700)", code)
        self.assertEqual([entry for entry in converter.unsupported if entry[2] == "<span> inside text"], [])
        self.assertEqual([entry for entry in converter.unsupported if entry[2] == "<strong> inside text"], [])

    def test_link_hover_colour_reaches_the_text_node(self):
        code, converter, _ = self.convert(
            "<body><a class='e' href='#'>Hello</a></body>",
            ".e{color:#111827}.e:hover{color:#2563eb}")
        line = next(line for line in code.splitlines() if '"Hello"' in line)
        self.assertIn("hoverTextColor = 0x2563EBFF", line)
        self.assertIn('role = "link"', line)
        self.assertEqual([entry for entry in converter.unsupported if "colour" in entry[3]], [])

    def test_table_cell_hover_colour_reaches_the_text_node(self):
        code, converter, _ = self.convert(
            "<body><table><tr><td class='e'>Hello</td></tr></table></body>",
            ".e{color:#111827}.e:hover{color:#2563eb}")
        line = next(line for line in code.splitlines() if '"Hello"' in line)
        self.assertIn("hoverTextColor = 0x2563EBFF", line)
        self.assertEqual([entry for entry in converter.unsupported if "colour" in entry[3]], [])

    def test_font_family_outside_the_bundled_faces_is_reported(self):
        code, converter, _ = self.convert(
            "<body><p class='e'>Hello</p></body>",
            ".e{font-family:'Papyrus Gothic';font-size:14px}")
        rows = [entry for entry in converter.approximations if "Papyrus Gothic" in entry[2]]
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0][4], "approximated")

    def test_font_family_fallback_list_uses_the_first_bundled_face(self):
        code, converter, _ = self.convert(
            "<body><p class='e'>Hello</p></body>",
            ".e{font-family:'Papyrus Gothic',serif;font-size:14px}")
        self.assertIn("fontFamily = 2", code)
        self.assertEqual([entry for entry in converter.approximations if "Papyrus" in entry[2]], [])

    def test_sans_serif_keyword_is_not_the_serif_face(self):
        code, _, _ = self.convert(
            "<body><p class='e'>Hello</p></body>",
            ".e{font-family:sans-serif;font-size:14px}")
        self.assertIn("fontFamily = 3", code)
        self.assertNotIn("fontFamily = 2", code)

    def test_pseudo_content_other_than_a_string_is_reported(self):
        code, converter, _ = self.convert(
            "<body><div class='e'>x</div></body>",
            ".e::after{content:counter(item);width:4px;height:4px;background:#0f0}")
        rows = [entry for entry in converter.unsupported if entry[2] == "content: counter(item)"]
        self.assertEqual(len(rows), 1)
        self.assertIn("not converted", rows[0][3])

    def test_attr_pseudo_content_is_read_at_conversion_time(self):
        code, converter, _ = self.convert(
            "<body><div class='e' data-x='7'>x</div></body>",
            ".e::after{content:attr(data-x);width:4px;height:4px;background:#0f0}")
        self.assertIn('text("7"', code)
        self.assertEqual(self.construct_rows(converter, "attr("), [])

    def test_child_hover_rule_follows_the_parent(self):
        code, converter, _ = self.convert(
            "<body><div class='p'><div class='c'></div></div></body>",
            ".p{width:100px;height:40px}.c{width:10px;height:10px;background:#00f}"
            ".p:hover > .c{background:#f00}")
        scope = re.search(r'hoverScope = "([^"]+)"', code).group(1)
        self.assertIn(f'key = "{scope}"', code)
        self.assertIn("hoverFillColor = 0xFF0000FF", code)
        self.assertEqual(self.construct_rows(converter, ":hover >"), [])

    def test_sibling_hover_rule_follows_the_previous_sibling(self):
        code, converter, _ = self.convert(
            "<body><div class='a'></div><div class='b'></div></body>",
            ".a,.b{width:10px;height:10px;background:#00f}.a:hover + .b{background:#f00}")
        scope = re.search(r'hoverScope = "([^"]+)"', code).group(1)
        self.assertIn(f'key = "{scope}"', code)
        self.assertEqual(self.construct_rows(converter, ":hover +"), [])

    def test_general_sibling_hover_with_several_matches_is_reported(self):
        code, converter, _ = self.convert(
            "<body><div class='a'></div><div class='a'></div><div class='b'></div></body>",
            ".a,.b{width:10px;height:10px;background:#00f}.a:hover ~ .b{background:#f00}")
        self.assertNotIn("hoverScope", code)
        self.assertEqual(len(self.construct_rows(converter, ":hover ~")), 1)

    def test_descendant_hover_colour_on_text_names_its_scope(self):
        code, converter, _ = self.convert(
            "<body><div class='card'><span class='t'>Title</span></div></body>",
            ".card{width:100px;height:40px}.t{color:#fff}.card:hover .t{color:#f00}")
        self.assertIn("hoverTextColor = 0xFF0000FF", code)
        self.assertIn('hoverScope = "', code)
        self.assertEqual(self.construct_rows(converter, ":hover"), [])

    def test_first_child_top_margin_collapses_into_a_plain_parent(self):
        code, _, _ = self.convert(
            "<body><div class='p'><div class='c'></div></div></body>",
            ".p{margin-top:20px}.c{margin-top:20px;width:10px;height:10px;background:#00f}")
        self.assertIn("paddingTop = 20.0", code)
        child = next(line for line in code.splitlines() if "width = 10.0" in line)
        self.assertNotIn("marginTop", child)

    def test_last_child_bottom_margin_collapses_into_an_auto_height_parent(self):
        code, _, _ = self.convert(
            "<body><div class='p'><div class='c'></div></div><div class='s'></div></body>",
            ".p{}.c{margin-bottom:16px;width:10px;height:10px;background:#00f}"
            ".s{width:10px;height:10px;background:#0f0}")
        self.assertIn("column(shrink = 0.0, boxSizing = 1, marginBottom = 16.0", code)
        child = next(line for line in code.splitlines() if "0x0000FFFF" in line)
        self.assertNotIn("marginBottom", child)

    def test_padding_keeps_a_child_top_margin_inside_its_parent(self):
        code, _, _ = self.convert(
            "<body><div class='p'><div class='c'></div></div></body>",
            ".p{margin-top:20px;padding-top:4px}.c{margin-top:20px;width:10px;height:10px;background:#00f}")
        # The parent's top margin collapses with the body's, which has no padding, so the body takes
        # the larger value and the parent gives its margin up. The parent's padding keeps the child's
        # margin inside it.
        self.assertIn("paddingTop = 20.0, paddingRight = 8.0, paddingBottom = 8.0, paddingLeft = 8.0, children", code)
        self.assertIn("paddingTop = 4.0", code)
        child = next(line for line in code.splitlines() if "0x0000FFFF" in line)
        self.assertIn("marginTop = 20.0", child)

    def test_repeated_unsupported_constructs_are_reported_once(self):
        _, _, out = self.convert(
            "<body><div class='a'></div><div class='b'></div></body>",
            ".a,.b{width:min(50px,30%);height:20px;background:#22c55e}")
        report = (out / "REPORT.md").read_text(encoding="utf-8")
        self.assertEqual(report.count("width: min(50px,30%)"), 1)

    def test_skew_x_becomes_one_matrix(self):
        code, converter, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#111;transform:skewX(20deg)}")
        self.assertIn("transformMatrix = Matrix2D(1.000000, 0.000000, 0.363970, 1.000000, "
                      "0.000000, 0.000000, 0.000000, 0.000000)", code)
        self.assertNotIn("rotate = ", code)
        self.assertEqual(self.construct_rows(converter, "transform"), [])

    def test_matrix_function_passes_through_with_its_translation(self):
        code, _, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#111;transform:matrix(1,0.2,0.3,1,10,5)}")
        self.assertIn("transformMatrix = Matrix2D(1.000000, 0.200000, 0.300000, 1.000000, "
                      "10.000000, 5.000000, 0.000000, 0.000000)", code)

    def test_matrix3d_that_is_a_translation_keeps_the_similarity_props(self):
        code, _, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#111;"
            "transform:matrix3d(1,0,0,0, 0,1,0,0, 0,0,1,0, 30,40,0,1)}")
        self.assertIn("offsetX = 30.0", code)
        self.assertIn("offsetY = 40.0", code)
        self.assertNotIn("transformMatrix", code)

    def test_translate_after_a_turn_is_folded_in_css_order(self):
        code, converter, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#111;transform:rotate(45deg) translate(10px,0)}")
        # The box moves 10 px along its own x axis, which is (7.07, 7.07) after the turn.
        self.assertIn("offsetX = 7.1", code)
        self.assertIn("offsetY = 7.1", code)
        self.assertIn("rotate = 45.000000", code)
        self.assertEqual(self.construct_rows(converter, "transform"), [])

    def test_perspective_then_rotate_y_projects_the_plane(self):
        code, _, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#111;transform:perspective(500px) rotateY(30deg)}")
        self.assertIn("transformMatrix = Matrix2D(0.866025, 0.000000, 0.000000, 1.000000, "
                      "0.000000, 0.000000, 0.001000, 0.000000)", code)

    def test_list_with_a_non_uniform_scale_folds_to_one_matrix(self):
        code, _, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#111;transform:rotate(45deg) translate(10px,0) scale(1.2,0.8)}")
        self.assertIn("transformMatrix = Matrix2D(0.848528, 0.848528, -0.565685, 0.565685, "
                      "7.071068, 7.071068, 0.000000, 0.000000)", code)

    def test_rotate3d_about_x_is_rotate_x(self):
        expected = ("transformMatrix = Matrix2D(1.000000, 0.000000, 0.000000, 0.866025, "
                    "0.000000, 0.000000, 0.000000, 0.000000)")
        for transform in ("rotateX(30deg)", "rotate3d(1, 0, 0, 30deg)"):
            code, _, _ = self.convert(
                "<body><div class='b'></div></body>",
                f".b{{width:40px;height:20px;background:#111;transform:{transform}}}")
            self.assertIn(expected, code, transform)

    def test_turn_that_flattens_the_box_is_reported(self):
        _, converter, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#111;transform:rotateX(90deg)}")
        rows = self.construct_rows(converter, "transform")
        self.assertEqual(len(rows), 1)
        self.assertIn("flattens the box", rows[0][3])

    def test_backface_hidden_back_face_is_not_drawn(self):
        code, converter, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#111;transform:rotateY(180deg);backface-visibility:hidden}")
        self.assertIn("opacity = 0.00", code)
        self.assertEqual(self.construct_rows(converter, "backface-visibility"), [])

    def test_backface_hidden_front_face_stays_drawn(self):
        code, converter, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{width:40px;height:20px;background:#111;backface-visibility:hidden}")
        self.assertNotIn("opacity = 0.00", code)
        self.assertEqual(self.construct_rows(converter, "backface-visibility"), [])

    def test_perspective_property_stays_reported(self):
        _, converter, _ = self.convert(
            "<body><div class='p'><div class='b'></div></div></body>",
            ".p{perspective:500px}.b{width:40px;height:20px;background:#111;transform:rotateY(30deg)}")
        self.assertEqual(len(self.construct_rows(converter, "perspective")), 1)

    def test_absolute_box_keeps_a_translate_on_its_right_inset(self):
        code, _, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{position:absolute;right:10px;top:5px;width:40px;height:20px;background:#111;transform:translateX(20px)}")
        self.assertIn("right = 10.0", code)
        self.assertIn("offsetX = 20.0", code)

    def test_sized_absolute_box_bakes_its_translate_into_left_and_top(self):
        code, _, _ = self.convert(
            "<body><div class='b'></div></body>",
            ".b{position:absolute;left:10px;top:20px;width:40px;height:20px;background:#111;"
            "transform:translate(5px,7px)}")
        self.assertIn("left = 15.0", code)
        self.assertIn("top = 27.0", code)
        self.assertNotIn("offsetX", code)


if __name__ == "__main__":
    unittest.main()
