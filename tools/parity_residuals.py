#!/usr/bin/env python3
"""Attribute the parity gate's changed non-text pixels to native tree frames.

Each pixel that the gate counts (max channel difference above the threshold, outside the
text mask) goes to the deepest native frame that contains the pixel centre. The rows sum to
the gate's changed-pixel total for the state, which the script checks against report.json.

The Chromium reference, text boxes, native capture and tree come from the evidence folder.
The scene's MAP.json comes from the last gate run, under build/parity-gate, so run the
gate before this script.

Usage:
    python3 tools/parity_residuals.py rest hover active
    python3 tools/parity_residuals.py hover --label button-37

Spatial attribution: a row names the native frame under the pixel. It does not isolate the
cause of the difference.
"""

from __future__ import annotations

import argparse
import json
import sys
from collections import Counter
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from design_fidelity import load_srgb  # noqa: E402

# The default of design_fidelity.py --threshold, which the gate uses.
CHANGE_THRESHOLD = 8


def walk(element: dict, depth: int, draw: ImageDraw.ImageDraw, frames: list) -> None:
    """Add text frames to the mask and collect every frame, deepest last."""
    masked = False
    if element.get("kind") == 4 and element.get("frame"):
        x, y, w, h = element["frame"]
        draw.rectangle([x - 2, y - 2, x + w + 2, y + h + 2], fill=255)
        masked = True
    if element.get("text_frame"):
        x, y, w, h = element["text_frame"]
        draw.rectangle([x - 2, y - 2, x + w + 2, y + h + 2], fill=255)
        masked = True
    if element.get("frame"):
        frames.append((depth, element.get("key") or element.get("label") or str(element.get("kind")),
                       element["frame"]))
    if masked:
        return
    for child in element.get("children", []):
        walk(child, depth + 1, draw, frames)


def attribute(state: str, evidence: Path, build: Path, label: str | None, top: int) -> bool:
    reference = evidence / f"conformance-corners-{state}-browser.png"
    native_path = evidence / f"conformance-corners-{state}-native.png"
    tree_path = evidence / f"conformance-{state}-tree.json"
    text_path = evidence / f"conformance-text-{state}.json"
    map_path = build / f"scene-{state}" / "MAP.json"
    mapping = {item["key"]: item for item in json.loads(map_path.read_text(encoding="utf-8"))}
    report = json.loads((evidence / "report.json").read_text(encoding="utf-8"))["states"][state]

    browser = load_srgb(str(reference))
    native = load_srgb(str(native_path))
    if browser.size != native.size:
        native = native.resize(browser.size, Image.Resampling.LANCZOS)

    mask_img = Image.new("L", browser.size, 0)
    draw = ImageDraw.Draw(mask_img)
    for x, y, w, h in json.loads(text_path.read_text(encoding="utf-8")):
        draw.rectangle([x - 2, y - 2, x + w + 2, y + h + 2], fill=255)
    tree = json.loads(tree_path.read_text(encoding="utf-8"))
    frames: list = []
    for root in tree["elements"]:
        walk(root, 0, draw, frames)
    mask = np.asarray(mask_img) > 0

    a = np.asarray(browser).astype(np.int16)
    b = np.asarray(native).astype(np.int16)
    delta = np.abs(a - b).max(axis=2)
    changed = (delta > CHANGE_THRESHOLD) & (~mask)
    changed_total = int(changed.sum())
    non_text_total = int((~mask).sum())
    matches = (changed_total == report["changed_non_text_pixels"]
               and non_text_total == report["non_text_pixels"])
    print(f"{state}: changed non-text {changed_total}, non-text total {non_text_total}, "
          f"matches report.json: {'yes' if matches else 'NO'}")

    ys, xs = np.nonzero(changed)
    owners: list = [None] * len(xs)
    counts: Counter = Counter()
    for index, (x, y) in enumerate(zip(xs, ys)):
        cx, cy = x + 0.5, y + 0.5
        best = None
        for depth, frame_label, (fx, fy, fw, fh) in frames:
            if fx <= cx < fx + fw and fy <= cy < fy + fh and (best is None or depth >= best[0]):
                best = (depth, frame_label, (fx, fy, fw, fh))
        owner = ("(none)", None) if best is None else (best[1], tuple(best[2]))
        owners[index] = owner
        counts[owner] += 1

    if label is not None:
        rows = [index for index, owner in enumerate(owners) if owner[0] == label]
        if not rows:
            print(f"   no changed pixels attributed to {label}")
            return matches
        points_x = xs[rows]
        points_y = ys[rows]
        print(f"   {label}: {len(rows)} pixels, x {int(points_x.min())}..{int(points_x.max())}, "
              f"y {int(points_y.min())}..{int(points_y.max())}")
        by_row = Counter(int(value) for value in points_y)
        for row, n in sorted(by_row.items(), key=lambda item: (-item[1], item[0]))[:top]:
            print(f"     row {row}: {n} pixels")
        return matches

    for (frame_label, rect), n in counts.most_common():
        info = mapping.get(frame_label, {})
        print(f"{n:6d}  {str(frame_label):16s} line={str(info.get('line')):>4s} "
              f"{info.get('tag', ''):6s} rect={rect}")
    print()
    return matches


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("states", nargs="+", choices=("rest", "hover", "active"))
    parser.add_argument("--evidence", default="evidence/parity", help="evidence folder, relative to the repo")
    parser.add_argument("--build", default="build/parity-gate", help="gate build folder, relative to the repo")
    parser.add_argument("--label", default=None, help="print the pixel rows of one native frame")
    parser.add_argument("--top", type=int, default=8, help="rows to print with --label")
    args = parser.parse_args()
    evidence = ROOT / args.evidence
    build = ROOT / args.build
    all_match = True
    for state in args.states:
        all_match &= attribute(state, evidence, build, args.label, args.top)
    return 0 if all_match else 1


if __name__ == "__main__":
    raise SystemExit(main())
