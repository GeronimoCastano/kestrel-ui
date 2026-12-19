#!/usr/bin/env python3
"""Per-node and audit ROI metrics for the clip-path scenes.

design_compare.py scores the whole page. This report measures the boxes that
carry clip-path inside the same 1x sRGB captures, so a small clipped region is
not diluted by background area.

Run from the repository root after design_compare.py:

    python3 tools/clip_path_metrics.py --design audit-clip-path \
        --design sub-clip-path --evidence evidence/sub-clip-path
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
TOLERANCE = 8
AUDIT_ROIS = {
    "square-control": (14, 14, 80, 80),
    "circle": (102, 14, 80, 80),
    "inset": (190, 14, 80, 80),
    "image-control": (14, 108, 120, 80),
    "image-circle": (142, 108, 120, 80),
}


def roi(left: np.ndarray, right: np.ndarray, box: tuple[int, int, int, int]) -> dict:
    x, y, w, h = box
    height, width = left.shape[:2]
    x0, y0 = max(0, x), max(0, y)
    x1, y1 = min(width, x + w), min(height, y + h)
    if x1 <= x0 or y1 <= y0:
        return {"box": list(box), "changed_percent": 0.0, "mean_abs_error": 0.0, "p95_delta": 0}
    a = left[y0:y1, x0:x1].astype(np.int16)
    b = right[y0:y1, x0:x1].astype(np.int16)
    delta = np.abs(a - b).max(axis=2)
    return {
        "box": [x0, y0, x1 - x0, y1 - y0],
        "changed_percent": round(float((delta > TOLERANCE).mean() * 100.0), 2),
        "mean_abs_error": round(float(np.abs(a - b).mean()), 2),
        "p95_delta": int(np.percentile(delta, 95)),
    }


def load(evidence: Path, tag: str) -> tuple[np.ndarray, np.ndarray, list[dict]]:
    browser = np.asarray(Image.open(evidence / f"{tag}-browser-srgb.png").convert("RGB"))
    native = np.asarray(Image.open(evidence / f"{tag}-native-srgb.png").convert("RGB"))
    layout = json.loads((evidence / f"{tag}-layout.json").read_text())
    return browser, native, layout["nodes"]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--design", action="append", required=True)
    parser.add_argument("--evidence", type=Path, default=ROOT / "evidence" / "sub-clip-path")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()

    report: dict[str, dict] = {}
    for design in args.design:
        for tag in (design, f"{design}-mobile"):
            browser, native, nodes = load(args.evidence, tag)
            regions = []
            for node in nodes:
                box = node.get("browser")
                if not box:
                    continue
                x, y, w, h = (int(round(value)) for value in box)
                if w <= 0 or h <= 0:
                    continue
                metrics = roi(browser, native, (x, y, w, h))
                metrics["key"] = node["key"]
                regions.append(metrics)
            entry = {"nodes": regions}
            if design == "audit-clip-path":
                entry["rois"] = {name: roi(browser, native, box)
                                 for name, box in AUDIT_ROIS.items()}
            report[tag] = entry
    text = json.dumps(report, indent=2) + "\n"
    if args.out is not None:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text, encoding="utf-8")
    print(text, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
