"""The light widgets are the dark ones with other colours, so a fix to one palette reaches both."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def shared(name):
    """The module without its colour constants, with the names that differ by design made equal."""
    text = (ROOT / "kui" / name).read_text(encoding="utf-8")
    text = re.sub(r"0x[0-9A-Fa-f]{8}", "COLOUR", text)
    return text.replace("kui.widgetslight", "kui.widgets").replace("light-palette", "dark-palette")


class WidgetPalettes(unittest.TestCase):
    def test_the_palettes_share_their_code(self):
        def code(name):
            return [line for line in shared(name).splitlines() if not line.startswith("//")]
        self.assertEqual(code("widgets.kes"), code("widgetslight.kes"))

    def test_the_palettes_differ(self):
        self.assertNotEqual((ROOT / "kui/widgets.kes").read_text(encoding="utf-8"),
                            (ROOT / "kui/widgetslight.kes").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
