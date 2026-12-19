import json
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import fidelity_attribute as attr  # noqa: E402


class FidelityAttributionTests(unittest.TestCase):
    def test_region_masks_prioritise_text_over_geometry(self):
        nodes = [
            {"kind": 3, "role": "group", "frame": [0, 0, 8, 8]},
            {"kind": 4, "role": "text", "frame": [0, 0, 4, 4]},
            {"kind": 1, "role": "group", "frame": [10, 0, 2, 2]},
        ]
        region = attr.masks((16, 16), nodes)
        self.assertTrue(region["text"][0, 0])
        self.assertFalse(region["geometry"][0, 0])
        self.assertTrue(region["geometry"][7, 7])
        self.assertTrue(region["compositing"][15, 15])

    def test_measure_writes_region_counts(self):
        with tempfile.TemporaryDirectory() as tmp:
            evidence = Path(tmp)
            browser = Image.new("RGB", (16, 16), (0, 0, 0))
            native = Image.new("RGB", (16, 16), (0, 0, 0))
            native.paste((255, 0, 0), (0, 0, 4, 4))
            browser.save(evidence / "d-browser-srgb.png")
            native.save(evidence / "d-native-srgb.png")
            (evidence / "d-native.json").write_text(json.dumps({
                "elements": [{"key": "root", "kind": 4, "role": "text", "frame": [0, 0, 4, 4]}]
            }))
            (evidence / "report.json").write_text(json.dumps({"designs": [{"design": "d"}]}))
            text = attr.measure(evidence)
            self.assertIn("Changed pixels: 16", text)
            self.assertIn("| text | 16 | 100.0% |", text)
            self.assertTrue((evidence / "ATTRIBUTION.md").exists())


if __name__ == "__main__":
    unittest.main()
