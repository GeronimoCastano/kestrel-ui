#!/usr/bin/env python3
"""Score CSS background tiling per box, per tile cell and at tile seams.

Whole-page numbers hide paint defects inside large boxes. This reads the
captures produced by tools/design_compare.py, parses the converted tile
geometry from app.kes, and reports region, cell and seam statistics for every
background tile on the page.

    python3 tools/design_compare.py --design sub-bg-repeat --evidence evidence/sub-bg-repeat
    python3 tools/bg_repeat_metrics.py --design sub-bg-repeat --design audit-bg-repeat \
        --evidence evidence/sub-bg-repeat --out evidence/sub-bg-repeat/tiles.json
"""
from __future__ import annotations

import argparse
import json
import re
from pathlib import Path

try:
    import cv2
    import numpy as np
    from PIL import Image
except Exception as error:  # pragma: no cover - environment guard
    raise SystemExit(f"bg_repeat_metrics needs numpy, Pillow and OpenCV: {error}")

ROOT = Path(__file__).resolve().parents[1]
TOLERANCE = 8
FIELD_RE = {
    "tile_width": re.compile(r"tileWidth = ([0-9.]+)"),
    "tile_height": re.compile(r"tileHeight = ([0-9.]+)"),
    "offset_x": re.compile(r"tileOffsetX = (-?[0-9.]+)"),
    "offset_y": re.compile(r"tileOffsetY = (-?[0-9.]+)"),
}


def tile_specs(app_code: str) -> dict[str, dict]:
    specs: dict[str, dict] = {}
    for match in re.finditer(r'image\(key = "([^"]+-bg)"([^)]*)\)', app_code):
        key = match.group(1)
        body = match.group(2)
        mode = re.search(r"repeat = (\d)", body)
        if mode is None:
            continue
        spec = {"repeat": int(mode.group(1))}
        for name, pattern in FIELD_RE.items():
            found = pattern.search(body)
            if found is None:
                spec = None
                break
            spec[name] = float(found.group(1))
        if spec is not None:
            specs[key] = spec
    return specs


def edge_f1(left: np.ndarray, right: np.ndarray) -> float:
    a = cv2.Canny(left, 80, 160)
    b = cv2.Canny(right, 80, 160)
    kernel = np.ones((3, 3), np.uint8)
    da = cv2.dilate(a, kernel)
    db = cv2.dilate(b, kernel)
    ea, eb = int((a > 0).sum()), int((b > 0).sum())
    if ea == eb == 0:
        return 100.0
    recall = float((a > 0)[db > 0].sum()) / max(ea, 1)
    precision = float((b > 0)[da > 0].sum()) / max(eb, 1)
    return round(2.0 * precision * recall / max(precision + recall, 1e-9) * 100.0, 2)


def region_metrics(browser: np.ndarray, native: np.ndarray, box: tuple[int, int, int, int]) -> dict:
    x0, y0, x1, y1 = box
    left = browser[y0:y1, x0:x1]
    right = native[y0:y1, x0:x1]
    if left.size == 0:
        return {"changed_percent": 0.0, "mean_abs_error": 0.0, "p95_delta": 0,
                "edge_f1_percent": 100.0, "pixels": 0}
    difference = np.abs(left.astype(np.int16) - right.astype(np.int16))
    delta = difference.max(axis=2)
    gray_left = cv2.cvtColor(left, cv2.COLOR_RGB2GRAY)
    gray_right = cv2.cvtColor(right, cv2.COLOR_RGB2GRAY)
    return {
        "changed_percent": round(float((delta > TOLERANCE).mean() * 100.0), 2),
        "mean_abs_error": round(float(difference.mean()), 2),
        "p95_delta": int(np.percentile(delta, 95)),
        "edge_f1_percent": edge_f1(gray_left, gray_right),
        "pixels": int(delta.size),
    }


def seam_axes(spec: dict, box: tuple[int, int, int, int]) -> dict:
    x0, y0, x1, y1 = box
    width, height = x1 - x0, y1 - y0
    axes = {}
    if spec["repeat"] in (1, 2):
        tile = spec["tile_width"]
        if tile > 0:
            offset = spec["offset_x"]
            seams = []
            k = int(np.floor((0.0 - offset) / tile))
            while offset + k * tile <= width + tile:
                seam = offset + k * tile
                if 0.0 < seam < width:
                    seams.append(seam)
                k += 1
            axes["x"] = {"tile": tile, "seams": seams}
    if spec["repeat"] in (1, 3):
        tile = spec["tile_height"]
        if tile > 0:
            offset = spec["offset_y"]
            seams = []
            k = int(np.floor((0.0 - offset) / tile))
            while offset + k * tile <= height + tile:
                seam = offset + k * tile
                if 0.0 < seam < height:
                    seams.append(seam)
                k += 1
            axes["y"] = {"tile": tile, "seams": seams}
    return axes


def seam_metrics(delta: np.ndarray, spec: dict, box: tuple[int, int, int, int]) -> dict:
    x0, y0, x1, y1 = box
    hard = delta > TOLERANCE
    axes = seam_axes(spec, box)
    report = {}
    for axis, entry in axes.items():
        length = hard.shape[1] if axis == "x" else hard.shape[0]
        seam_columns = set()
        for seam in entry["seams"]:
            for pixel in (int(np.floor(seam)) - 1, int(np.floor(seam)), int(np.ceil(seam))):
                if 0 <= pixel < length:
                    seam_columns.add(pixel)
        if not seam_columns:
            continue
        if axis == "x":
            band = hard[:, sorted(seam_columns)]
            interior = hard[:, [i for i in range(hard.shape[1]) if i not in seam_columns]]
        else:
            band = hard[sorted(seam_columns), :]
            interior = hard[[i for i in range(hard.shape[0]) if i not in seam_columns], :]
        report[axis] = {
            "seams": len(entry["seams"]),
            "band_changed_percent": round(float(band.mean() * 100.0), 2),
            "interior_changed_percent": round(float(interior.mean() * 100.0), 2) if interior.size else 0.0,
        }
    return report


def cell_metrics(delta: np.ndarray, spec: dict, box: tuple[int, int, int, int]) -> dict:
    x0, y0, x1, y1 = box
    width, height = x1 - x0, y1 - y0
    hard = delta > TOLERANCE
    if spec["repeat"] in (1, 2):
        tile_w = spec["tile_width"]
        start_x = spec["offset_x"]
        count_x = int(np.ceil((width - start_x) / tile_w)) + 1 if tile_w > 0 else 1
    else:
        tile_w, start_x, count_x = width, 0.0, 1
    if spec["repeat"] in (1, 3):
        tile_h = spec["tile_height"]
        start_y = spec["offset_y"]
        count_y = int(np.ceil((height - start_y) / tile_h)) + 1 if tile_h > 0 else 1
    else:
        tile_h, start_y, count_y = height, 0.0, 1
    cells = []
    for row in range(count_y):
        for column in range(count_x):
            cx0 = max(0, int(np.floor(start_x + column * tile_w)))
            cy0 = max(0, int(np.floor(start_y + row * tile_h)))
            cx1 = min(width, int(np.ceil(start_x + (column + 1) * tile_w)))
            cy1 = min(height, int(np.ceil(start_y + (row + 1) * tile_h)))
            if cx1 <= cx0 or cy1 <= cy0:
                continue
            changed = float(hard[cy0:cy1, cx0:cx1].mean() * 100.0)
            cells.append({"column": column, "row": row,
                          "box": [x0 + cx0, y0 + cy0, cx1 - cx0, cy1 - cy0],
                          "changed_percent": round(changed, 2)})
    if not cells:
        return {"cells": 0}
    worst = max(cells, key=lambda cell: cell["changed_percent"])
    return {
        "cells": len(cells),
        "mean_changed_percent": round(sum(cell["changed_percent"] for cell in cells) / len(cells), 2),
        "max_changed_percent": worst["changed_percent"],
        "worst_cell": worst,
    }


def case(design: str, tag: str, evidence: Path, build_root: Path) -> dict | None:
    browser_path = evidence / f"{tag}-browser-srgb.png"
    native_path = evidence / f"{tag}-native-srgb.png"
    tree_path = evidence / f"{tag}-browser.json"
    app_path = build_root / tag / "app.kes"
    if not all(path.exists() for path in (browser_path, native_path, tree_path, app_path)):
        return None
    with Image.open(browser_path) as image:
        browser = np.asarray(image.convert("RGB"))
    with Image.open(native_path) as image:
        native = np.asarray(image.convert("RGB"))
    tree = json.loads(tree_path.read_text())
    frames = {node.get("key"): node.get("frame") for node in tree.get("nodes", [])}
    specs = tile_specs(app_path.read_text())
    regions = []
    for key, spec in sorted(specs.items(), key=lambda item: int(re.search(r"(\d+)", item[0]).group(1))):
        box_key = key[:-3]
        frame = frames.get(box_key)
        if not frame or len(frame) != 4:
            continue
        x, y, w, h = (int(round(value)) for value in frame)
        box = (max(0, x), max(0, y), min(browser.shape[1], x + w), min(browser.shape[0], y + h))
        if box[2] <= box[0] or box[3] <= box[1]:
            continue
        metrics = region_metrics(browser, native, box)
        difference = np.abs(browser[box[1]:box[3], box[0]:box[2]].astype(np.int16)
                           - native[box[1]:box[3], box[0]:box[2]].astype(np.int16)).max(axis=2)
        metrics["box"] = list(box)
        metrics["repeat"] = spec["repeat"]
        metrics["tile"] = [spec["tile_width"], spec["tile_height"]]
        metrics["tile_offset"] = [spec["offset_x"], spec["offset_y"]]
        metrics["cells"] = cell_metrics(difference, spec, box)
        metrics["seams"] = seam_metrics(difference, spec, box)
        regions.append(metrics)
    if not regions:
        return None
    return {
        "design": design,
        "tag": tag,
        "regions": regions,
        "changed_percent": round(sum(region["changed_percent"] for region in regions) / len(regions), 2),
        "worst_region_changed_percent": max(region["changed_percent"] for region in regions),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--design", action="append", required=True)
    parser.add_argument("--evidence", type=Path, default=ROOT / "evidence/sub-bg-repeat")
    parser.add_argument("--build-root", type=Path, default=ROOT / "build/designs")
    parser.add_argument("--out", type=Path, default=ROOT / "evidence/sub-bg-repeat/tiles.json")
    args = parser.parse_args()
    cases = []
    for design in args.design:
        for suffix in ("", "-mobile"):
            value = case(design, f"{design}{suffix}", args.evidence, args.build_root)
            if value is not None:
                cases.append(value)
    report = {"tolerance": TOLERANCE, "evidence": str(args.evidence), "cases": cases}
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n")
    for value in cases:
        print(f"{value['tag']}: mean region changed {value['changed_percent']:.2f}% "
              f"(worst {value['worst_region_changed_percent']:.2f}%)")
        for region in value["regions"]:
            seams = ", ".join(f"{axis} band {data['band_changed_percent']:.2f}% "
                              f"vs interior {data['interior_changed_percent']:.2f}%"
                              for axis, data in region["seams"].items())
            print(f"  {region['box']} repeat={region['repeat']} tile={region['tile']} "
                  f"changed={region['changed_percent']:.2f}% cells={region['cells'].get('cells', 0)}"
                  + (f" seams: {seams}" if seams else ""))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
