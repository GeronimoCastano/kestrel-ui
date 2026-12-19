#!/usr/bin/env python3
"""Check that every declared G20 native capture exists and is a valid PNG."""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EVIDENCE = ROOT / "evidence" / "G20"


def png_size(path: Path) -> tuple[int, int] | None:
    data = path.read_bytes()
    if len(data) < 24 or data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        return None
    width, height = struct.unpack(">II", data[16:24])
    return width, height


def main() -> int:
    manifest = json.loads((EVIDENCE / "manifest.json").read_text(encoding="utf-8"))
    checked = 0
    missing = []
    for platform, captures in manifest["platforms"].items():
        for capture in captures:
            for name in capture["files"]:
                path = EVIDENCE / name
                checked += 1
                if not path.exists():
                    missing.append(f"{platform}: {name}")
                    continue
                size = png_size(path)
                if size is None or size[0] == 0 or size[1] == 0:
                    missing.append(f"{platform}: {name} (invalid PNG)")
    print(f"checked {checked} captures across {len(manifest['platforms'])} platforms")
    for item in missing:
        print(f"MISSING {item}")
    for item in manifest["open"]:
        print(f"OPEN {item}")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
