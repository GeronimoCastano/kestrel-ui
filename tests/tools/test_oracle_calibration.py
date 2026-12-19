import sys
import unittest
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import design_compare  # noqa: E402

TREE = {"elements": [{"key": "root", "frame": [0, 0, 64, 64], "children": []}]}


def scene() -> Image.Image:
    image = Image.new("RGB", (64, 64), "white")
    ImageDraw.Draw(image).rectangle((10, 10, 40, 40), fill="black")
    return image


class OracleCalibrationTests(unittest.TestCase):
    def test_identical_capture_is_accepted(self):
        metrics = design_compare.structural_metrics(scene(), scene(), TREE)
        self.assertEqual(metrics["edge_f1_percent"], 100.0)
        self.assertEqual(metrics["content_weighted_error_percent"], 0.0)

    def test_one_pixel_shift_is_detected(self):
        browser = scene()
        native = Image.new("RGB", (64, 64), "white")
        native.paste(browser.crop((11, 0, 64, 64)), (0, 0))
        metrics = design_compare.structural_metrics(browser, native, TREE)
        self.assertLess(metrics["edge_f1_percent"], 50.0)
        self.assertGreater(metrics["content_weighted_error_percent"], 1.0)
        self.assertGreater(metrics["block_p95_error_percent"], 1.0)

    def test_dropped_rectangle_is_detected(self):
        browser = scene()
        native = Image.new("RGB", (64, 64), "white")
        metrics = design_compare.structural_metrics(browser, native, TREE)
        self.assertEqual(metrics["edge_f1_percent"], 0.0)
        self.assertGreater(metrics["content_weighted_error_percent"], 10.0)
        self.assertGreater(metrics["block_p95_error_percent"], 10.0)


if __name__ == "__main__":
    unittest.main()
