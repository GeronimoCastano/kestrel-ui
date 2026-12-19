#!/usr/bin/env python3
"""Twenty editor-state golden captures for G11."""
import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
GOLD = ROOT / "tests" / "golden" / "G11" / "states"
OUT = ROOT / "evidence" / "G11" / "states"

PALETTE = '{"type":"key","key":80,"mods":9}\n{"type":"wait","frames":2}\n'
SETTINGS = (PALETTE + '{"type":"click","target":"palette-input"}\n{"type":"wait","frames":1}\n'
            '{"type":"text","text":"settings"}\n{"type":"wait","frames":2}\n'
            '{"type":"click","target":"palette-command-0"}\n{"type":"wait","frames":2}\n')
SEARCH = '{"type":"click","target":"act-search"}\n{"type":"wait","frames":2}\n'
STATES = [
    ("default", 1400, 900, ""),
    ("compact", 1200, 800, ""),
    ("wide", 1600, 1000, ""),
    ("search-open", 1400, 900, SEARCH),
    ("search-render", 1400, 900, SEARCH + '{"type":"click","target":"search-input"}\n{"type":"wait","frames":1}\n{"type":"text","text":"render"}\n{"type":"wait","frames":2}\n'),
    ("search-app", 1400, 900, SEARCH + '{"type":"click","target":"search-input"}\n{"type":"wait","frames":1}\n{"type":"text","text":"app"}\n{"type":"wait","frames":2}\n'),
    ("palette", 1400, 900, PALETTE),
    ("palette-settings", 1400, 900, SETTINGS),
    ("palette-light", 1400, 900, '{"type":"key","key":76,"mods":9}\n{"type":"wait","frames":2}\n' + PALETTE),
    ("settings-dark", 1400, 900, '{"type":"key","key":44,"mods":9}\n{"type":"wait","frames":2}\n'),
    ("settings-light", 1400, 900, '{"type":"key","key":76,"mods":9}\n{"type":"wait","frames":2}\n{"type":"key","key":44,"mods":9}\n{"type":"wait","frames":2}\n'),
    ("light", 1400, 900, '{"type":"key","key":76,"mods":9}\n{"type":"wait","frames":2}\n'),
    ("light-search", 1400, 900, '{"type":"key","key":76,"mods":9}\n{"type":"wait","frames":2}\n' + SEARCH),
    ("light-palette", 1400, 900, '{"type":"key","key":76,"mods":9}\n{"type":"wait","frames":2}\n' + PALETTE),
    ("search-compact", 1200, 800, SEARCH),
    ("search-wide", 1600, 1000, SEARCH),
    ("palette-compact", 1200, 800, PALETTE),
    ("theme-wide", 1600, 1000, '{"type":"key","key":76,"mods":9}\n{"type":"wait","frames":2}\n'),
    ("settings-wide", 1600, 1000, SETTINGS),
    ("light-settings-compact", 1200, 800, '{"type":"key","key":76,"mods":9}\n{"type":"wait","frames":2}\n{"type":"key","key":44,"mods":9}\n{"type":"wait","frames":2}\n'),
]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--seed", action="store_true")
    args = parser.parse_args()
    GOLD.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    failures = []
    report = []
    for name, width, height, script in STATES:
        script_path = OUT / f"{name}.jsonl"
        script_path.write_text(script, encoding="utf-8")
        actual = OUT / f"{name}.png"
        env = dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="12",
                   KUI_SCRIPT=str(script_path), KUI_SNAPSHOT=str(actual))
        run = subprocess.run([str(BUILD / "editor")], cwd=ROOT, env=env,
                             text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        expected = GOLD / f"{name}.png"
        if run.returncode != 0 or not actual.exists():
            failures.append({"name": name, "reason": "capture failed"})
            continue
        if args.seed or not expected.exists():
            expected.write_bytes(actual.read_bytes())
        compare = subprocess.run([sys.executable, "tools/golden.py", "--gate", "G11",
                                  "--actual", str(actual), "--expected", str(expected),
                                  "--out", str(OUT)], cwd=ROOT, text=True,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        ok = compare.returncode == 0
        report.append({"name": name, "ok": ok, "log": compare.stdout.strip()})
        if not ok:
            failures.append({"name": name, "reason": "golden mismatch"})
    (OUT / "report.json").write_text(json.dumps({"passed": not failures, "states": report,
                                                "failures": failures}, indent=2) + "\n")
    print(json.dumps({"passed": not failures, "states": len(STATES),
                      "failures": failures}, indent=2))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
