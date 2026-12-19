#!/usr/bin/env python3
"""Verify native hover/focus state dispatches into converted DOM listeners."""

from __future__ import annotations

import json
import os
import shutil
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


def labels(tree: Path) -> dict[str, str]:
    data = json.loads(tree.read_text(encoding="utf-8"))
    found: dict[str, str] = {}
    def walk(node: dict) -> None:
        if node.get("key") == "out":
            found["out"] = node.get("text", "")
        for child in node.get("children", []):
            walk(child)
    for node in data.get("elements", []):
        walk(node)
    return found


def main() -> int:
    evidence = ROOT / "evidence" / "G18"
    evidence.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="kui-events-") as directory:
        out = Path(directory)
        converted = run([sys.executable, "tools/web2kui/web2kui.py", "tests/web-live/events",
                         "-o", str(out), "--width", "420", "--height", "320", "--live"])
        if converted.returncode != 0:
            print(converted.stdout)
            return 1
        library = f"{BUILD / 'engine'}:{BUILD / 'yoga'}:{BUILD / 'third_party' / 'quickjs'}:/opt/homebrew/lib"
        built = run([str(KESTREL), "build", "--link", "kui", "--link", "yogacore",
                     "--link", "kui_quickjs", "--link", "c++", "--link", "SDL3",
                     "--link", "freetype", "--link", "harfbuzz", "--link", "unibreak",
                     "--link", "fribidi", "--link", "sqlite3", str(out / "app.kes"),
                     "-o", str(out / "app")], env=dict(os.environ, LIBRARY_PATH=library))
        if built.returncode != 0:
            print(built.stdout)
            return 1
        hover_script = out / "hover.jsonl"
        hover_script.write_text('{"type":"pointer_move","x":100,"y":100}\n', encoding="utf-8")
        hover_tree = evidence / "live-events-hover.json"
        run([str(out / "app")], env=dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="30",
                                         KUI_SCRIPT=str(hover_script), KUI_TREE=str(hover_tree)))
        hover = labels(hover_tree).get("out")
        focus_source = out / "focus-source"
        shutil.copytree(ROOT / "tests" / "web-live" / "events", focus_source)
        app_js = focus_source / "app.js"
        app_js.write_text("\n".join(line for line in app_js.read_text(encoding="utf-8").splitlines()
                                    if "mouseenter" not in line and "mouseleave" not in line) + "\n",
                          encoding="utf-8")
        focus_out = out / "focus-build"
        converted = run([sys.executable, "tools/web2kui/web2kui.py", str(focus_source),
                         "-o", str(focus_out), "--width", "420", "--height", "320", "--live"])
        if converted.returncode != 0:
            print(converted.stdout)
            return 1
        built = run([str(KESTREL), "build", "--link", "kui", "--link", "yogacore",
                     "--link", "kui_quickjs", "--link", "c++", "--link", "SDL3",
                     "--link", "freetype", "--link", "harfbuzz", "--link", "unibreak",
                     "--link", "fribidi", "--link", "sqlite3", str(focus_out / "app.kes"),
                     "-o", str(focus_out / "app")], env=dict(os.environ, LIBRARY_PATH=library))
        if built.returncode != 0:
            print(built.stdout)
            return 1
        click_script = out / "click.jsonl"
        click_script.write_text('{"type":"click","x":100,"y":100}\n', encoding="utf-8")
        focus_tree = evidence / "live-events-focus.json"
        run([str(focus_out / "app")], env=dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="30",
                                              KUI_SCRIPT=str(click_script), KUI_TREE=str(focus_tree)))
        focused = labels(focus_tree).get("out")
        passed = hover == "entered" and focused == "focused"
        (evidence / "live-events.txt").write_text(
            f"hover: {hover!r}\nfocus: {focused!r}\npassed: {passed}\n", encoding="utf-8")
        print(json.dumps({"passed": passed, "hover": hover, "focus": focused}))
        return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
