#!/usr/bin/env python3
"""Measure the virtualized 100k-line editor after a scroll and replacement."""
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
SCRIPT = ROOT / "evidence" / "G11" / "editor-perf.jsonl"


def main() -> int:
    SCRIPT.parent.mkdir(parents=True, exist_ok=True)
    SCRIPT.write_text(
        '{"type":"key","key":70,"mods":9}\n{"type":"wait","frames":2}\n'
        '{"type":"click","target":"find-query"}\n{"type":"wait","frames":1}\n'
        '{"type":"text","text":"checkpoint"}\n{"type":"click","target":"replace-query"}\n'
        '{"type":"wait","frames":1}\n{"type":"text","text":"patched"}\n'
        '{"type":"click","target":"find-replace-all"}\n{"type":"wait","frames":2}\n'
        '{"type":"key","key":34,"mods":0}\n{"type":"wait","frames":2}\n', encoding="utf-8")
    env = dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="20", KUI_SCRIPT=str(SCRIPT),
               KUI_FRAME_SAMPLES="120", KUI_FRAME_METRICS="1")
    run = subprocess.run([str(BUILD / "editor")], cwd=ROOT, env=env, text=True,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    samples = [json.loads(line) for line in run.stdout.splitlines()
               if line.startswith('{"frame_samples"')]
    metrics = [json.loads(line) for line in run.stdout.splitlines()
               if line.startswith('{"app_frame_ms"')]
    if not samples:
        print(run.stdout)
        return 1
    p95 = max(item["frame_ms_p95"] for item in samples)
    layout = max((item["layout_ms"] for item in metrics), default=999.0)
    nodes = max((item["nodes"] for item in metrics), default=0)
    report = {"p95_frame_ms": p95, "layout_ms": layout, "nodes": nodes,
              "frames": len(samples), "passed": p95 < 16.7 and layout < 16.0}
    out = ROOT / "evidence" / "G11" / "editor-perf.json"
    out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
