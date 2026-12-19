#!/usr/bin/env python3
"""Render the five apps in light theme and verify the toggle path."""
import json
import os
import subprocess
from pathlib import Path

from PIL import Image, ImageStat

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
OUT = ROOT / "evidence" / "G15" / "light"
APPS = {"chat": "chat", "music": "music", "harness": "harness",
        "meetings": "meetings-meeting", "editor": "editor"}


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    report = {"apps": {}, "passed": True}
    for name, binary in APPS.items():
        shot = OUT / f"{name}.png"
        run = subprocess.run([str(BUILD / binary)], cwd=ROOT,
                             env=dict(os.environ, KUI_LIGHT="1", KUI_HEADLESS="1",
                                      KUI_FRAMES="2", KUI_SNAPSHOT=str(shot)),
                             text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if run.returncode != 0 or not shot.exists():
            report["apps"][name] = {"passed": False, "reason": "render failed"}
            report["passed"] = False
            continue
        image = Image.open(shot).convert("L")
        mean = ImageStat.Stat(image).mean[0]
        ok = mean > 120.0
        report["apps"][name] = {"mean_luma": round(mean, 1), "passed": ok}
        report["passed"] = report["passed"] and ok

    script = OUT / "toggle.jsonl"
    script.write_text('{"type":"key","key":108,"mods":6}\n', encoding="utf-8")
    toggle = OUT / "chat-toggle.png"
    subprocess.run([str(BUILD / "chat")], cwd=ROOT,
                   env=dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="4",
                            KUI_SCRIPT=str(script), KUI_SNAPSHOT=str(toggle)),
                   text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if toggle.exists():
        mean = ImageStat.Stat(Image.open(toggle).convert("L")).mean[0]
        report["toggle_mean_luma"] = round(mean, 1)
        report["toggle_passed"] = mean > 120.0
        report["passed"] = report["passed"] and report["toggle_passed"]
    else:
        report["toggle_passed"] = False
        report["passed"] = False
    (OUT / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"passed": report["passed"], "apps": report["apps"],
                      "toggle": report.get("toggle_mean_luma")}))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
