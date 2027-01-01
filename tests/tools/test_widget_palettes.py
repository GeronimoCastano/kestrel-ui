"""Every control of kui.widgets takes a theme and draws only with its colours."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CONTROL = re.compile(r"^public function (\w+)\((.*?)\) : Node\b", re.M | re.S)


def controls(name):
    text = (ROOT / "kui" / name).read_text(encoding="utf-8")
    code = "\n".join(line for line in text.splitlines() if not line.startswith("//"))
    return {name: " ".join(parameters.split()) for name, parameters in CONTROL.findall(code)}


class WidgetPalettes(unittest.TestCase):
    def test_every_control_takes_a_theme(self):
        themed = controls("widgets.kes")
        del themed["qrCode"]  # always dark on white, as cameras want it
        self.assertGreater(len(themed), 20)
        for name, parameters in themed.items():
            with self.subTest(name):
                self.assertIn(", theme : WidgetTheme = W_APP", parameters)

    def test_colours_come_from_the_theme(self):
        text = (ROOT / "kui/widgets.kes").read_text(encoding="utf-8")
        body = text[text.index("function ink("):]
        self.assertEqual(re.findall(r"0x[0-9A-Fa-f]{8}", body), [])


if __name__ == "__main__":
    unittest.main()
