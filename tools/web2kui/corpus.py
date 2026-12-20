#!/usr/bin/env python3
"""Convert, build and render the ten-page web2kui corpus."""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CORPUS = ROOT / "tests" / "web-corpus"
BUILD = ROOT / "build" / "web2kui"
EVIDENCE = ROOT / "evidence" / "S2"
GOLDEN = ROOT / "tests" / "golden" / "S2"
PAGES = ["landing", "dashboard", "chat", "music", "settings", "table", "form", "modal", "tabs", "cards"]
VIEWPORTS = {"desktop": (1280, 800), "mobile": (390, 844)}
KESTREL = os.environ.get("KESTREL_BIN", str(ROOT.parent / "kestrel" / "target" / "release" / "kestrel"))


def run(command: list[str], env: dict[str, str] | None = None, timeout: int = 240) -> subprocess.CompletedProcess:
    print("$", " ".join(command), flush=True)
    return subprocess.run(command, cwd=ROOT, env=env, text=True, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, timeout=timeout)


def library_path() -> str:
    return ":".join([str(ROOT / "build" / "engine"), str(ROOT / "build" / "yoga"),
                     str(ROOT / "build" / "third_party" / "quickjs"), "/opt/homebrew/lib"])


def image_diff(expected: Path, actual: Path) -> dict:
    from PIL import Image, ImageChops
    a = Image.open(expected).convert("RGBA")
    b = Image.open(actual).convert("RGBA")
    if a.size != b.size:
        return {"pass": False, "reason": "size", "expected": list(a.size), "actual": list(b.size)}
    diff = ImageChops.difference(a, b)
    bands = diff.split()
    maximum_band = bands[0]
    for band in bands[1:]:
        maximum_band = ImageChops.lighter(maximum_band, band)
    histogram = maximum_band.histogram()
    changed = sum(histogram[9:])
    maximum = maximum_band.getextrema()[1]
    total = a.width * a.height
    ratio = changed / total if total else 0.0
    return {"pass": ratio <= 0.02, "changed_ratio": round(ratio, 6), "max_delta": maximum,
            "changed_pixels": changed, "total_pixels": total}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--update", action="store_true")
    parser.add_argument("--only", default=None)
    parser.add_argument("--evidence", type=Path, default=EVIDENCE)
    args = parser.parse_args()
    evidence = args.evidence
    evidence.mkdir(parents=True, exist_ok=True)
    (evidence / "corpus.json").unlink(missing_ok=True)
    GOLDEN.mkdir(parents=True, exist_ok=True)
    reports = evidence / "reports"
    screens = evidence / "screens"
    trees = evidence / "tree"
    for directory in (reports, screens, trees):
        directory.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env["LIBRARY_PATH"] = library_path()
    entries = []
    failures = 0
    pages = [args.only] if args.only else PAGES
    for page in pages:
        source = CORPUS / page
        for label, (width, height) in VIEWPORTS.items():
            out = BUILD / f"{page}-{label}"
            convert_start = time.perf_counter()
            converted = run([sys.executable, "tools/web2kui/web2kui.py", str(source), "-o", str(out),
                             "--width", str(width), "--height", str(height)])
            convert_ms = (time.perf_counter() - convert_start) * 1000.0
            if converted.returncode != 0:
                print(converted.stdout)
                failures += 1
                continue
            build_start = time.perf_counter()
            built = run([KESTREL, "build", "--link", "kui", "--link", "yogacore", "--link", "c++",
                         "--link", "SDL3", "--link", "freetype", "--link", "harfbuzz", "--link",
                         "unibreak", "--link", "fribidi", str(out / "app.kes"), "-o", str(out / "app")], env=env)
            build_ms = (time.perf_counter() - build_start) * 1000.0
            if built.returncode != 0:
                print(built.stdout)
                failures += 1
                continue
            shot = screens / f"{page}-{label}.png"
            tree = trees / f"{page}-{label}.json"
            shot.unlink(missing_ok=True)
            tree.unlink(missing_ok=True)
            ran = run([str(out / "app")], env=dict(env, KUI_HEADLESS="1", KUI_FRAMES="1",
                                                   KUI_SNAPSHOT=str(shot), KUI_TREE=str(tree)))
            if ran.returncode != 0 or not shot.exists() or not tree.exists():
                print(ran.stdout)
                failures += 1
                continue
            report = (out / "REPORT.md").read_text(encoding="utf-8")
            unsupported = 0
            for line in report.splitlines():
                if line.startswith("Unsupported:"):
                    unsupported = int(line.split(":", 1)[1])
            shutil.copyfile(out / "REPORT.md", reports / f"{page}-{label}.md")
            golden = GOLDEN / f"{page}-{label}.png"
            if args.update:
                shutil.copyfile(shot, golden)
            diff = image_diff(golden, shot) if golden.exists() else {"pass": False, "reason": "missing golden"}
            if not diff["pass"]:
                failures += 1
            def count_nodes(node: dict) -> int:
                return 1 + sum(count_nodes(child) for child in node.get("children", []))
            elements = json.loads(tree.read_text(encoding="utf-8")).get("elements", [])
            nodes = sum(count_nodes(node) for node in elements)
            if nodes == 0:
                failures += 1
            entries.append({
                "page": page,
                "viewport": label,
                "width": width,
                "height": height,
                "convert_ms": round(convert_ms, 2),
                "build_ms": round(build_ms, 2),
                "unsupported": unsupported,
                "tree_nodes": nodes,
                "png_bytes": shot.stat().st_size,
                "golden": str(golden.relative_to(ROOT)),
                "diff": diff,
            })
    summary = {"pages": len(pages), "viewports": len(VIEWPORTS), "entries": entries,
               "pass": failures == 0 and len(entries) == len(pages) * len(VIEWPORTS)}
    (evidence / "corpus.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"pass": summary["pass"], "entries": len(entries), "failures": failures}, indent=2))
    return 0 if summary["pass"] else 1


if __name__ == "__main__":
    sys.exit(main())
