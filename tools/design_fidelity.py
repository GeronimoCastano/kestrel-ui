#!/usr/bin/env python3
"""Non-text pixel fidelity between a design capture and a native capture."""
from __future__ import annotations

import argparse
import io
import json
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageCms, ImageDraw


def load_srgb(path: str) -> Image.Image:
    image = Image.open(path)
    profile = image.info.get("icc_profile")
    if profile:
        source = ImageCms.ImageCmsProfile(io.BytesIO(profile))
        image = ImageCms.profileToProfile(image, source, ImageCms.createProfile("sRGB"),
                                          outputMode="RGB")
    return image.convert("RGB")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--design", required=True)
    parser.add_argument("--native", required=True)
    parser.add_argument("--text-boxes", required=True)
    parser.add_argument("--native-tree")
    parser.add_argument("--out", required=True)
    parser.add_argument("--threshold", type=int, default=8)
    args = parser.parse_args()

    browser = load_srgb(args.design)
    native = load_srgb(args.native)
    if browser.size != native.size:
        native = native.resize(browser.size, Image.LANCZOS)
    boxes = json.loads(Path(args.text_boxes).read_text(encoding="utf-8"))
    mask = Image.new("L", browser.size, 0)
    draw = ImageDraw.Draw(mask)
    for x, y, w, h in boxes:
        draw.rectangle([x - 2, y - 2, x + w + 2, y + h + 2], fill=255)
    native_text_boxes = 0
    if args.native_tree:
        tree = json.loads(Path(args.native_tree).read_text(encoding="utf-8"))

        def walk(element):
            nonlocal_dummy = None
            masked = 0
            if element.get("kind") == 4 and element.get("frame"):
                x, y, w, h = element["frame"]
                draw.rectangle([x - 2, y - 2, x + w + 2, y + h + 2], fill=255)
                masked = 1
            if element.get("text_frame"):
                x, y, w, h = element["text_frame"]
                draw.rectangle([x - 2, y - 2, x + w + 2, y + h + 2], fill=255)
                masked = 1
            if masked:
                return 1
            return sum(walk(child) for child in element.get("children", []))

        native_text_boxes = walk(tree["elements"][0])
    a = np.asarray(browser)
    b = np.asarray(native)
    m = np.asarray(mask) > 0
    diff = np.abs(a.astype(np.int16) - b.astype(np.int16)).max(axis=2)
    changed = diff > args.threshold
    outside = ~m
    total = int(outside.sum())
    changed_outside = int((changed & outside).sum())
    changed_inside = int((changed & m).sum())
    text_total = int(m.sum())
    nontext = 100.0 * (1.0 - changed_outside / max(total, 1))
    text = 100.0 * (1.0 - changed_inside / max(text_total, 1))
    overall = 100.0 * (1.0 - int(changed.sum()) / changed.size)
    gray_a = cv2.cvtColor(a, cv2.COLOR_RGB2GRAY)
    gray_b = cv2.cvtColor(b, cv2.COLOR_RGB2GRAY)
    raw_edges_a = cv2.Canny(gray_a, 60, 160) > 0
    raw_edges_b = cv2.Canny(gray_b, 60, 160) > 0
    edges_a = raw_edges_a & outside
    edges_b = raw_edges_b & outside
    edge_intersection = int((edges_a & edges_b).sum())
    edge_precision = edge_intersection / max(int(edges_b.sum()), 1)
    edge_recall = edge_intersection / max(int(edges_a.sum()), 1)
    edge_f1 = 2.0 * edge_precision * edge_recall / max(edge_precision + edge_recall, 1e-9)
    text_edges_a = raw_edges_a & m
    text_edges_b = raw_edges_b & m
    text_intersection = int((text_edges_a & text_edges_b).sum())
    text_precision = text_intersection / max(int(text_edges_b.sum()), 1)
    text_recall = text_intersection / max(int(text_edges_a.sum()), 1)
    text_edge_f1 = 2.0 * text_precision * text_recall / max(text_precision + text_recall, 1e-9)
    delta_all = np.abs(a.astype(np.int16) - b.astype(np.int16)).max(axis=2)
    color_delta = delta_all[outside]
    text_delta = delta_all[m]
    vis = np.zeros_like(a)
    vis[outside] = np.where(changed[outside, None], [255, 40, 40], [25, 50, 35])
    vis[m] = [40, 55, 90]
    visual = Image.blend(browser, Image.fromarray(vis.astype(np.uint8)), 0.55)
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    visual.save(out)
    report = {
        "design": args.design,
        "native": args.native,
        "size": list(browser.size),
        "text_boxes": len(boxes),
        "native_text_boxes": native_text_boxes,
        "threshold": args.threshold,
        "non_text_fidelity_percent": round(nontext, 2),
        "text_region_fidelity_percent": round(text, 2),
        "overall_pixel_fidelity_percent": round(overall, 2),
        "changed_non_text_pixels": changed_outside,
        "non_text_pixels": total,
        "edge_f1_percent": round(edge_f1 * 100.0, 2),
        "edge_precision_percent": round(edge_precision * 100.0, 2),
        "edge_recall_percent": round(edge_recall * 100.0, 2),
        "text_edge_f1_percent": round(text_edge_f1 * 100.0, 2),
        "text_edge_precision_percent": round(text_precision * 100.0, 2),
        "text_edge_recall_percent": round(text_recall * 100.0, 2),
        "mean_non_text_channel_delta": round(float(color_delta.mean()), 3),
        "p95_non_text_channel_delta": float(np.percentile(color_delta, 95)),
        "mean_text_channel_delta": round(float(text_delta.mean()), 3) if text_delta.size else 0.0,
        "p95_text_channel_delta": float(np.percentile(text_delta, 95)) if text_delta.size else 0.0,
        "changed_text_pixels": changed_inside,
        "text_pixels": text_total,
        "diff_visual": str(out),
    }
    out.with_suffix(".json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
