#!/usr/bin/env python3
"""Compare rendered PNGs against committed goldens.

G01 uses one gallery scene plus a crop per quad kind. Every crop must stay
inside 0.5 percent changed pixels with a maximum channel delta of 8.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parent.parent

G01_CROPS = {
    "solid": (24, 104, 224, 214),
    "border": (240, 104, 440, 214),
    "shadow": (440, 88, 680, 265),
    "linear-gradient": (24, 255, 264, 365),
    "radial-gradient": (280, 255, 440, 365),
    "image": (456, 255, 606, 365),
    "glyph": (24, 24, 360, 62),
    "vector": (24, 400, 240, 462),
    "triangle": (272, 392, 448, 528),
    "clip": (416, 376, 636, 490),
}


def compare(expected: Image.Image, actual: Image.Image, box: tuple[int, int, int, int]) -> dict:
    e = expected.convert("RGBA").crop(box)
    a = actual.convert("RGBA").crop(box)
    diff = ImageChops.difference(e, a)
    channels = diff.split()
    max_delta = 0
    changed = 0
    total = e.width * e.height
    for y in range(e.height):
        for x in range(e.width):
            pixel = tuple(band.getpixel((x, y)) for band in channels)
            delta = max(pixel)
            if delta > max_delta:
                max_delta = delta
            if delta > 8:
                changed += 1
    ratio = changed / total if total else 0.0
    return {
        "box": list(box),
        "max_channel_delta": max_delta,
        "changed_pixels": changed,
        "total_pixels": total,
        "changed_ratio": round(ratio, 6),
        "pass": ratio <= 0.005,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--gate", required=True)
    parser.add_argument("--actual", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--expected", default=None)
    parser.add_argument("--scale", type=int, default=1)
    args = parser.parse_args()

    expected_path = Path(args.expected) if args.expected else ROOT / "tests" / "golden" / args.gate / "all-quads.png"
    actual_path = Path(args.actual)
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    if not expected_path.exists() or not actual_path.exists():
        print(f"missing golden or actual for {args.gate}", file=sys.stderr)
        return 1

    expected = Image.open(expected_path).convert("RGBA")
    actual = Image.open(actual_path).convert("RGBA")
    report: dict[str, object] = {"gate": args.gate, "size_match": expected.size == actual.size, "crops": {}}
    ok = expected.size == actual.size
    crops = G01_CROPS if args.gate == "G01" else {}
    if not crops:
        result = compare(expected, actual, (0, 0, expected.width, expected.height))
        report["full"] = result
        ok = ok and result["pass"]
    for name, box in crops.items():
        if args.scale != 1:
            box = tuple(value * args.scale for value in box)
        result = compare(expected, actual, box)
        report["crops"][name] = result
        actual.crop(box).save(out_dir / f"{name}.png")
        ok = ok and result["pass"]

    report["pass"] = ok
    (out_dir / "diff.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
