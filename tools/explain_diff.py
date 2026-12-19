#!/usr/bin/env python3
"""Classify G19 pixel differences as text-glyph antialiasing or structural."""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parent.parent
EVIDENCE = ROOT / "evidence" / "G19"
TEXT_TAGS = {
    "h1", "h2", "h3", "h4", "h5", "h6", "p", "span", "a", "button", "label",
    "strong", "em", "small", "li", "td", "th", "blockquote", "time",
}


def frames(data: dict, width: int) -> list[tuple[float, float, float, float]]:
    body = next((node for node in data.get("nodes", []) if node.get("tag") == "body"), None)
    scale = width / body["frame"][2] if body and body["frame"][2] else 1.0
    nodes = data.get("nodes", [])
    boxes = []
    for node in nodes:
        if node.get("tag") not in TEXT_TAGS and not node.get("textWidth"):
            continue
        selector = node.get("selector", "")
        has_child = any(other.get("selector", "").startswith(selector + " >")
                        for other in nodes if other is not node)
        if node.get("tag") not in TEXT_TAGS and has_child:
            continue
        x, y, w, h = node["frame"]
        boxes.append((x * scale, y * scale, (x + w) * scale, (y + h) * scale))
    return boxes


def classify(name: str) -> dict:
    browser = Image.open(EVIDENCE / f"{name}-browser-srgb.png").convert("RGB")
    native = Image.open(EVIDENCE / f"{name}-native-srgb.png").convert("RGB")
    diff = ImageChops.difference(browser, native)
    pixels = diff.load()
    boxes = frames(json.loads((EVIDENCE / f"{name}-browser.json").read_text()), browser.width)
    text = 0
    structure = 0
    outside = []
    for y in range(browser.height):
        for x in range(browser.width):
            if max(pixels[x, y]) <= 8:
                continue
            inside = any(x0 <= x <= x1 and y0 <= y <= y1 for x0, y0, x1, y1 in boxes)
            if inside:
                text += 1
            else:
                structure += 1
                if len(outside) < 12:
                    outside.append([x, y])
    total = text + structure
    return {
        "design": name,
        "pixels": browser.width * browser.height,
        "different_pixels": total,
        "text_antialias_pixels": text,
        "structural_pixels": structure,
        "structural_percent": round(100.0 * structure / max(total, 1), 4),
        "unexplained_samples": outside,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args()
    designs = sorted({path.name.removesuffix("-browser-srgb.png")
                      for path in EVIDENCE.glob("*-browser-srgb.png")})
    report = {"threshold": 8, "designs": [classify(name) for name in designs]}
    print(json.dumps(report, indent=2))
    if args.write:
        (EVIDENCE / "difference_explanations.json").write_text(json.dumps(report, indent=2) + "\n")
    return 0 if all(item["structural_pixels"] == 0 for item in report["designs"]) else 1


if __name__ == "__main__":
    raise SystemExit(main())
