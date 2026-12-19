"""Inline content of a plain block lays out as one paragraph: spans stay in the line, a br starts a new
line, and a text that a br splits still wraps around a float beside it."""
import importlib.util
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_inline_flow_tests_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)

FLOAT = ".f{float:left;width:100px;height:100px;margin-right:8px}"


class InlineFlowTests(unittest.TestCase):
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
        converter.write_report()
        return (out / "app.kes").read_text(), converter

    def test_span_stays_in_the_one_line_of_its_block(self):
        code, _ = self.convert("<body><div>Say <span class='e'>hi</span> there</div></body>",
                               ".e{color:#f00}")
        self.assertIn('"Say hi there"', code)
        self.assertIn("textSpan(4, 6, color = 0xFF0000FF)", code)
        self.assertEqual(sum(1 for line in code.splitlines() if '"Say' in line), 1)

    def test_br_in_a_block_starts_a_new_line(self):
        code, _ = self.convert("<body><div>Line one<br>Line two</div></body>")
        self.assertIn('text("Line one", key = "div-2-text-line-0"', code)
        self.assertIn('text("Line two", key = "div-2-text-line-1"', code)

    def test_br_split_block_wraps_around_a_float_as_one_text(self):
        code, converter = self.convert(
            "<body><div class='f'>F</div><div>Line one<br>Line two is long enough to wrap here</div></body>",
            FLOAT)
        self.assertIn("wrapFloats = [108.0, 100.0, 0.0, 0.0]", code)
        self.assertEqual([entry for entry in converter.unsupported
                          if "only when the element is one text run" in entry[3]], [])

    def test_br_split_paragraph_wraps_around_a_float_as_one_text(self):
        code, converter = self.convert(
            "<body><div class='f'>F</div><p>Line one<br>Line two is long enough to wrap here</p></body>",
            FLOAT)
        self.assertIn("wrapFloats = [108.0, 100.0, 0.0, 0.0]", code)
        self.assertEqual([entry for entry in converter.unsupported
                          if "only when the element is one text run" in entry[3]], [])

    def test_block_with_a_nested_block_keeps_its_own_layout(self):
        code, _ = self.convert("<body><div>Say <div>block</div></div></body>")
        self.assertIn('"block"', code)

    def test_scoped_hover_on_an_inline_child_keeps_its_own_text_and_scope(self):
        code, _ = self.convert("<body><div class='card'>Say <span class='t'>Title</span></div></body>",
                               ".t{color:#fff}.card:hover .t{color:#f00}")
        self.assertIn("hoverTextColor = 0xFF0000FF", code)
        self.assertIn('hoverScope = "', code)


class InlineBlockTests(unittest.TestCase):
    """An inline-block is one box in its line of text: boxes side by side wrap as a row, keep their own
    size and box, and the container around them keeps its own box."""
    convert = InlineFlowTests.convert

    def test_inline_blocks_sit_side_by_side_as_a_wrapping_row(self):
        code, converter = self.convert("<body><div><span class='b'>A</span><span class='b'>B</span></div></body>",
                                       ".b{display:inline-block;width:40px;height:20px;background:#ff0000}")
        self.assertIn('row(key = "div-2-flow", flexWrap = 1', code)
        self.assertIn("width = 40.0, height = 20.0", code)
        self.assertNotIn("display mode is outside the subset", [entry[3] for entry in converter.unsupported])

    def test_inline_block_pill_keeps_its_fill_inside_a_sentence(self):
        code, _ = self.convert("<body><p>Status: <span class='pill'>Online</span> now</p></body>",
                               ".pill{display:inline-block;padding:2px 8px;background:#e6f4ea;border-radius:9px}")
        # A space beside the pill is a no-break space, so the row keeps it.
        self.assertIn('text("Status: "', code)
        self.assertIn('text("Online"', code)
        self.assertIn("fillColor = 0xE6F4EAFF, radius = 9.0", code)
        self.assertIn('text(" now"', code)

    def test_empty_inline_block_is_a_sized_box_in_its_line(self):
        code, _ = self.convert("<body><p>Hi <span class='dot'></span> there</p></body>",
                               ".dot{display:inline-block;width:8px;height:8px;border-radius:50%;background:#00ff00}")
        self.assertIn('box(key = "span-3", width = 8.0, height = 8.0', code)
        self.assertIn('flexWrap = 1', code)

    def test_styled_container_keeps_its_box_around_its_inline_blocks(self):
        code, _ = self.convert("<body><div class='bar'><span class='b'>A</span></div></body>",
                               ".bar{background:#333333;padding:8px}"
                               ".b{display:inline-block;width:30px;height:16px;background:#ffffff}")
        self.assertIn("padding = 8.0, fillColor = 0x333333FF", code)
        self.assertIn('row(key = "div-2-flow", flexWrap = 1', code)

    def test_inline_block_inside_a_span_in_text_is_reported(self):
        _, converter = self.convert("<body><p>A <span><span class='b'>x</span></span> B</p></body>",
                                    ".b{display:inline-block;width:30px}")
        rows = [entry for entry in converter.unsupported if entry[2] == "display: inline-block"]
        self.assertEqual(len(rows), 1)
        self.assertIn("its own width and height are not used", rows[0][3])
        self.assertEqual(rows[0][4], "approximated")

    def test_floated_inline_block_is_not_a_flow_atom(self):
        code, converter = self.convert("<body><div><span class='f'>x</span> text</div></body>",
                                       ".f{display:inline-block;float:left;width:30px}")
        self.assertNotIn("flexWrap = 1", code)
        self.assertNotIn("sits in its line of text", " ".join(entry[3] for entry in converter.unsupported))


class MixedContentTests(unittest.TestCase):
    """Inline content between block children lays out in place, in order, as anonymous blocks."""
    convert = InlineFlowTests.convert

    def test_text_after_a_block_keeps_its_place(self):
        code, _ = self.convert("<body><div><h3>Title</h3>Some text after</div></body>")
        self.assertLess(code.index('"Title"'), code.index('"Some text after"'))

    def test_text_and_a_span_between_blocks_are_one_text_node(self):
        code, _ = self.convert("<body><div><div>block</div>Say <span class='e'>hi</span> there</div></body>",
                               ".e{color:#f00}")
        self.assertEqual(sum(1 for line in code.splitlines() if '"Say hi there"' in line), 1)
        self.assertIn("textSpan(4, 6, color = 0xFF0000FF)", code)

    def test_atoms_between_blocks_share_one_row_in_their_place(self):
        code, _ = self.convert("<body><div><h3>Title</h3><span class='b'>one</span><span class='b'>two</span></div></body>",
                               ".b{display:inline-block;width:40px;height:20px;background:#ff0000}")
        self.assertLess(code.index('"Title"'), code.index("flexWrap = 1"))
        self.assertIn('row(key = "div-2-inline0", flexWrap = 1', code)
        self.assertEqual(code.count("width = 40.0, height = 20.0"), 2)

    def test_line_break_between_blocks_starts_a_new_line(self):
        code, _ = self.convert("<body><div><h3>T</h3>Line one<br>Line two</div></body>")
        self.assertLess(code.index('"Line one"'), code.index('"Line two"'))

    def test_empty_line_between_breaks_keeps_its_height(self):
        code, _ = self.convert("<body><div><h3>T</h3>a<br><br>b</div></body>")
        self.assertIn('text("", key = "div-2-inline0-line1"', code)

    def test_script_does_not_end_a_run_of_text(self):
        code, _ = self.convert("<body><div><h3>T</h3>Say <script>var x = 1;</script>hi</div></body>")
        self.assertIn('"Say hi"', code)
        self.assertNotIn("var x", code)

    def test_block_image_stays_a_block(self):
        code, _ = self.convert("<body><div><img class='x' src='a.png' width='20' height='20'><span>t</span></div></body>",
                               ".x{display:block}")
        self.assertNotIn("flexWrap = 1", code)

    def test_flex_text_keeps_its_order_among_items(self):
        code, _ = self.convert("<body><div class='f'><span>a</span>b</div></body>", ".f{display:flex}")
        self.assertLess(code.index('"a"'), code.index('"b"'))

    def test_text_beside_a_float_in_a_block_with_blocks_is_reported(self):
        _, converter = self.convert(
            "<body><div><div class='f'>F</div>Some text<div>block</div></div></body>", FLOAT)
        rows = [entry for entry in converter.unsupported if "beside a float" in entry[3]]
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0][4], "not wrapped")


if __name__ == "__main__":
    unittest.main()
