#!/usr/bin/env python3
"""Verify that release bundles carry the icon and chrome metadata they claim."""
from __future__ import annotations
import json, plistlib, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "evidence" / "G16" / "chrome-assets.json"
MAC = ROOT / "build" / "release" / "stage"
IOS = ROOT / "build" / "ios"
ANDROID = ROOT / "build" / "android" / "dist"
APPS = ["Chat", "Music", "Harness", "Meetings", "Editor"]

def mac_check(app: Path) -> dict:
    plist_path = app / "Contents" / "Info.plist"
    if not plist_path.is_file():
        return {"ok": False, "reason": "missing Info.plist"}
    plist = plistlib.loads(plist_path.read_bytes())
    name = plist.get("CFBundleIconFile")
    icon = app / "Contents" / "Resources" / f"{name}.icns" if name else None
    return {"ok": bool(icon and icon.is_file()), "icon": str(icon.relative_to(app)) if icon else None}

def ios_check(app: Path) -> dict:
    plist_path = app / "Info.plist"
    if not plist_path.is_file():
        return {"ok": False, "reason": "missing Info.plist"}
    plist = plistlib.loads(plist_path.read_bytes())
    files = plist.get("CFBundleIconFiles", [])
    found = []
    for name in files:
        candidates = [app / f"{name}.png"] + sorted(app.glob(f"{name}@*.png"))
        found.extend(str(path.relative_to(app)) for path in candidates if path.is_file())
    return {"ok": len(found) >= 4, "icons": found}

def android_check(apk: Path) -> dict:
    if not apk.is_file():
        return {"ok": False, "reason": "missing apk"}
    with zipfile.ZipFile(apk) as archive:
        icons = [name for name in archive.namelist() if "mipmap" in name and "ic_launcher" in name]
    return {"ok": bool(icons), "icons": icons}

def main() -> int:
    result = {"schema": 1, "apps": {}}
    ok = True
    for name in APPS:
        mac = mac_check(MAC / f"Kestrel {name}.app")
        ios_name = {"Chat": "KestrelChat", "Music": "KestrelMusic", "Harness": "KestrelHarness",
                    "Meetings": "KestrelMeetings", "Editor": "KestrelEditor"}[name]
        ios = ios_check(IOS / f"{ios_name}.app")
        android = android_check(ANDROID / f"{name.lower()}.apk")
        passed = bool(mac.get("ok") and ios.get("ok") and android.get("ok"))
        ok = ok and passed
        result["apps"][name.lower()] = {"passed": passed, "mac": mac, "ios": ios, "android": android}
    result["passed"] = ok
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))
    return 0 if ok else 1

if __name__ == "__main__":
    raise SystemExit(main())
