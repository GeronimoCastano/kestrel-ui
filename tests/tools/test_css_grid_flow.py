"""Grid auto-placement flow behavior, independent of display access."""
import importlib.util
import re
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_grid_flow_subject", Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py"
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


class GridFlowTests(unittest.TestCase):
    def convert(self, html, css):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(source, out, 400, 400).convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    @staticmethod
    def grid_markup(count):
        return "<body><div class='grid'>" + "".join(
            f"<div>{index}</div>" for index in range(1, count + 1)) + "</div></body>"

    def test_column_flow_fills_top_to_bottom_in_two_columns(self):
        code, report = self.convert(
            self.grid_markup(4),
            ".grid{display:grid;grid-template-columns:100px 100px;"
            "grid-template-rows:20px 20px;grid-auto-flow:column}")
        placement = {position: text for position, text in cells(code).items() if text}
        self.assertEqual(placement, {(0, 0): ["1"], (1, 0): ["2"],
                                     (0, 1): ["3"], (1, 1): ["4"]})
        self.assertIn("Unsupported: 0", report)

    def test_column_flow_partial_last_column(self):
        code, report = self.convert(
            self.grid_markup(7),
            ".grid{display:grid;grid-template-columns:repeat(3,100px);"
            "grid-template-rows:repeat(3,20px);grid-auto-flow:column;gap:8px}")
        placement = {position: text for position, text in cells(code).items() if text}
        self.assertEqual(placement, {(0, 0): ["1"], (1, 0): ["2"], (2, 0): ["3"],
                                     (0, 1): ["4"], (1, 1): ["5"], (2, 1): ["6"],
                                     (0, 2): ["7"]})
        self.assertEqual(cells(code)[(1, 2)], [])
        self.assertEqual(cells(code)[(2, 2)], [])
        self.assertIn("Unsupported: 0", report)

    def test_row_flow_is_unchanged(self):
        code, _ = self.convert(
            self.grid_markup(7),
            ".grid{display:grid;grid-template-columns:repeat(3,100px);"
            "grid-template-rows:repeat(3,20px);gap:8px}")
        placement = {position: text for position, text in cells(code).items() if text}
        self.assertEqual(placement, {(0, 0): ["1"], (0, 1): ["2"], (0, 2): ["3"],
                                     (1, 0): ["4"], (1, 1): ["5"], (1, 2): ["6"],
                                     (2, 0): ["7"]})

    def test_column_dense_uses_column_flow(self):
        code, report = self.convert(
            self.grid_markup(7),
            ".grid{display:grid;grid-template-columns:repeat(3,100px);"
            "grid-template-rows:repeat(3,20px);grid-auto-flow:column dense}")
        placement = {position: text for position, text in cells(code).items() if text}
        self.assertEqual(placement, {(0, 0): ["1"], (1, 0): ["2"], (2, 0): ["3"],
                                     (0, 1): ["4"], (1, 1): ["5"], (2, 1): ["6"],
                                     (0, 2): ["7"]})
        self.assertIn("Unsupported: 0", report)

    def test_column_span_falls_back_to_row_flow_and_reports(self):
        code, report = self.convert(
            self.grid_markup(7),
            ".grid{display:grid;grid-template-columns:repeat(3,100px);"
            "grid-template-rows:repeat(3,20px);grid-auto-flow:column}"
            ".grid :nth-child(2){grid-column:span 2}")
        placement = {position: text for position, text in cells(code).items() if text}
        self.assertEqual(placement[(0, 0)], ["1"])
        self.assertEqual(placement[(0, 1)], ["2"])
        self.assertIn("explicit placement is not supported with grid-auto-flow: column", report)
        self.assertIn("| row flow |", report)

    def test_explicit_grid_row_falls_back_to_row_flow_and_reports(self):
        code, report = self.convert(
            self.grid_markup(5),
            ".grid{display:grid;grid-template-columns:repeat(2,100px);"
            "grid-template-rows:repeat(2,20px);grid-auto-flow:column}"
            ".grid :nth-child(3){grid-row:2}")
        self.assertIn("grid-row: 2", report)
        self.assertIn("explicit placement is not supported with grid-auto-flow: column", report)
        self.assertIn("| row flow |", report)
        self.assertEqual(cells(code)[(0, 0)], ["1"])

    def test_column_flow_rejects_implicit_columns(self):
        code, report = self.convert(
            self.grid_markup(4),
            ".grid{display:grid;grid-template-columns:100px 100px;"
            "grid-template-rows:20px;grid-auto-flow:column}")
        self.assertIn("implicit columns", report)
        self.assertIn("| row flow |", report)
        self.assertEqual(cells(code)[(0, 0)], ["1"])


if __name__ == "__main__":
    unittest.main()
