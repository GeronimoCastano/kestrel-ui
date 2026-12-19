#!/usr/bin/env python3
"""Capture a reproducible run-identity record for an acceptance claim."""

from __future__ import annotations

import argparse
import hashlib
import json
import locale
import os
import platform
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

SCHEMA = 1


def command(argv: list[str], cwd: Path | None = None) -> str:
    try:
        result = subprocess.run(argv, cwd=cwd, capture_output=True, text=True, timeout=15)
    except (OSError, subprocess.TimeoutExpired):
        return ""
    return (result.stdout or result.stderr).strip()


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def git_state(repo: Path) -> dict:
    revision = command(["git", "rev-parse", "HEAD"], repo)
    branch = command(["git", "rev-parse", "--abbrev-ref", "HEAD"], repo)
    raw = subprocess.run(["git", "status", "--porcelain=v1", "-z"], cwd=repo,
                         capture_output=True).stdout
    entries = []
    paths = raw.split(b"\0")
    index = 0
    while index < len(paths):
        entry = paths[index]
        index += 1
        if not entry:
            continue
        status = entry[:2].decode("ascii", "replace")
        name = entry[3:].decode("utf-8", "surrogateescape") if len(entry) > 3 else ""
        if status[0] in "RC":
            # Rename/copy old path follows in the NUL stream.
            if index < len(paths):
                index += 1
        path = repo / name
        entries.append({
            "status": status,
            "path": name,
            "sha256": sha256_file(path) if path.is_file() else None,
        })
    entries.sort(key=lambda item: item["path"])
    joined = json.dumps(entries, sort_keys=True, separators=(",", ":")).encode()
    return {
        "revision": revision,
        "branch": branch,
        "dirty": bool(entries),
        "dirty_files": entries,
        "dirty_sha256": hashlib.sha256(joined).hexdigest(),
    }


def display_info() -> dict:
    if sys.platform != "darwin":
        return {}
    text = command(["system_profiler", "SPDisplaysDataType"])
    wanted = {}
    for line in text.splitlines():
        line = line.strip()
        for key in ("Chipset Model:", "Metal Support:", "Resolution:", "Main Display:"):
            if line.startswith(key):
                wanted[key.rstrip(":")] = line[len(key):].strip()
    return wanted


def sdk_info() -> dict:
    if sys.platform == "darwin":
        return {
            "macos": command(["xcrun", "--sdk", "macosx", "--show-sdk-version"]),
            "xcode": command(["xcodebuild", "-version"]).splitlines()[0] if command(["xcodebuild", "-version"]) else "",
        }
    return {}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="evidence/baseline/current.json")
    parser.add_argument("--label", default="baseline")
    parser.add_argument("--repo", default=".")
    parser.add_argument("--seed", default=os.environ.get("KUI_TEST_SEED", "0"))
    parser.add_argument("--backend", default=os.environ.get("KUI_BACKEND", "software"))
    parser.add_argument("--scale", default=os.environ.get("KUI_SCALE", "1"))
    parser.add_argument("--color-pipeline", default=os.environ.get("KUI_COLOR_PIPELINE", "srgb"))
    parser.add_argument("--refresh", default=os.environ.get("KUI_REFRESH", "unknown"))
    parser.add_argument("--locale", default=locale.getlocale()[0] or "unknown")
    parser.add_argument("--accessibility", default="off")
    parser.add_argument("--binary", action="append", default=[])
    parser.add_argument("--fixture", action="append", default=[])
    args = parser.parse_args()
    repo = Path(args.repo).resolve()
    binaries = []
    for item in args.binary:
        path = Path(item)
        if not path.is_absolute():
            path = repo / path
        binaries.append({"path": str(path), "sha256": sha256_file(path) if path.is_file() else None})
    fixtures = []
    for item in args.fixture:
        path = Path(item)
        if not path.is_absolute():
            path = repo / path
        fixtures.append({"path": str(path), "sha256": sha256_file(path) if path.is_file() else None})
    record = {
        "schema": SCHEMA,
        "label": args.label,
        "created_at": datetime.now(timezone.utc).isoformat(),
        "command": " ".join([sys.executable, *sys.argv]),
        "git": git_state(repo),
        "os": {
            "platform": platform.platform(),
            "machine": platform.machine(),
            "release": platform.release(),
            "version": platform.version(),
            "product": command(["sw_vers", "-productVersion"]) or None,
            "build": command(["sw_vers", "-buildVersion"]) or None,
        },
        "sdk": sdk_info(),
        "compiler": command(["cc", "--version"]).splitlines()[0] if command(["cc", "--version"]) else "",
        "gpu": display_info(),
        "backend": args.backend,
        "scale": args.scale,
        "color_pipeline": args.color_pipeline,
        "refresh_hz": args.refresh,
        "locale": args.locale,
        "accessibility": args.accessibility,
        "seed": args.seed,
        "binaries": binaries,
        "fixtures": fixtures,
    }
    out = Path(args.out)
    if not out.is_absolute():
        out = repo / out
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(record, indent=2, sort_keys=True) + "\n")
    print(out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
