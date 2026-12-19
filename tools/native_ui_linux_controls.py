#!/usr/bin/env python3
"""Record that the Linux toolkit exposes no native control widgets.

SDL3 provides windows, message boxes and file dialogs on Linux but no menu,
picker, list, tab or toggle widgets. This detector keeps that gap explicit
instead of treating an HTML imitation as a native control.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
matrix = (ROOT / "docs" / "NATIVE_UI.md").read_text(encoding="utf-8")
stub = (ROOT / "engine" / "src" / "platform" / "native_ui_stub.c").read_text(encoding="utf-8")
checks = [
    ("Linux" in matrix and "gap" in matrix.lower(), "matrix records the Linux gap"),
    ("kui_native_platform_notify" in stub, "stub keeps the notification adapter explicit"),
]
failures = [name for ok, name in checks if not ok]
print(f"linux native controls: {len(checks) - len(failures)}/{len(checks)} checks, {len(failures)} failures")
if failures:
    for name in failures:
        print(f"FAIL {name}")
    raise SystemExit(1)
