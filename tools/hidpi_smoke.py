#!/usr/bin/env python3
"""Render reference apps at 4K (1920x1080 logical at 2x) and report the pixels."""

from __future__ import annotations

import json
import os
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APPS = ("chat", "music", "editor")


def png_size(path: Path) -> tuple[int, int]:
    with path.open("rb") as handle:
        header = handle.read(24)
    if header[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    return struct.unpack(">II", header[16:24])


def main() -> int:
    reports = {}
    passed = True
    with tempfile.TemporaryDirectory(prefix="kui-hidpi-") as directory:
        for app in APPS:
            snapshot = Path(directory) / f"{app}-4k.png"
            env = dict(os.environ, KUI_HEADLESS="1", KUI_WINDOW_WIDTH="1920",
                       KUI_WINDOW_HEIGHT="1080", KUI_SCALE="2", KUI_FRAMES="1",
                       KUI_CHAT_DB=":memory:", KUI_SNAPSHOT=str(snapshot))
            command = [str(ROOT / "build" / app)]
            result = subprocess.run(command, cwd=ROOT, env=env,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                    timeout=60)
            if result.returncode != 0 or not snapshot.exists():
                reports[app] = {"passed": False, "output": result.stdout.decode("utf-8", "replace")[-1000:]}
                passed = False
                continue
            width, height = png_size(snapshot)
            ok = width == 3840 and height == 2160 and snapshot.stat().st_size > 10000
            passed = passed and ok
            reports[app] = {"passed": ok, "width": width, "height": height,
                            "bytes": snapshot.stat().st_size,
                            "command": f"build/{app} 1920x1080 at 2x"}
        report = {"passed": passed, "apps": reports}
        (ROOT / "evidence" / "G14").mkdir(parents=True, exist_ok=True)
        (ROOT / "evidence" / "G14" / "hidpi.json").write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(report))
        return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
