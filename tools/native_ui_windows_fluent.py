#!/usr/bin/env python3
"""Detect the Windows Fluent/WinUI gap explicitly.

The Win32 adapter provides MessageBox/TaskDialog and a native menu bar under
Wine, but it does not host WinUI 3 or Windows App SDK controls. This detector
keeps that limitation actionable instead of pretending a drawn control is
Fluent.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
matrix = (ROOT / "docs" / "NATIVE_UI.md").read_text(encoding="utf-8")
checks = [
    ("Fluent" in matrix and "gap" in matrix, "matrix records the Fluent gap"),
    ((ROOT / "engine/src/platform/native_ui_win32.c").exists(), "Win32 dialog backend exists"),
    ((ROOT / "engine/src/platform/menu_win32.c").exists(), "Win32 menu backend exists"),
    ("DwmSetWindowAttribute" in (ROOT / "engine/src/platform/native_ui_win32.c").read_text(encoding="utf-8"),
     "Win32 DWM material backend exists"),
    (not any(ROOT.glob("**/Microsoft.UI.Xaml.h")), "WinUI 3 is not present in this checkout"),
]
failed = [name for ok, name in checks if not ok]
print(f"windows fluent gap: {len(checks)-len(failed)}/{len(checks)} checks, {len(failed)} failures")
for name in failed:
    print(f"FAIL {name}")
raise SystemExit(1 if failed else 0)
