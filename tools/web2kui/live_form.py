#!/usr/bin/env python3
"""Convert the live form and verify native typing reaches DOM and vice versa."""

from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
KESTREL = Path(os.environ.get("KESTREL_BIN", ROOT.parent / "kestrel" / "target" / "release" / "kestrel"))
BUILD = ROOT / "build"


def run(command: list[str], env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(command, cwd=ROOT, env=env, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def main() -> int:
    evidence = ROOT / "evidence" / "G18"
    evidence.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="kui-form-") as directory:
        out = Path(directory)
        converted = run([sys.executable, "tools/web2kui/web2kui.py",
                         "tests/web-live/form", "-o", str(out),
                         "--width", "420", "--height", "300", "--live"])
        if converted.returncode != 0:
            print(converted.stdout)
            return 1
        library = f"{BUILD / 'engine'}:{BUILD / 'yoga'}:{BUILD / 'third_party' / 'quickjs'}:/opt/homebrew/lib"
        env = dict(os.environ, LIBRARY_PATH=library)
        built = run([str(KESTREL), "build", "--link", "kui", "--link", "yogacore",
                     "--link", "kui_quickjs", "--link", "c++", "--link", "SDL3",
                     "--link", "freetype", "--link", "harfbuzz", "--link", "unibreak",
                     "--link", "fribidi", "--link", "sqlite3", str(out / "app.kes"),
                     "-o", str(out / "app")], env=env)
        if built.returncode != 0:
            print(built.stdout)
            return 1
        tree = evidence / "live-form-tree.json"
        tree.unlink(missing_ok=True)
        script = out / "typing.jsonl"
        script.write_text('{"type":"click","x":100,"y":100}\n'
                          '{"type":"text","text":"Ada"}\n', encoding="utf-8")
        run_env = dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="6",
                       KUI_SCRIPT=str(script), KUI_TREE=str(tree),
                       KUI_SNAPSHOT=str(evidence / "live-form.png"))
        ran = run([str(out / "app")], env=run_env)
        if ran.returncode != 0 or not tree.exists():
            print(ran.stdout)
            return 1
        data = json.loads(tree.read_text(encoding="utf-8"))
        labels: dict[str, str] = {}
        def walk(node: dict) -> None:
            if node.get("key") in {"name", "greeting"}:
                labels[node["key"]] = node.get("text", "")
            for child in node.get("children", []):
                walk(child)
        for node in data.get("elements", []):
            walk(node)
        focus_pixel = [-1, -1, -1]
        try:
            from PIL import Image
            with Image.open(evidence / "live-form.png") as image:
                focus_pixel = list(image.convert("RGB").getpixel((100, 100)))
        except Exception:
            pass
        passed = (labels.get("name") == "Ada" and labels.get("greeting") == "Hello Ada"
                  and focus_pixel[1] > focus_pixel[0] + 20)
        (evidence / "live-form.txt").write_text(
            f"name: {labels.get('name')!r}\n"
            f"greeting: {labels.get('greeting')!r}\n"
            f"focus pixel: {focus_pixel}\npassed: {passed}\n",
            encoding="utf-8")
        print(json.dumps({"passed": passed, "labels": labels, "focus": focus_pixel}))
        return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
