#!/usr/bin/env python3
"""Compare a Kestrel render of apps/tempo with the Chromium reference.

  python3 tools/baseline_compare.py REFERENCE.png RENDER.png OUT_DIR [--label NAME]

Both images are brought to sRGB (the Chromium capture carries a display profile) and to the
reference's size. Writes OUT_DIR/NAME-side.png (reference | render | difference) and prints
the mean channel difference and the share of pixels that differ by more than 24 levels.
"""
import argparse
from pathlib import Path

from PIL import Image, ImageChops

from design_compare import to_srgb


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("reference", type=Path)
    parser.add_argument("render", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--label", default="render")
    args = parser.parse_args()

    ref = to_srgb(Image.open(args.reference))
    out = to_srgb(Image.open(args.render))
    if out.size != ref.size:
        out = out.resize(ref.size, Image.LANCZOS)
    diff = ImageChops.difference(ref, out)
    gray = diff.convert("L")
    histogram = gray.histogram()
    total = gray.width * gray.height
    mean = sum(level * count for level, count in enumerate(histogram)) / total
    off = sum(histogram[25:]) / total
    heat = gray.point(lambda p: 255 if p > 24 else p * 4).convert("RGB")

    args.out.mkdir(parents=True, exist_ok=True)
    gap = 16
    side = Image.new("RGB", (ref.width * 3 + gap * 2, ref.height), "white")
    for i, image in enumerate((ref, out, heat)):
        side.paste(image, (i * (ref.width + gap), 0))
    side.save(args.out / f"{args.label}-side.png")
    print(f"{args.label}: mean {mean:.2f}, {off * 100:.2f}% pixels off")


if __name__ == "__main__":
    main()
