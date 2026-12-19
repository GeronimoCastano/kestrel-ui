#!/usr/bin/env python3
"""Validate the recorded Windows PE builds and five Wine smoke captures."""
import json
import struct
from pathlib import Path

from PIL import Image, ImageStat

ROOT = Path(__file__).resolve().parents[1]
APPS = ["chat", "music", "harness", "editor", "meeting"]


def pe_info(path: Path) -> dict:
    data = path.read_bytes()[:1024]
    if data[:2] != b"MZ":
        return {"valid": False, "reason": "missing MZ"}
    offset = struct.unpack_from("<I", data, 0x3C)[0]
    if offset + 24 > len(data) or data[offset:offset + 4] != b"PE\0\0":
        return {"valid": False, "reason": "missing PE header"}
    machine, sections = struct.unpack_from("<HH", data, offset + 4)
    optional = offset + 24
    magic = struct.unpack_from("<H", data, optional)[0]
    subsystem = struct.unpack_from("<H", data, optional + 68)[0]
    return {"valid": machine == 0x8664 and magic == 0x20B,
            "machine": hex(machine), "subsystem": subsystem, "sections": sections}


def main() -> int:
    failures = []
    report = {"apps": {}}
    for app in APPS:
        exe = ROOT / "build" / "windows" / "dist" / app / f"{app}.exe"
        info = pe_info(exe) if exe.exists() else {"valid": False, "reason": "missing exe"}
        shot = ROOT / "evidence" / "G13" / f"windows-{app}.png"
        if shot.exists():
            image = Image.open(shot).convert("RGB")
            deviation = max(ImageStat.Stat(image).stddev)
            info["capture"] = [image.width, image.height]
            info["stddev"] = round(deviation, 1)
            info["rendered"] = deviation > 10.0
        else:
            info["rendered"] = False
            info["capture"] = None
        info["passed"] = bool(info.get("valid") and info.get("rendered"))
        report["apps"][app] = info
        if not info["passed"]:
            failures.append(app)
    report["passed"] = not failures
    out = ROOT / "evidence" / "G13" / "windows-smoke.json"
    out.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"passed": report["passed"], "apps": APPS, "failures": failures}))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
