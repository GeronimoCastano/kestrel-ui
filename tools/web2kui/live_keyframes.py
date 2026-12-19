#!/usr/bin/env python3
"""Convert the live keyframes page, build it and verify @keyframes reach native nodes."""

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


def read_tree(path: Path) -> dict[str, dict]:
    nodes: dict[str, dict] = {}
    if not path.exists():
        return nodes
    data = json.loads(path.read_text(encoding="utf-8"))

    def walk(node: dict) -> None:
        key = node.get("key")
        if key:
            nodes[key] = node
        for child in node.get("children", []):
            walk(child)

    for node in data.get("elements", []):
        walk(node)
    return nodes


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="kui-keyframes-") as directory:
        out = Path(directory)
        converted = run([sys.executable, "tools/web2kui/web2kui.py",
                         "tests/web-live/keyframes", "-o", str(out),
                         "--width", "420", "--height", "460", "--live"])
        if converted.returncode != 0:
            print(converted.stdout)
            return 1
        app_text = (out / "app.kes").read_text(encoding="utf-8")
        report = (out / "REPORT.md").read_text(encoding="utf-8")
        gaps = {
            "transform": "keyframe property is not animated" in report,
            "delay": "animation delays are not supported" in report,
            "uneven": "keyframe offsets must be evenly spaced" in report,
            "multiple": "multiple animations are not supported" in report,
        }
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
        initial_tree = out / "initial.json"
        mid_tree = out / "mid.json"
        settled_tree = out / "settled.json"
        initial = run([str(out / "app")], env=dict(
            os.environ, KUI_HEADLESS="1", KUI_FRAMES="2", KUI_TREE=str(initial_tree)))
        mid = run([str(out / "app")], env=dict(
            os.environ, KUI_HEADLESS="1", KUI_FRAMES="10", KUI_TREE=str(mid_tree)))
        if initial.returncode != 0 or mid.returncode != 0:
            print(initial.stdout, mid.stdout)
            return 1
        start = read_tree(initial_tree)
        middle = read_tree(mid_tree)
        ping_frame = start.get("ping", {}).get("frame", [0, 0, 0, 0])
        script = out / "clicks.jsonl"
        script.write_text(
            "".join(json.dumps({"type": "click", "x": ping_frame[0] + ping_frame[2] / 2.0,
                                "y": ping_frame[1] + ping_frame[3] / 2.0}) + "\n"
                    for _ in range(2)),
            encoding="utf-8")
        settled = run([str(out / "app")], env=dict(
            os.environ, KUI_HEADLESS="1", KUI_FRAMES="160", KUI_SCRIPT=str(script),
            KUI_TREE=str(settled_tree), KUI_SNAPSHOT=str(out / "settled.png")))
        if settled.returncode != 0:
            print(settled.stdout)
            return 1
        end = read_tree(settled_tree)
        initial_width = start.get("bar", {}).get("frame", [0, 0, 0, 0])[2]
        mid_width = middle.get("bar", {}).get("frame", [0, 0, 0, 0])[2]
        settled_width = end.get("bar", {}).get("frame", [0, 0, 0, 0])[2]
        initial_opacity = start.get("fade", {}).get("opacity", 1.0)
        mid_opacity = middle.get("fade", {}).get("opacity", 1.0)
        labels = {key: end.get(key, {}).get("text", "") for key in ("ping", "status")}
        started_once = (app_text.count("nodeKeyframes(") >= 4 and
                        "if !keyframesStarted {" in app_text and
                        app_text.count("keyframesStarted = true") == 1)
        passed = (40.0 <= initial_width < 90.0 and
                  mid_width > initial_width + 3.0 and mid_width < 175.0 and
                  abs(settled_width - 180.0) < 0.5 and
                  initial_opacity > 0.80 and mid_opacity < initial_opacity - 0.02 and
                  labels.get("ping") == "2" and labels.get("status") == "Clicked 2 times" and
                  started_once and not gaps["transform"] and
                  all(gaps[key] for key in ("delay", "uneven", "multiple")))
        print(json.dumps({"passed": passed, "initial_width": initial_width,
                          "mid_width": mid_width, "settled_width": settled_width,
                          "initial_opacity": initial_opacity, "mid_opacity": mid_opacity,
                          "labels": labels, "started_once": started_once,
                          "keyframes_calls": app_text.count("nodeKeyframes("),
                          "gaps": gaps}))
        return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
