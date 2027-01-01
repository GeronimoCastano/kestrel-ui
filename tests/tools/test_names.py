"""Every public name of Kestrel UI is written in camelCase, as `isOpen` is.

A test cannot tell one word from two that run together, so a name without a capital has to stand in single_words.txt.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORDS = Path(__file__).with_name("single_words.txt")
DECLARATION = re.compile(r"\s*public\s+(?:(?:pure|static|mut|var|let|const|async|function)\s+)+(\w+)")
PARAMETER = re.compile(r"(\w+) : ")


def public_names():
    names = {}
    for path in sorted((ROOT / "kui").rglob("*.kes")):
        text = path.read_text(encoding="utf-8")
        for found in DECLARATION.finditer(text):
            names.setdefault(found[1], path.name)
            # The parameters, up to the end of the declaration's own parentheses.
            at, depth = found.end(), 0
            while at < len(text) and (text[at] != "(" or depth) and text[at] not in "\n:=":
                depth += {"[": 1, "]": -1}.get(text[at], 0)
                at += 1
            if text[at:at + 1] != "(":
                continue
            start, depth = at, 0
            while at < len(text):
                depth += {"(": 1, ")": -1}.get(text[at], 0)
                at += 1
                if depth == 0:
                    break
            for name in PARAMETER.findall(re.sub(r"//.*", "", text[start:at])):
                names.setdefault(name, path.name)
    return names


class Names(unittest.TestCase):
    def test_public_names_are_camel_case(self):
        words = set(WORDS.read_text(encoding="utf-8").split())
        wrong = []
        for name, place in public_names().items():
            inner = name.strip("_")
            if inner == inner.upper():
                continue
            if "_" in inner or inner == inner.lower() and len(inner) > 2 and inner not in words:
                wrong.append(f"{name} in {place}")
        self.assertEqual(wrong, [], "write names of two words in camelCase, and add a single word to single_words.txt")


if __name__ == "__main__":
    unittest.main()
