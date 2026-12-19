import importlib.util
import json
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("fuzz_converter", ROOT / "tools" / "fuzz_converter.py")
fuzz = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(fuzz)


class ConverterFuzz(unittest.TestCase):
    def test_adversarial_static_and_live_seeds_do_not_crash(self):
        cases = []
        for name, html, css, js in fuzz.SEEDS:
            cases.append(fuzz.run_seed(name, html, css, js, False))
            cases.append(fuzz.run_seed(name, html, css, js, True))
        failures = [case for case in cases if case["status"] != "ok"]
        self.assertEqual(failures, [])

if __name__ == "__main__":
    unittest.main()
