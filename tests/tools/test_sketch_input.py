"""A sketch's input field has to accept typing.

The sketch runner rebuilds the tree from a pure view every frame, so text typed into a field was
being overwritten as soon as it was written: the field showed no caret and accepted nothing. The
runner now services editing for the focused input and writes the edit buffer back after each
rebuild. This builds a one-field sketch, clicks the field, types, and reads the text back from the
tree dump.
"""

import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
KESTREL = os.environ.get("KESTREL_BIN") or os.path.join(ROOT, "..", "kestrel", "target", "release", "kestrel")
LINKS = ["kui", "yogacore", "c++", "SDL3", "freetype", "harfbuzz", "unibreak", "fribidi", "sqlite3"]

SKETCH = """
import kui.ui.{Node, column, input}
import kui.sketch.{sketch}
function view(n : Int) : Node =
    column(width = 300.0, height = 200.0, fillColor = 0xFFFFFFFF, padding = 20.0, children = [
        input("", key = "field", width = 200.0, height = 40.0),
    ])
match sketch("input", 300, 200, view) { RuntimeError.Io(message) => print(message), _ => {}, }
"""

SCRIPT = [
    {"type": "wait", "frames": 3},
    {"type": "pointer_move", "x": 100, "y": 40},
    {"type": "click", "x": 100, "y": 40},
    {"type": "wait", "frames": 3},
    {"type": "text", "text": "abc"},
    {"type": "wait", "frames": 4},
]


def find(node, key):
    if isinstance(node, dict):
        if node.get("key") == key:
            return node
        for child in node.get("children") or []:
            found = find(child, key)
            if found:
                return found
    return None


@unittest.skipUnless(os.path.exists(KESTREL), "kestrel toolchain not built")
class SketchInput(unittest.TestCase):
    def test_typing_reaches_the_field(self):
        work = tempfile.mkdtemp(prefix="kui-input-")
        self.addCleanup(shutil.rmtree, work, True)
        source = os.path.join(work, "app.kes")
        binary = os.path.join(work, "app")
        tree = os.path.join(work, "tree.json")
        script = os.path.join(work, "script.jsonl")
        with open(source, "w", encoding="utf-8") as handle:
            handle.write(SKETCH)
        with open(script, "w", encoding="utf-8") as handle:
            for step in SCRIPT:
                handle.write(json.dumps(step) + "\n")
        build = subprocess.run(
            [KESTREL, "build"] + sum((["--link", link] for link in LINKS), []) + [source, "-o", binary],
            cwd=ROOT, capture_output=True, text=True,
            env=os.environ | {"LIBRARY_PATH": "/opt/homebrew/lib:%s/build/engine:%s/build/yoga:"
                              "%s/build/third_party/quickjs:%s"
                              % (ROOT, ROOT, ROOT, os.environ.get("LIBRARY_PATH", ""))},
        )
        self.assertEqual(build.returncode, 0, build.stderr[-2000:])
        run = subprocess.run(
            [binary], capture_output=True, text=True,
            env=os.environ | {"KUI_HEADLESS": "1", "KUI_FRAMES": "16", "KUI_SCALE": "1",
                              "KUI_SCRIPT": script, "KUI_TREE": tree, "KUI_TREE_PRECISE": "1"},
        )
        self.assertEqual(run.returncode, 0, run.stderr[-2000:])
        with open(tree, encoding="utf-8") as handle:
            dump = json.load(handle)
        field = None
        for element in dump.get("elements") or []:
            field = find(element, "field")
            if field:
                break
        self.assertIsNotNone(field, "field missing from the tree")
        self.assertTrue(field.get("focused"), "the click did not focus the field")
        self.assertEqual(field.get("value"), "abc", "typing did not reach the field")
        with open(script, "a", encoding="utf-8") as handle:
            handle.write(json.dumps({"type": "click", "x": 275, "y": 170}) + "\n")
        subprocess.run([binary], check=True, env=os.environ | {
            "KUI_HEADLESS": "1", "KUI_FRAMES": "20", "KUI_SCALE": "1",
            "KUI_SCRIPT": script, "KUI_TREE": tree})
        with open(tree, encoding="utf-8") as handle:
            blurred = find(json.load(handle)["elements"][0], "field")
        self.assertFalse(blurred.get("focused", False))
        self.assertEqual(blurred.get("value"), "abc")


if __name__ == "__main__":
    unittest.main()
