#!/usr/bin/env python3
"""Audit roles, labels and focus order in the app tree dumps."""

from __future__ import annotations

import json
import argparse
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APPS = {
    "chat": ROOT / "build" / "chat",
    "music": ROOT / "build" / "music",
    "harness": ROOT / "build" / "harness",
    "meeting": ROOT / "build" / "meetings-meeting",
    "calendar": ROOT / "build" / "meetings-calendar",
    "editor": ROOT / "build" / "editor",
    "widgets": ROOT / "build" / "g05-gallery",
    "chat-mobile": ROOT / "build" / "chat-mobile",
    "music-mobile": ROOT / "build" / "music-mobile",
    "harness-mobile": ROOT / "build" / "harness-mobile",
    "meetings-mobile": ROOT / "build" / "meetings-mobile",
    "editor-mobile": ROOT / "build" / "editor-mobile",
}


def wcag(color: str, background: str) -> float:
    def lum(value: str) -> float:
        rgb = [int(value[i : i + 2], 16) / 255.0 for i in (0, 2, 4)]
        linear = [v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4 for v in rgb]
        return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2]
    a, b = lum(color), lum(background)
    high, low = max(a, b), min(a, b)
    return round((high + 0.05) / (low + 0.05), 2)


def main(out: Path | None = None) -> int:
    out = out if out is not None else ROOT / "evidence" / "G15"
    out_dir = out / "tree"
    out_dir.mkdir(parents=True, exist_ok=True)
    (out / "a11y.json").unlink(missing_ok=True)
    report = {"apps": {}, "contrast": {}}
    total_missing = 0
    total_focus = 0
    for name, binary in APPS.items():
        tree = out_dir / f"{name}.json"
        tree.unlink(missing_ok=True)
        env = dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="1", KUI_TREE=str(tree))
        try:
            result = subprocess.run([str(binary)], cwd=ROOT, env=env, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
            if result.returncode != 0:
                raise ValueError(f"app failed ({result.returncode}): {result.stdout[-400:]}")
            data = json.loads(tree.read_text(encoding="utf-8"))
            if not data.get("elements"):
                raise ValueError("app produced an empty tree")
        except (OSError, ValueError, subprocess.TimeoutExpired) as error:
            report["apps"][name] = {"error": str(error)}
            continue
        interactive = []
        missing = []
        nodes = 0
        def walk(node: dict, parent: str = "") -> None:
            nonlocal nodes
            nodes += 1
            key = node.get("key", "")
            kind = node.get("kind", 0)
            role = node.get("role", "")
            label = node.get("label", "")
            msg = node.get("msg", 0)
            if kind in (5, 8) or msg:
                frame = node.get("frame", [0, 0, 0, 0])
                interactive.append({"key": key, "role": role, "label": label,
                                    "parent": parent, "x": frame[0], "y": frame[1],
                                    "w": frame[2], "h": frame[3]})
                if not role or not label:
                    missing.append(key)
            for child in node.get("children", []):
                walk(child, key)
        for node in data.get("elements", []):
            walk(node)
        violations = 0
        rows: dict[str, list[dict]] = {}
        for item in interactive:
            parent_rows = rows.setdefault(item["parent"], [])
            row = next((candidate for candidate in parent_rows
                        if item["y"] < candidate["bottom"] - 0.5 and
                        item["y"] + item["h"] > candidate["top"] + 0.5), None)
            if row is None:
                row = {"top": item["y"], "bottom": item["y"] + item["h"],
                       "last_x": -float("inf")}
                parent_rows.append(row)
            elif item["x"] + 0.5 < row["last_x"]:
                violations += 1
            row["last_x"] = max(row["last_x"], item["x"])
        report["apps"][name] = {
            "nodes": nodes,
            "interactive": len(interactive),
            "missing_role_or_label": missing,
            "focus_order_violations": violations,
        }
        total_missing += len(missing)
        total_focus += violations
    pairs = {
        "text_on_surface": ("E8EAF0", "1B2230"),
        "muted_on_surface": ("9AA4B2", "1B2230"),
        "text_on_surface2": ("E8EAF0", "232C3C"),
        "white_on_accent": ("FFFFFF", "2F6BFF"),
        "white_on_green": ("0F1218", "18B26B"),
        "muted_on_canvas": ("9AA4B2", "0F1218"),
        "chat_text": ("DBDEE1", "313338"),
        "chat_muted": ("949BA4", "313338"),
        "chat_badge": ("FFFFFF", "DA373C"),
        "chat_avatar_blue": ("FFFFFF", "5865F2"),
        "chat_avatar_purple": ("FFFFFF", "9654B2"),
        "chat_avatar_teal": ("FFFFFF", "2C7778"),
        "chat_avatar_red": ("FFFFFF", "A65353"),
        "chat_avatar_violet": ("FFFFFF", "7C5AA9"),
        "chat_avatar_brown": ("FFFFFF", "8F6638"),
    }
    for name, (fg, bg) in pairs.items():
        ratio = wcag(fg, bg)
        report["contrast"][name] = {"ratio": ratio, "aa": ratio >= 4.5, "aaa": ratio >= 7.0}
    report["summary"] = {
        "apps": len(APPS),
        "missing_role_or_label": total_missing,
        "focus_order_violations": total_focus,
        "contrast_failures": sum(1 for value in report["contrast"].values() if not value["aa"]),
    }
    report["scope"] = "tree roles and labels, fixed palette contrast; focus order is a geometry heuristic"
    report["pass"] = (bool(APPS) and all("error" not in entry for entry in report["apps"].values())
                      and total_missing == 0 and report["summary"]["contrast_failures"] == 0)
    (out / "a11y.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    return 0 if report["pass"] else 1


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--evidence", type=Path)
    sys.exit(main(parser.parse_args().evidence))
