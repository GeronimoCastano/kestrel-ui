#!/usr/bin/env python3
"""List the worst 32px regions and nearest native nodes for each capture."""
from __future__ import annotations

import json
from pathlib import Path

from PIL import Image, ImageChops, ImageStat

ROOT = Path(__file__).resolve().parents[1]


def flatten(node: dict, out: list[dict]) -> None:
    frame = node.get("frame", [0, 0, 0, 0])
    if frame[2] > 0 and frame[3] > 0:
        out.append({"key": node.get("key", ""), "label": node.get("label", ""),
                    "frame": frame})
    for child in node.get("children", []):
        flatten(child, out)


def closest(nodes: list[dict], x: float, y: float) -> list[str]:
    ranked = []
    for node in nodes:
        nx, ny, nw, nh = node["frame"]
        dx = max(nx - x, 0.0, x - (nx + nw))
        dy = max(ny - y, 0.0, y - (ny + nh))
        ranked.append((dx * dx + dy * dy, node))
    ranked.sort(key=lambda item: item[0])
    result = []
    for _, node in ranked[:2]:
        name = node["key"] or node["label"] or "(unnamed)"
        if node["label"] and node["label"] != name:
            name += f' "{node["label"]}"'
        result.append(name)
    return result


def explain(evidence: Path) -> str:
    report = json.loads((evidence / "report.json").read_text(encoding="utf-8"))
    lines = ["# Capture explanations", "",
             "Worst 32 px regions in native-vs-browser comparisons, with the nearest",
             "native nodes. These are measured regions, not inferred causes.", ""]
    for entry in report.get("designs", []):
        name = entry["design"]
        lines += [f"## {name}", "",
                  f"Fidelity {entry.get('fidelity_percent')}%, pixel "
                  f"{entry.get('pixel_fidelity_percent')}%, layout "
                  f"{entry.get('layout_fidelity_percent')}%, edge F1 "
                  f"{entry.get('edge_f1_percent')}%, block p95 "
                  f"{entry.get('block_p95_error_percent')}%.", ""]
        native_path = evidence / f"{name}-native-srgb.png"
        browser_path = evidence / f"{name}-browser-srgb.png"
        tree_path = evidence / f"{name}-native.json"
        if not (native_path.exists() and browser_path.exists()):
            lines += ["- capture files missing", ""]
            continue
        left = Image.open(browser_path).convert("RGB")
        right = Image.open(native_path).convert("RGB")
        if left.size != right.size:
            lines += [f"- size mismatch {left.size} vs {right.size}", ""]
            continue
        diff = ImageChops.difference(left, right).convert("L")
        nodes: list[dict] = []
        if tree_path.exists():
            data = json.loads(tree_path.read_text(encoding="utf-8"))
            for root in data.get("elements", []):
                flatten(root, nodes)
        blocks = []
        for y in range(0, left.height, 32):
            for x in range(0, left.width, 32):
                box = (x, y, min(x + 32, left.width), min(y + 32, left.height))
                blocks.append((ImageStat.Stat(diff.crop(box)).mean[0], x, y))
        blocks.sort(reverse=True)
        for error, x, y in blocks[:3]:
            near = closest(nodes, x + 16, y + 16)
            lines.append(f"- block ({x}, {y}) mean error {error:.1f}; nearest: "
                         + (", ".join(near) if near else "no native node"))
        lines.append("")
    text = "\n".join(lines)
    (evidence / "EXPLANATIONS.md").write_text(text + "\n", encoding="utf-8")
    return text


def main() -> int:
    for folder in ("G17", "G19"):
        evidence = ROOT / "evidence" / folder
        if (evidence / "report.json").exists():
            explain(evidence)
            print(f"wrote evidence/{folder}/EXPLANATIONS.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
