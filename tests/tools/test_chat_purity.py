"""Every implemented app uses only the safe framework boundary."""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class AppPurity(unittest.TestCase):
    def test_apps_have_no_c_import_or_unsafe(self):
        files = sorted((ROOT / "apps").rglob("*.kes"))
        self.assertTrue(files)
        for path in files:
            source = path.read_text(encoding="utf-8")
            with self.subTest(file=str(path.relative_to(ROOT))):
                self.assertNotIn("import c ", source)
                self.assertNotIn("import std.c", source)
                self.assertNotIn("unsafe", source)


if __name__ == "__main__":
    unittest.main()
