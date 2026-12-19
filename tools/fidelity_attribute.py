#!/usr/bin/env python3
"""Attribute measured pixel differences to native node regions.

This is spatial attribution, not an isolated render pass. It answers which
visible region owns a difference so a later text-only/asset-only experiment can
target it; it does not claim that the region is the cause.
"""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
THRESHOLD = 8


def flatten(node: dict, out: list[dict]) -> None:
    frame = node.get("frame", [0, 0, 0, 0])
    if frame[2] > 0 and frame[3] > 0:
        out.append({
            "kind": node.get("kind"),
            "role": node.get("role", ""),
            "frame": [float(value) for value in frame],
        })
    for child in node.get("children", []):
        flatten(child, out)


def masks(size: tuple[int, int], nodes: list[dict]) -> dict[str, np.ndarray]:
    width, height = size
    text = np.zeros((height, width), dtype=bool)
    asset = np.zeros((height, width), dtype=bool)
    geometry = np.zeros((height, width), dtype=bool)
    for node in nodes:
        x, y, w, h = node["frame"]
        left = max(0, int(np.floor(x)))
        top = max(0, int(np.floor(y)))
        right = min(width, int(np.ceil(x + w)))
        bottom = min(height, int(np.ceil(y + h)))
        if right <= left or bottom <= top:
            continue
        kind = node["kind"]
        target = text if kind == 4 else asset if kind in (6, 10) else geometry
        target[top:bottom, left:right] = True
    # Text owns its pixels; assets own untaken pixels; geometry is the remainder.
    asset &= ~text
    geometry &= ~(text | asset)
    known = text | asset | geometry
    compositing = ~known
    return {"text": text, "asset": asset, "geometry": geometry, "compositing": compositing}


def measure(evidence: Path) -> str:
    report = json.loads((evidence / "report.json").read_text(encoding="utf-8"))
    lines = [
        "# Measured residual attribution",
        "",
        "Differences are grouped by the nearest visible native region using the",
        "native tree. Categories are spatial ownership, not isolated render passes;",
        "a follow-up text-only, asset-only or geometry-only render is still required",
        "to establish cause. Pixels with no owning node are labelled compositing.",
        "",
    ]
    for entry in report.get("designs", []):
        name = entry["design"]
        native = evidence / f"{name}-native-srgb.png"
        browser = evidence / f"{name}-browser-srgb.png"
        tree = evidence / f"{name}-native.json"
        if not (native.exists() and browser.exists() and tree.exists()):
            lines += [f"## {name}", "", "- capture or tree missing", ""]
            continue
        left = Image.open(browser).convert("RGB")
        right = Image.open(native).convert("RGB")
        if left.size != right.size:
            lines += [f"## {name}", "", f"- size mismatch {left.size} vs {right.size}", ""]
            continue
        difference = np.abs(np.asarray(left, dtype=np.int16) - np.asarray(right, dtype=np.int16))
        error = difference.max(axis=2)
        bad = error > THRESHOLD
        data = json.loads(tree.read_text(encoding="utf-8"))
        nodes: list[dict] = []
        for root in data.get("elements", []):
            flatten(root, nodes)
        region = masks(left.size, nodes)
        total = int(bad.sum())
        lines += [f"## {name}", "", f"Changed pixels: {total} of {bad.size} ({100.0 * total / bad.size:.3f}%).", "",
                  "| Region | Changed px | Share of changes | Mean error |", "|---|---:|---:|---:|"]
        for label in ("text", "asset", "geometry", "compositing"):
            mask = bad & region[label]
            count = int(mask.sum())
            share = 100.0 * count / total if total else 0.0
            mean = float(error[region[label]].mean()) if region[label].any() else 0.0
            lines.append(f"| {label} | {count} | {share:.1f}% | {mean:.2f} |")
        lines.append("")
    text = "\n".join(lines) + "\n"
    (evidence / "ATTRIBUTION.md").write_text(text, encoding="utf-8")
    return text


def main() -> int:
    for folder in ("G17", "G19"):
        evidence = ROOT / "evidence" / folder
        if (evidence / "report.json").exists():
            measure(evidence)
            print(f"wrote evidence/{folder}/ATTRIBUTION.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
