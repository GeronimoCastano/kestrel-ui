#!/usr/bin/env python3
"""Convert design pages, capture browser and native renders, and diff them."""

from __future__ import annotations

import json
import argparse
import os
import subprocess
import sys
from io import BytesIO
from pathlib import Path

from PIL import Image, ImageChops, ImageEnhance, ImageCms

ROOT = Path(__file__).resolve().parent.parent
KESTREL = Path(os.environ.get("KESTREL_BIN", ROOT.parent / "kestrel" / "target" / "release" / "kestrel"))
BROWSER = ROOT / "bench" / "electron" / "node_modules" / ".bin" / "electron"
CAPTURE = ROOT / "bench" / "electron" / "capture.js"
DESIGNS = {
    "accepted-audit-layout": (320, 420),
    "accepted-audit-box": (320, 620),
    "accepted-audit-text": (320, 280),
    "accepted-audit-hover": (320, 140),
    "accepted-audit-misc": (320, 340),
    "audit-bg-repeat": (300, 270),
    "audit-filter": (300, 180),
    "audit-clip-path": (300, 220),
    "audit-float": (300, 380),
    "audit-text-overflow": (300, 110),
    "audit-backdrop-filter": (300, 240),
    "aurora": (1280, 900),
    "pulse": (1280, 900),
    "feed": (1280, 900),
    "overlay": (1280, 900),
    "pricing": (1280, 900),
    "css-ext": (420, 820),
    "css-layout": (300, 1205),
    "css-paint": (300, 640),
    "css-sizing": (300, 662),
    "css-modern": (300, 444),
    "css-images": (300, 730),
    "sub-grid-column": (420, 320),
    "sub-grid-placement": (440, 480),
    "sub-color-scheme": (720, 420),
    "sub-ellipsis": (300, 140),
    "sub-filter": (300, 340),
    "sub-filter-raster": (340, 280),
    "sub-filter-functions": (420, 260),
    "sub-flex": (300, 120),
    "sub-image-contexts": (360, 340),
    "sub-state-deco": (320, 320),
    "sub-bg-position": (300, 260),
    "sub-bg-repeat": (500, 430),
    "sub-bg-space": (640, 592),
    "sub-clip-path": (420, 430),
    "sub-slash-radius": (300, 560),
}
VIEWPORTS = {"desktop": None, "mobile": (390, 844)}
TARGET = 2.0


def to_srgb(source: Image.Image) -> Image.Image:
    """Compare display-profile captures and untagged engine sRGB in one space.

    Keep raw PNGs intact. Ignoring Electron's ICC profile compares different
    encodings of the same color, particularly on wide-gamut macOS displays.
    """
    profile = source.info.get('icc_profile')
    rgb = source.convert('RGB')
    if not profile:
        return rgb
    try:
        return ImageCms.profileToProfile(rgb, ImageCms.ImageCmsProfile(BytesIO(profile)),
                                        ImageCms.createProfile('sRGB'), outputMode='RGB')
    except (ImageCms.PyCMSError, OSError) as error:
        raise ValueError('Invalid capture color profile') from error


def run(cmd: list[str], env: dict | None = None, cwd: Path = ROOT) -> str:
    result = subprocess.run(cmd, cwd=cwd, env=env, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=240)
    if result.returncode != 0:
        raise RuntimeError(f"{cmd[0]} failed:\n{result.stdout[-1500:]}")
    return result.stdout


def perceptual_similarity(left: Image.Image, right: Image.Image) -> float | None:
    """Windowed grayscale SSIM, reported alongside raw pixel differences."""
    try:
        import numpy as np
        from scipy.ndimage import uniform_filter
    except Exception:
        return None
    a = np.asarray(left.convert("L"), dtype=np.float64)
    b = np.asarray(right.convert("L"), dtype=np.float64)
    if a.shape != b.shape:
        return None
    c1 = (0.01 * 255.0) ** 2
    c2 = (0.03 * 255.0) ** 2
    window = 7
    mu_a = uniform_filter(a, window)
    mu_b = uniform_filter(b, window)
    var_a = uniform_filter(a * a, window) - mu_a * mu_a
    var_b = uniform_filter(b * b, window) - mu_b * mu_b
    cov = uniform_filter(a * b, window) - mu_a * mu_b
    score = ((2.0 * mu_a * mu_b + c1) * (2.0 * cov + c2)) / (
        (mu_a * mu_a + mu_b * mu_b + c1) * (var_a + var_b + c2))
    return float(np.clip(score.mean() * 100.0, 0.0, 100.0))



def structural_metrics(left: Image.Image, right: Image.Image, browser: dict, text_mask=None) -> dict | None:
    """Edge, content-weighted and worst-region diagnostics.

    Area pixel error is dominated by flat background. These metrics weight the
    reference's UI nodes and edges instead, and report the worst local region.
    They are diagnostic until calibrated into the gate.
    """
    try:
        import numpy as np
        import cv2
    except Exception:
        return None
    a = np.asarray(left.convert("RGB"))
    b = np.asarray(right.convert("RGB"))
    ga = cv2.cvtColor(a, cv2.COLOR_RGB2GRAY)
    gb = cv2.cvtColor(b, cv2.COLOR_RGB2GRAY)
    ea = cv2.Canny(ga, 80, 160)
    eb = cv2.Canny(gb, 80, 160)
    kernel = np.ones((3, 3), np.uint8)
    da = cv2.dilate(ea, kernel)
    db = cv2.dilate(eb, kernel)
    ref_edges = int((ea > 0).sum())
    cand_edges = int((eb > 0).sum())
    if ref_edges == cand_edges == 0:
        recall = precision = edge_f1 = 1.0
    else:
        recall = float((ea > 0)[db > 0].sum()) / max(ref_edges, 1)
        precision = float((eb > 0)[da > 0].sum()) / max(cand_edges, 1)
        edge_f1 = 2.0 * precision * recall / max(precision + recall, 1e-9)
    diff = cv2.absdiff(a, b).max(axis=2)
    hard_all = (diff > 8).astype(np.float32)
    hard = hard_all if text_mask is None else hard_all * (~text_mask)
    text_error = float(hard_all[text_mask].mean() * 100.0) if text_mask is not None and text_mask.any() else None
    gradient = cv2.magnitude(
        cv2.Sobel(ga, cv2.CV_32F, 1, 0, ksize=3),
        cv2.Sobel(ga, cv2.CV_32F, 0, 1, ksize=3))
    gradient = cv2.GaussianBlur(gradient, (0, 0), 2)
    weights = np.full(diff.shape, 0.2, dtype=np.float32)
    weights = np.maximum(weights, 3.0 * (da > 0))
    node_scores = []
    for node in browser.get("nodes", []):
        if node.get("display") == "none" or node.get("tag") in ("html", "body"):
            continue
        frame = node.get("frame")
        if not frame or len(frame) != 4:
            continue
        x, y, w, h = (int(round(v)) for v in frame)
        x0, y0 = max(0, x), max(0, y)
        x1, y1 = min(diff.shape[1], x + w), min(diff.shape[0], y + h)
        if x1 - x0 < 2 or y1 - y0 < 2:
            continue
        tag = node.get("tag", "")
        if tag in ("button", "input", "select", "textarea", "a"):
            weight = 4.0
        elif tag in ("img", "svg", "canvas") or (node.get("textWidth") or 0) > 0:
            weight = 3.0
        else:
            weight = 1.0
        weights[y0:y1, x0:x1] = np.maximum(weights[y0:y1, x0:x1], weight)
        if (x1 - x0) * (y1 - y0) >= 64:
            node_scores.append({
                "key": node.get("key"),
                "error_percent": round(float(hard[y0:y1, x0:x1].mean() * 100.0), 2),
            })
    content_error = float((hard * weights).sum() / max(float(weights.sum()), 1e-9) * 100.0)
    block = 32
    blocks = [hard[y:y + block, x:x + block].mean() * 100.0
              for y in range(0, hard.shape[0], block)
              for x in range(0, hard.shape[1], block)]
    node_scores.sort(key=lambda item: -item["error_percent"])
    return {
        "edge_precision_percent": round(precision * 100.0, 2),
        "edge_recall_percent": round(recall * 100.0, 2),
        "edge_f1_percent": round(edge_f1 * 100.0, 2),
        "content_weighted_error_percent": round(content_error, 2),
        "block_p95_error_percent": round(float(np.percentile(blocks, 95)), 2),
        "block_max_error_percent": round(float(max(blocks)), 2),
        "worst_node": node_scores[0] if node_scores else None,
        "worst_node_error_percent": node_scores[0]["error_percent"] if node_scores else 0.0,
        "background_pixel_percent": round(float((weights <= 0.2).mean() * 100.0), 2),
        "text_error_percent": None if text_error is None else round(text_error, 2),
        "text_mask_percent": None if text_mask is None else round(float(text_mask.mean() * 100.0), 2),
    }

def layout_diff(native: dict, browser: dict) -> dict:
    nodes = {}
    def walk(node):
        nodes[node.get("key")] = node
        for child in node.get("children", []): walk(child)
    for node in native.get("elements", []): walk(node)
    entries = []
    for node in browser.get("nodes", []):
        if node.get("display") == "none": continue
        if node.get("selector") in ("body:nth-of-type(1)", "html"):
            continue
        other = nodes.get(node["key"])
        if other is None:
            entries.append({"key": node["key"], "missing_native": True})
            continue
        delta = [a - b for a, b in zip(other["frame"], node["frame"])]
        entries.append({"key": node["key"], "selector": node["selector"], "native": other["frame"],
                        "browser": node["frame"], "delta": delta, "max_delta": max(abs(v) for v in delta)})
    return {"scope": "diagnostic element bounds in CSS pixels", "nodes": entries,
            "max_delta": max((entry.get("max_delta", 0) for entry in entries), default=0),
            "missing_native": sum(entry.get("missing_native", False) for entry in entries)}


def failing_axes(entry: dict, target: float) -> list[str]:
    checks = {"area": entry["diff_percent"] <= target}
    if target == TARGET:
        checks.update(
            edge_f1=entry.get("edge_f1_percent", 0.0) >= 85.0,
            content=entry.get("content_weighted_error_percent", 100.0) <= 5.0,
            block_p95=entry.get("block_p95_error_percent", 100.0) <= 15.0,
        )
    elif target == 0.1:
        checks.update(
            fidelity=entry["fidelity_percent"] >= 99.9,
            layout=entry["layout_max_delta"] <= (0.1 if entry["design"] == "pulse" else 0.5),
            missing_nodes=entry["missing_native_nodes"] == 0,
            edge_f1=entry.get("edge_f1_percent", 0.0) >= 99.5,
            content=entry.get("content_weighted_error_percent", 100.0) <= 0.1,
            block_p95=entry.get("block_p95_error_percent", 100.0) <= 0.5,
            worst_node=entry.get("worst_node_error_percent", 100.0) <= 0.5,
        )
    return [axis for axis, passed in checks.items() if not passed]


def main(out: Path | None = None, selected: list[str] | None = None,
         target: float | None = None) -> int:
    out = out if out is not None else ROOT / "evidence" / "G17"
    target_percent = TARGET if target is None else target
    out.mkdir(parents=True, exist_ok=True)
    (out / "report.json").unlink(missing_ok=True)
    report = {"target_percent": target_percent, "comparison_color_space": "sRGB", "designs": []}
    for name, (desktop_width, desktop_height) in DESIGNS.items():
      if selected and name not in selected:
          continue
      for viewport, size in VIEWPORTS.items():
          width, height = size if size is not None else (desktop_width, desktop_height)
          tag = name if viewport == "desktop" else f"{name}-{viewport}"
          source = ROOT / "tests" / "designs" / name
          build = ROOT / "build" / "designs" / tag
          run([sys.executable, "tools/web2kui/web2kui.py", str(source), "-o", str(build),
               "--width", str(width), "--height", str(height)])
          env = dict(os.environ, LIBRARY_PATH=f"{ROOT / 'build' / 'engine'}:{ROOT / 'build' / 'yoga'}:"
                                                   f"{ROOT / 'build' / 'third_party' / 'quickjs'}:/opt/homebrew/lib")
          # Kestrel caches by source mtime, not by the static libraries it links.
          # Drop the executable so every comparison uses the current engine.
          (build / "app").unlink(missing_ok=True)
          run([str(KESTREL), "build", "--link", "kui", "--link", "yogacore", "--link", "c++",
               "--link", "SDL3", "--link", "freetype", "--link", "harfbuzz", "--link", "unibreak",
               "--link", "fribidi", "--link", "sqlite3", str(build / "app.kes"), "-o", str(build / "app")],
              env=env)
          native = out / f"{tag}-native.png"
          browser = out / f"{tag}-browser.png"
          native_tree = out / f"{tag}-native.json"
          browser_tree = out / f"{tag}-browser.json"
          native.unlink(missing_ok=True)
          browser.unlink(missing_ok=True)
          native_tree.unlink(missing_ok=True)
          browser_tree.unlink(missing_ok=True)
          (out / f"{tag}-diff.png").unlink(missing_ok=True)
          (out / f"{tag}-browser-srgb.png").unlink(missing_ok=True)
          (out / f"{tag}-native-srgb.png").unlink(missing_ok=True)
          env_headless = dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="1", KUI_SNAPSHOT=str(native),
                              KUI_TREE=str(native_tree), KUI_TREE_PRECISE="1", KUI_FRAME_METRICS="1")
          try:
              native_log = run([str(build / "app")], env=env_headless)
              frames = [json.loads(line) for line in native_log.splitlines()
                        if line.startswith('{"app_frame_ms"')]
              if len(frames) != 1 or not frames[0].get("gpu_complete"):
                  raise ValueError("the reference capture requires a completed native GPU frame")
              env_browser = dict(os.environ)
              env_browser.pop("ELECTRON_RUN_AS_NODE", None)
              # Apply before Electron starts the GPU process; setting this only
              # in capture.js is too late on some macOS/Electron versions.
              run([str(BROWSER), "--force-color-profile=srgb", "--force-device-scale-factor=1",
                   str(CAPTURE), "--page", str(source / "index.html"), "--out", str(browser),
                   "--width", str(width), "--height", str(height), "--map", str(build / "MAP.json"),
                   "--probe", str(browser_tree)], env=env_browser)
              with Image.open(browser) as source_image:
                  left = to_srgb(source_image)
              with Image.open(native) as source_image:
                  right = to_srgb(source_image)
              if left.size != (width, height) or right.size != (width, height):
                  raise ValueError(f"capture size mismatch: browser={left.size}, native={right.size}")
              native_data = json.loads(native_tree.read_text())
              browser_data = json.loads(browser_tree.read_text())
              if not native_data.get("elements") or not browser_data.get("nodes") or not browser_data.get("fontsLoaded"):
                  raise ValueError("capture produced no element bounds or fonts were not ready")
              if browser_data.get("capture") != {"width": width, "height": height, "devicePixelRatio": 1}:
                  raise ValueError("browser capture must use the native comparison's 1x raster density")
              layout = layout_diff(native_data, browser_data)
              (out / f"{tag}-layout.json").write_text(json.dumps(layout, indent=2) + "\n")
              left.save(out / f"{tag}-browser-srgb.png")
              right.save(out / f"{tag}-native-srgb.png")
          except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
              report["designs"].append({"design": tag, "pass": False, "error": str(error)})
              continue
          diff = ImageChops.difference(left, right)
          bands = diff.split()
          maximum = ImageChops.lighter(ImageChops.lighter(bands[0], bands[1]), bands[2])
          histogram = maximum.histogram()
          total = width * height
          import numpy as np
          hard = np.asarray(maximum) > 8
          text_mask = np.zeros((height, width), dtype=bool)
          for rx, ry, rw, rh in browser_data.get("textRects", []):
              x0, y0 = max(0, int(np.floor(rx)) - 2), max(0, int(np.floor(ry)) - 2)
              x1, y1 = min(width, int(np.ceil(rx + rw)) + 2), min(height, int(np.ceil(ry + rh)) + 2)
              if x1 > x0 and y1 > y0:
                  text_mask[y0:y1, x0:x1] = True
          non_text_changed = int((hard & ~text_mask).sum())
          text_changed = int((hard & text_mask).sum())
          percent = non_text_changed / max(total - int(text_mask.sum()), 1) * 100.0
          all_percent = sum(histogram[9:]) / total * 100.0
          text_percent = text_changed / max(int(text_mask.sum()), 1) * 100.0
          visual = ImageEnhance.Brightness(diff).enhance(4)
          visual.save(out / f"{tag}-diff.png")
          scored = [item for item in layout["nodes"] if not item.get("missing_native")]
          layout_errors = []
          for item in scored:
              bx, by, bw, bh = item["browser"]
              errors = [abs(item["delta"][0]) / max(bw, 1.0), abs(item["delta"][1]) / max(bh, 1.0),
                        abs(item["delta"][2]) / max(bw, 1.0), abs(item["delta"][3]) / max(bh, 1.0)]
              layout_errors.append(max(errors))
          layout_error = (sum(layout_errors) / len(layout_errors) * 100.0) if layout_errors else 0.0
          missing_penalty = (layout["missing_native"] / max(len(browser_data.get("nodes", [])), 1)) * 100.0
          layout_fidelity = max(0.0, 100.0 - layout_error - missing_penalty)
          pixel_fidelity = max(0.0, 100.0 - all_percent)
          fidelity = pixel_fidelity * 0.7 + layout_fidelity * 0.3
          ssim = perceptual_similarity(left, right)
          entry = {
              "design": tag,
              "width": width,
              "height": height,
              "diff_percent": percent,
              "all_pixel_diff_percent": all_percent,
              "text_diff_percent": text_percent,
              "different_pixels": total - histogram[0],
              "non_text_different_pixels": non_text_changed,
              "text_different_pixels": text_changed,
              "pixels_over_tolerance": sum(histogram[9:]),
              "pixel_fidelity_percent": round(pixel_fidelity, 2),
              "non_text_pixel_fidelity_percent": round(100.0 - percent, 2),
              "layout_fidelity_percent": round(layout_fidelity, 2),
              "layout_nodes": len(scored),
              "missing_native_nodes": layout["missing_native"],
              "fidelity_percent": fidelity,
              "perceptual_fidelity_percent": round(ssim, 2) if ssim is not None else None,
              "target_percent": target_percent,
              "channel_tolerance": 8,
              "layout_max_delta": layout["max_delta"],
              "area_pass": percent <= target_percent,
          }
          structure = structural_metrics(left, right, browser_data,
                                         text_mask if target_percent == TARGET else None)
          if structure is not None:
              entry["structural"] = structure
              entry["edge_f1_percent"] = structure["edge_f1_percent"]
              entry["content_weighted_error_percent"] = structure["content_weighted_error_percent"]
              entry["block_p95_error_percent"] = structure["block_p95_error_percent"]
              entry["worst_node_error_percent"] = structure["worst_node_error_percent"]
          entry["failing_axes"] = failing_axes(entry, target_percent)
          entry["pass"] = not entry["failing_axes"]
          entry["native_gpu_backend"] = frames[0].get("gpu_backend")
          report["designs"].append(entry)
          print(json.dumps(entry))
    scored_designs = [entry for entry in report["designs"] if "fidelity_percent" in entry]
    if scored_designs:
        report["overall_fidelity_percent"] = round(
            sum(entry["fidelity_percent"] for entry in scored_designs) / len(scored_designs), 2)
        report["overall_pixel_fidelity_percent"] = round(
            sum(entry["pixel_fidelity_percent"] for entry in scored_designs) / len(scored_designs), 2)
        report["overall_layout_fidelity_percent"] = round(
            sum(entry["layout_fidelity_percent"] for entry in scored_designs) / len(scored_designs), 2)
    for field in ("edge_f1_percent", "content_weighted_error_percent", "block_p95_error_percent"):
        values = [entry[field] for entry in report["designs"] if field in entry]
        if values:
            report["overall_" + field] = round(sum(values) / len(values), 2)
    report["pass"] = bool(report["designs"]) and all(entry["pass"] for entry in report["designs"])
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0 if report["pass"] else 1


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--evidence", type=Path)
    parser.add_argument("--design", action="append", choices=sorted(DESIGNS))
    parser.add_argument("--target", type=float)
    args = parser.parse_args()
    sys.exit(main(args.evidence, args.design, args.target))
