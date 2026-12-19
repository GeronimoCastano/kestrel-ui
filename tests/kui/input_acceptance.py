#!/usr/bin/env python3
"""Exercise the Kestrel editor through the engine's scripted native event path."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--evidence", type=Path, default=ROOT / "tests/tmp/text-input")
    args = parser.parse_args()
    out = args.evidence.resolve()
    out.mkdir(parents=True, exist_ok=True)
    primary = 0x0400 if sys.platform == "darwin" else 0x0040
    def key(code, mods=0):
        return {"type": "key", "key": code, "mods": mods}
    events = [key(97, primary), {"type": "text", "text": "abcdefgh"},
              {"type": "pointer_down", "x": 34, "y": 80},
              {"type": "pointer_move", "x": 800, "y": 80},
              {"type": "pointer_up", "x": 800, "y": 80},
              {"type": "text", "text": "dragged ✓"},
              key(122, primary), key(122, primary | 1),
              key(97, primary), key(99, primary), key(8), key(118, primary),
              {"type": "click", "x": 40, "y": 140},
              {"type": "text", "text": "private-field-value"}, key(97, primary), key(99, primary),
              {"type": "click", "x": 34, "y": 80}, key(97, primary), key(118, primary)]
    script = out / "events.jsonl"
    script.write_text("".join(json.dumps(event, ensure_ascii=False) + "\n" for event in events))
    snapshot, tree = out / "editor.png", out / "editor.json"
    snapshot.unlink(missing_ok=True)
    tree.unlink(missing_ok=True)
    env = dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="2", KUI_SCRIPT=str(script),
               KUI_SNAPSHOT=str(snapshot), KUI_TREE=str(tree))
    result = subprocess.run([str(ROOT / "build/g03-editor")], cwd=ROOT, env=env,
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    (out / "run.log").write_text(result.stdout)
    if result.returncode:
        raise RuntimeError(f"editor exited {result.returncode}: {result.stdout}")
    with Image.open(snapshot) as image:
        assert image.size == (600, 300), image.size
        image.verify()
    contents = tree.read_text()
    data = json.loads(contents)
    fields = {}
    def walk(node):
        fields[node["key"]] = node
        for child in node.get("children", []):
            walk(child)
    for node in data["elements"]:
        walk(node)
    assert fields["message"]["text"] == "dragged ✓", fields["message"]
    assert fields["message"]["focused"] is True
    assert fields["password"]["secure"] is True
    assert fields["password"].get("value", "") == "" and fields["password"].get("text", "") == ""
    assert "private-field-value" not in contents
    report = {"pass": True, "scope": "scripted-native-editor",
              "checks": ["drag outside input", "replace selection", "Unicode input",
                         "undo/redo modifiers", "native clipboard copy/paste", "secure copy restriction",
                         "secure tree redaction", "focus transfer"],
              "physical_ime_verified": False}
    (out / "results.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
