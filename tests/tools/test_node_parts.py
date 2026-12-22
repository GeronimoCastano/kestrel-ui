"""A `Node` keeps its rarely used settings in optional parts, made only when a setting is in use.

A setting that its part's check forgets would be dropped without an error, and one that no emitter
reads would do nothing. These checks read the source, so a new setting cannot miss either place.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
UI = (ROOT / "kui/ui.kes").read_text(encoding="utf-8")
SESSION = (ROOT / "kui/session.kes").read_text(encoding="utf-8")
PARTS = re.findall(r"public final (\w+) : Option\[Box\[(\w+)\]\]", UI)


def body(source, start):
    at = source.index(start)
    return source[at:source.index("\n}\n", at)]


class NodeParts(unittest.TestCase):
    def test_every_setting_makes_its_part(self):
        node = body(UI, "public class Node {")
        self.assertEqual(len(PARTS), 6)
        for name, kind in PARTS:
            fields = re.findall(r"public final (\w+) :", body(UI, f"public class {kind} {{"))
            title = name[0].upper() + name[1:]
            check = node[node.index(f"let any{title}"):node.index(f"this.{name} = if")]
            used = set(re.findall(r"\b[a-z]\w+", check))
            made = re.search(rf"box\({kind}\((.*?)\)\)\)", node, re.S)[1]
            self.assertGreater(len(fields), 10)
            self.assertEqual([f for f in fields if f not in used], [], f"{kind}: settings the check forgets")
            self.assertEqual(re.findall(r"\w+", made), fields, f"{kind}: arguments out of order")

    def test_every_setting_reaches_the_engine(self):
        for name, kind in PARTS:
            title = name[0].upper() + name[1:]
            emitter = body(SESSION, f"function emit{title}(")
            whole = emitter + body(SESSION, "function emitPalette(")
            fields = re.findall(r"public final (\w+) :", body(UI, f"public class {kind} {{"))
            unsent = [f for f in fields if not re.search(rf"\b{name}\.{f}\b", whole)]
            self.assertEqual(unsent, [], f"{kind}: settings that never reach the engine")
            self.assertIn(f"emit{title}(app, handle, node, {name}, palette)?", body(SESSION, "function emitPalette("))


if __name__ == "__main__":
    unittest.main()
