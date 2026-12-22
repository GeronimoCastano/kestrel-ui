"""kui.widgetslight gives every control of kui.widgets under its old name, with the light theme."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CONTROL = re.compile(r"^public function (\w+)\((.*?)\) : Node\b(.*?)(?=^\S|\Z)", re.M | re.S)


def controls(name):
    text = (ROOT / "kui" / name).read_text(encoding="utf-8")
    code = "\n".join(line for line in text.splitlines() if not line.startswith("//"))
    return {name: (" ".join(parameters.split()), " ".join(body.split()))
            for name, parameters, body in CONTROL.findall(code)}


class WidgetPalettes(unittest.TestCase):
    def test_every_control_takes_a_theme(self):
        for name, (parameters, _) in controls("widgets.kes").items():
            with self.subTest(name):
                self.assertTrue(parameters.endswith(", theme : WidgetTheme = W_DARK"), parameters)

    def test_the_light_names_match(self):
        themed, light = controls("widgets.kes"), controls("widgetslight.kes")
        self.assertGreater(len(themed), 20)
        self.assertEqual(sorted(themed), sorted(light))
        for name, (parameters, body) in light.items():
            with self.subTest(name):
                self.assertEqual(parameters + ", theme : WidgetTheme = W_DARK", themed[name][0])
                given = re.findall(r"(?:^|, )(?:move )?(\w+) :", parameters)
                self.assertEqual(body, f"= widgets.{name}({', '.join(given)}, theme = widgets.W_LIGHT)")

    def test_colours_come_from_the_theme(self):
        text = (ROOT / "kui/widgets.kes").read_text(encoding="utf-8")
        body = text[text.index("function ink("):]
        self.assertEqual(re.findall(r"0x[0-9A-Fa-f]{8}", body), ["0xFFFFFF00"])


if __name__ == "__main__":
    unittest.main()
