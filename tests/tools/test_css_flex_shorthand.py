"""CSS `flex` shorthand semantics in the HTML/CSS converter.

The converter expands the shorthand before emitting grow, shrink and
flexBasis, so these tests cover the expansion helper and the generated
Kestrel source for every supported form.
"""
import importlib.util
import re
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_flex_tests_subject", Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py"
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


def node_call(code: str, key: str) -> str:
    """Return one generated node call, ignoring nested child calls."""
    marker = f'key = "{key}"'
    stack: list[int] = []
    for index, char in enumerate(code):
        if char == "(":
            stack.append(index)
        elif char == ")" and stack:
            start = stack.pop()
            if marker in code[start:index]:
                while start > 0 and (code[start - 1].isalnum() or code[start - 1] == "_"):
                    start -= 1
                return code[start:index + 1]
    raise AssertionError(f"no node call for {key}")


def node_args(call: str) -> dict[str, str]:
    head = call.split("children = [", 1)[0]
    return dict(re.findall(r"(\w+) = ([^,]+)", head))


class FlexConversion(unittest.TestCase):
    def convert(self, html: str, css: str) -> str:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source, out = Path(temp.name) / "source", Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(source, out, 320, 120).convert()
        return (out / "app.kes").read_text()

    def item_args(self, declaration: str) -> dict[str, str]:
        code = self.convert(
            '<body><div class="row"><div class="cell">cell</div></div></body>',
            "body{margin:0;padding:0}"
            ".row{display:flex;width:300px;height:40px}"
            f".cell{{{declaration};height:20px}}")
        return node_args(node_call(code, "div-3"))


class FlexShorthandForms(FlexConversion):
    CASES = (
        ("flex:none", "0.0", "0", None),
        ("flex:auto", "1.0", "1", None),
        ("flex:initial", "0.0", "1", None),
        ("flex:2", "2.0", "1", "0.0"),
        ("flex:2 3", "2.0", "3", "0.0"),
        ("flex:2 40px", "2.0", "1", "40.0"),
        ("flex:2 3 40px", "2.0", "3", "40.0"),
        ("flex:1 1 80px", "1.0", "1", "80.0"),
        ("flex:0 0 auto", "0.0", "0", None),
        ("flex:0 0 30%", "0.0", "0", "90.0"),
    )

    def test_every_supported_form(self):
        for declaration, grow, shrink, basis in self.CASES:
            with self.subTest(flex=declaration):
                args = self.item_args(declaration)
                self.assertEqual(float(args.get("grow")), float(grow))
                self.assertEqual(float(args.get("shrink")), float(shrink))
                if basis is None:
                    self.assertNotIn("flexBasis", args)
                else:
                    self.assertEqual(args.get("flexBasis"), basis)

    def test_fractional_grow(self):
        args = self.item_args("flex:.5")
        self.assertEqual(float(args.get("grow")), 0.5)
        self.assertEqual(float(args.get("shrink")), 1)
        self.assertEqual(args.get("flexBasis"), "0.0")

    def test_calc_basis_resolves_against_the_row_width(self):
        args = self.item_args("flex:1 1 calc(25% - 10px)")
        self.assertEqual(float(args.get("grow")), 1.0)
        self.assertEqual(float(args.get("shrink")), 1)
        self.assertEqual(args.get("flexBasis"), "65.0")

    def test_bare_basis(self):
        args = self.item_args("flex:25%")
        self.assertEqual(float(args.get("grow")), 1.0)
        self.assertEqual(float(args.get("shrink")), 1)
        self.assertEqual(args.get("flexBasis"), "75.0")

    def test_helper_exposes_the_same_expansion(self):
        self.assertEqual(web.flex_shorthand_values("none"), (0.0, 0.0, "auto"))
        self.assertEqual(web.flex_shorthand_values("auto"), (1.0, 1.0, "auto"))
        self.assertEqual(web.flex_shorthand_values("initial"), (0.0, 1.0, "auto"))
        self.assertEqual(web.flex_shorthand_values("2"), (2.0, 1.0, "0%"))
        self.assertEqual(web.flex_shorthand_values("2 3"), (2.0, 3.0, "0%"))
        self.assertEqual(web.flex_shorthand_values("2 40px"), (2.0, 1.0, "40px"))
        self.assertEqual(web.flex_shorthand_values("2 3 40px"), (2.0, 3.0, "40px"))
        self.assertEqual(web.flex_shorthand_values("garbage tokens"), (None, None, None))
        self.assertEqual(web.flex_shrink(web.Style({"flex": "none"})), 0.0)
        self.assertEqual(web.flex_shrink(web.Style({"flex": "auto"})), 1.0)
        self.assertEqual(web.flex_shrink(web.Style({"flex": "2 3"})), 3.0)


class FlexLonghandPrecedence(FlexConversion):
    def test_grow_longhand_wins_after_the_shorthand(self):
        args = self.item_args("flex:1;flex-grow:3")
        self.assertEqual(float(args.get("grow")), 3.0)
        self.assertEqual(float(args.get("shrink")), 1)
        self.assertEqual(args.get("flexBasis"), "0.0")

    def test_grow_longhand_wins_before_the_shorthand(self):
        args = self.item_args("flex-grow:3;flex:1")
        self.assertEqual(float(args.get("grow")), 3.0)
        self.assertEqual(float(args.get("shrink")), 1)
        self.assertEqual(args.get("flexBasis"), "0.0")

    def test_shrink_longhand_wins_before_and_after(self):
        for declaration in ("flex:none;flex-shrink:2", "flex-shrink:2;flex:none"):
            with self.subTest(declaration=declaration):
                args = self.item_args(declaration)
                self.assertEqual(float(args.get("grow")), 0.0)
                self.assertEqual(float(args.get("shrink")), 2)
                self.assertNotIn("flexBasis", args)

    def test_basis_longhand_wins_before_and_after(self):
        for declaration in ("flex:1 1 80px;flex-basis:40px",
                            "flex-basis:40px;flex:1 1 80px"):
            with self.subTest(declaration=declaration):
                args = self.item_args(declaration)
                self.assertEqual(float(args.get("grow")), 1.0)
                self.assertEqual(float(args.get("shrink")), 1)
                self.assertEqual(args.get("flexBasis"), "40.0")

    def test_auto_basis_longhand_overrides_the_shorthand(self):
        for declaration in ("flex:1 1 80px;flex-basis:auto",
                            "flex-basis:auto;flex:1 1 80px"):
            with self.subTest(declaration=declaration):
                args = self.item_args(declaration)
                self.assertEqual(float(args.get("grow")), 1.0)
                self.assertEqual(float(args.get("shrink")), 1)
                self.assertNotIn("flexBasis", args)

    def test_all_three_longhands_win_together(self):
        args = self.item_args("flex:1;flex-grow:2;flex-shrink:3;flex-basis:50px")
        self.assertEqual(float(args.get("grow")), 2.0)
        self.assertEqual(float(args.get("shrink")), 3)
        self.assertEqual(args.get("flexBasis"), "50.0")


class FlexRow(FlexConversion):
    def test_row_applies_each_shorthand_to_its_item(self):
        code = self.convert(
            '<body><div class="row">'
            '<div class="a"></div><div class="b"></div>'
            '<div class="c"></div><div class="d"></div>'
            '</div></body>',
            "body{margin:0;padding:0}"
            ".row{display:flex;width:260px;height:60px;gap:8px}"
            ".row div{height:40px}"
            ".a{flex:1;background:#38bdf8}"
            ".b{flex:2;background:#22c55e}"
            ".c{flex:none;width:40px;background:#f472b6}"
            ".d{flex:1 1 80px;background:#eab308}")
        row = node_args(node_call(code, "div-2"))
        self.assertIn("row(", node_call(code, "div-2"))
        self.assertEqual(row.get("gap"), "8.0")
        self.assertEqual(row.get("width"), "260.0")

        a = node_args(node_call(code, "div-3"))
        self.assertEqual(float(a.get("grow")), 1.0)
        self.assertEqual(float(a.get("shrink")), 1)
        self.assertEqual(a.get("flexBasis"), "0.0")

        b = node_args(node_call(code, "div-4"))
        self.assertEqual(float(b.get("grow")), 2.0)
        self.assertEqual(float(b.get("shrink")), 1)
        self.assertEqual(b.get("flexBasis"), "0.0")

        c = node_args(node_call(code, "div-5"))
        self.assertEqual(float(c.get("grow")), 0.0)
        self.assertEqual(float(c.get("shrink")), 0)
        self.assertNotIn("flexBasis", c)

        d = node_args(node_call(code, "div-6"))
        self.assertEqual(float(d.get("grow")), 1.0)
        self.assertEqual(float(d.get("shrink")), 1)
        self.assertEqual(d.get("flexBasis"), "80.0")


if __name__ == "__main__":
    unittest.main()
