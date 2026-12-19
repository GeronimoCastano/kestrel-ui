#!/usr/bin/env python3
"""Record the run identity attached to the native-chrome evidence."""
from __future__ import annotations
import hashlib, json, platform, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "evidence" / "V11" / "chrome-run-identity.json"
FILES = [
    "evidence/G18/macos-chrome.png",
    "evidence/G18/ios-status.png",
    "evidence/G18/svg-slice.json",
    "assets/icons/aural.icns",
]

def run(*args: str) -> str:
    return subprocess.run(args, cwd=ROOT, text=True, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, check=True).stdout.strip()

def digest(path: Path) -> str | None:
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else None

def main() -> int:
    data = {
        "schema": 1,
        "revision": run("git", "rev-parse", "HEAD"),
        "dirty_sha256": run("bash", "-c", "git diff --binary | shasum -a 256 | cut -d' ' -f1"),
        "host": platform.node(),
        "os": run("sw_vers", "-productVersion"),
        "arch": platform.machine(),
        "compiler": run("clang", "--version").splitlines()[0],
        "observation_layers": ["native AppKit window chrome", "iOS simulator status bar", "headless SVG raster"],
        "files": {name: digest(ROOT / name) for name in FILES},
    }
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(data, indent=2) + "\n")
    print(OUT)
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
