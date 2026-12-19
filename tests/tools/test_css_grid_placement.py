"""Explicit grid row placement and grid track alignment in row flow."""
import importlib.util
import re
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_grid_placement_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)


def cells(code):
    """Map (row, column) to the text of the grid cell at that position."""
    result = {}
    for match in re.finditer(r'row\(key = "[^"]*-cell-(\d+)-(\d+)"', code):
        depth = 0
        end = match.start()
        while end < len(code):
            if code[end] == "(":
                depth += 1
            elif code[end] == ")":
                depth -= 1
                if depth == 0:
                    break
            end += 1
        block = code[match.start():end + 1]
        result[(int(match.group(1)), int(match.group(2)))] = re.findall(r'text\("([^"]*)"', block)
    return result


def grid_column_args(code):
    match = re.search(r'column\(key = "[^"]+-grid", (.*?), children = \[', code, re.S)
    return match.group(1) if match else ""


def grid_row_args(code):
    return {int(index): args for index, args in
            re.findall(r'row\(key = "[^"]+-grid-row-(\d+)", (.*?), children = \[', code, re.S)}


class GridPlacementTests(unittest.TestCase):
    def convert(self, body, css):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(f"<body>{body}</body>", encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(source, out, 400, 400).convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    @staticmethod
    def items(*names):
        return "<div class=\"grid\">" + "".join(
            f"<div>{name}</div>" for name in names) + "</div>"

    def test_grid_row_start_places_item_on_requested_line(self):
        code, report = self.convert(
            self.items("a", "b"),
            ".grid{display:grid;grid-template-columns:120px;"
            "grid-template-rows:30px 30px;gap:6px}"
            ".grid div:nth-child(1){grid-row:2}"
            ".grid div:nth-child(2){grid-row:1}")
        placement = {position: text for position, text in cells(code).items() if text}
        self.assertEqual(placement, {(0, 0): ["b"], (1, 0): ["a"]})
        self.assertIn("Unsupported: 0", report)

    def test_grid_row_span_reserves_rows_before_auto_flow(self):
        code, report = self.convert(
            self.items("red", "green"),
            ".grid{display:grid;grid-template-columns:100px;"
            "grid-template-rows:30px 30px 30px;gap:8px}"
            ".grid div:nth-child(1){grid-row:span 2}")
        placement = {position: text for position, text in cells(code).items() if text}
        self.assertEqual(placement, {(0, 0): ["red"], (2, 0): ["green"]})
        # 30 + 8 + 30: the span forces the auto-height item across both rows.
        self.assertIn("height = 68.0", code)
        self.assertIn("Unsupported: 0", report)

    def test_grid_row_end_line_sets_the_span(self):
        code, report = self.convert(
            self.items("red", "green"),
            ".grid{display:grid;grid-template-columns:100px;"
            "grid-template-rows:30px 30px 30px;gap:8px}"
            ".grid div:nth-child(1){grid-row:1 / 3}")
        placement = {position: text for position, text in cells(code).items() if text}
        self.assertEqual(placement, {(0, 0): ["red"], (2, 0): ["green"]})
        self.assertIn("height = 68.0", code)
        self.assertIn("Unsupported: 0", report)

    def test_overlapping_explicit_placements_are_reported_and_not_stacked(self):
        code, report = self.convert(
            self.items("a", "b"),
            ".grid{display:grid;grid-template-columns:80px 80px;"
            "grid-template-rows:30px 30px;gap:6px}"
            ".grid div:nth-child(1){grid-row:1;grid-column:1}"
            ".grid div:nth-child(2){grid-row:1;grid-column:1}")
        self.assertIn("overlapping grid placements are not supported", report)
        self.assertIn("| auto placement |", report)
        placement = {position: text for position, text in cells(code).items() if text}
        self.assertEqual(placement[(0, 0)], ["a"])
        self.assertEqual(placement[(0, 1)], ["b"])

    def test_justify_items_centers_a_single_implicit_column(self):
        code, report = self.convert(
            self.items("a", "b"),
            ".grid{display:grid;justify-items:center;width:200px;padding:5px}"
            ".grid div{width:40px;height:20px}")
        self.assertIn("align = 2", code)
        self.assertIn("Unsupported: 0", report)

    def test_justify_items_start_and_end_on_a_single_column(self):
        for value, expected in (("start", 1), ("end", 3)):
            code, report = self.convert(
                self.items("a"),
                f".grid{{display:grid;justify-items:{value};width:200px}}"
                ".grid div{width:40px;height:20px}")
            self.assertIn(f"align = {expected}", code)
            self.assertIn("Unsupported: 0", report)

    def test_align_content_distributes_grid_rows(self):
        for value, expected in (("start", 1), ("center", 2), ("end", 3),
                                 ("space-between", 4)):
            code, report = self.convert(
                self.items("a", "b"),
                ".grid{display:grid;grid-template-columns:60px 60px;"
                "grid-template-rows:20px 20px;gap:6px;height:160px;"
                f"align-content:{value}}}")
            self.assertIn(f"justify = {expected}", grid_column_args(code))
            self.assertIn("Unsupported: 0", report)

    def test_justify_content_distributes_grid_tracks(self):
        for value, expected in (("start", 1), ("center", 2), ("end", 3),
                                 ("space-between", 4)):
            code, report = self.convert(
                self.items("a", "b"),
                ".grid{display:grid;grid-template-columns:50px 50px;"
                f"gap:8px;width:300px;justify-content:{value}}}")
            for row in grid_row_args(code).values():
                self.assertIn(f"justify = {expected}", row)
            self.assertIn("Unsupported: 0", report)

    def test_two_value_gap_uses_row_gap_between_grid_rows(self):
        code, report = self.convert(
            self.items("a", "b"),
            ".grid{display:grid;grid-template-columns:60px 60px;"
            "grid-template-rows:20px 20px;gap:4px 10px}")
        self.assertIn("gap = 4.0", grid_column_args(code))
        self.assertTrue(all("gap = 10.0" in row for row in grid_row_args(code).values()))
        self.assertIn("Unsupported: 0", report)

    def test_unsupported_named_line_is_reported_not_ignored(self):
        code, report = self.convert(
            self.items("a"),
            ".grid{display:grid;grid-template-columns:80px;"
            "grid-template-rows:30px 30px}"
            ".grid div{grid-row:header / span 2}")
        self.assertIn("named grid lines are not supported", report)
        self.assertIn("grid-row: header / span 2", report)

    def test_row_placement_beyond_declared_rows_is_reported(self):
        code, report = self.convert(
            self.items("a"),
            ".grid{display:grid;grid-template-columns:80px;"
            "grid-template-rows:30px 30px}"
            ".grid div{grid-row:3}")
        self.assertIn("grid row placement needs implicit tracks", report)
        self.assertIn("| auto placement |", report)

    def test_row_span_with_centered_vertical_alignment_is_reported(self):
        code, report = self.convert(
            self.items("a"),
            ".grid{display:grid;grid-template-columns:80px;"
            "grid-template-rows:30px 30px;gap:4px}"
            ".grid div{grid-row:span 2;align-self:center}")
        self.assertIn("row span with non-stretch vertical alignment is not supported", report)
        self.assertIn("| stretch |", report)

    def test_row_span_across_auto_tracks_is_reported(self):
        code, report = self.convert(
            self.items("a", "b"),
            ".grid{display:grid;grid-template-columns:80px;"
            "grid-template-rows:auto auto;gap:4px}"
            ".grid div:nth-child(1){grid-row:span 2}")
        self.assertIn("row span crosses auto-sized tracks", report)


if __name__ == "__main__":
    unittest.main()
