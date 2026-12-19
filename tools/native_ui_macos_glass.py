#!/usr/bin/env python3
"""Live macOS Liquid Glass check for G20.

Two cases run in windows on this Mac. Both surfaces are AppKit's
NSGlassEffectView and NSGlassEffectContainerView, published through the
accessibility tree.

- surface: examples/native-controls/macos_glass.kes. The check finds the glass heading,
  captures the window, presses the native Dismiss button through AXPress, and
  requires the heading to disappear.
- cluster: examples/native-controls/macos_glass_cluster.kes. The check presses the native
  Later choice. The choice must reach Kestrel: the state text changes from
  "Choice pending" and the surface closes.

The calling process needs Accessibility permission for the presses and Screen
Recording permission for the captures. Evidence goes to
evidence/G20/macos-glass/: result.json, one folder per case, and the helpers.
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KESTREL = Path(os.environ.get("KESTREL_BIN", ROOT.parent / "kestrel" / "target" / "release" / "kestrel"))
OUT = ROOT / "evidence" / "G20" / "macos-glass"
PRESS_SOURCE = ROOT / "tools" / "native_ui_macos_ax_press.c"
WINDOW_SOURCE = ROOT / "tools" / "native_ui_macos_window_id.c"
LINKS = ["kui", "yogacore", "c++", "SDL3", "freetype", "harfbuzz", "unibreak", "fribidi", "sqlite3"]
CASES = (
    {"name": "surface", "source": ROOT / "apps" / "native_ui" / "macos_glass.kes",
     "press": "Dismiss", "prefix": "Liquid Glass"},
    {"name": "cluster", "source": ROOT / "apps" / "native_ui" / "macos_glass_cluster.kes",
     "press": "Later", "prefix": "Choice pending"},
)


def compile_tool(source: Path, output: Path, frameworks: list[str]) -> bool:
    args = ["clang", "-Wall"]
    for framework in frameworks:
        args += ["-framework", framework]
    args += ["-o", str(output), str(source)]
    compiled = subprocess.run(args, text=True, capture_output=True)
    if compiled.returncode != 0:
        print(compiled.stderr)
    return compiled.returncode == 0


def window_number(window_tool: Path, pid: int) -> int | None:
    for _ in range(100):
        found = subprocess.run([str(window_tool), str(pid)], text=True, capture_output=True)
        if found.returncode == 0 and found.stdout.strip().isdigit():
            return int(found.stdout.strip())
        time.sleep(0.2)
    return None


def capture(window: int, path: Path) -> bool:
    shot = subprocess.run(["screencapture", "-x", "-o", "-l", str(window), str(path)],
                          text=True, capture_output=True)
    return shot.returncode == 0 and path.exists() and path.stat().st_size > 0


def run_case(case: dict, press: Path, window_tool: Path, library: str, link_args: list[str]) -> dict:
    folder = OUT / case["name"]
    folder.mkdir(parents=True)
    app_path = folder / "app"
    built = subprocess.run(
        [str(KESTREL), "build", *link_args, str(case["source"]), "-o", str(app_path)],
        cwd=ROOT, env=dict(os.environ, LIBRARY_PATH=library), text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if built.returncode != 0:
        return {"name": case["name"], "pass": False, "error": "build failed",
                "build_output": built.stdout[-2000:]}

    observed: dict = {}
    pressed_code = None
    captured_before = captured_after = False
    window = None
    with (folder / "app-output.txt").open("w", encoding="utf-8") as log:
        app = subprocess.Popen([str(app_path)], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT)
        try:
            window = window_number(window_tool, app.pid)
            if window is not None:
                time.sleep(1.0)  # give the first frame time to post the native surface
                captured_before = capture(window, folder / "before-press.png")
                pressed = subprocess.run([str(press), str(app.pid), case["press"], case["prefix"], "gone"],
                                         text=True, capture_output=True, timeout=60)
                pressed_code = pressed.returncode
                try:
                    observed = json.loads(pressed.stdout.strip().splitlines()[-1])
                except (IndexError, json.JSONDecodeError):
                    observed = {"raw_output": pressed.stdout.strip(), "stderr": pressed.stderr.strip()}
                time.sleep(0.5)
                captured_after = capture(window, folder / "after-press.png")
        finally:
            app.terminate()
            try:
                app.wait(timeout=10)
            except subprocess.TimeoutExpired:
                app.kill()

    passed = (window is not None and pressed_code == 0 and observed.get("trusted") is True
              and observed.get("press_error") == 0 and observed.get("button_found") is True
              and observed.get("before_found") is True and observed.get("after_found") is False
              and str(observed.get("before", "")).startswith(case["prefix"])
              and captured_before and captured_after)
    return {
        "name": case["name"],
        "pass": passed,
        "surface": "NSGlassEffectView" if case["name"] == "surface" else "NSGlassEffectContainerView",
        "press_label": case["press"],
        "text_prefix": case["prefix"],
        "window_found": window is not None,
        "helper_exit": pressed_code,
        "captured_before": captured_before,
        "captured_after": captured_after,
        **observed,
    }


def main() -> int:
    if sys.platform != "darwin":
        print(json.dumps({"pass": False, "error": "this check runs on macOS only"}))
        return 1
    shutil.rmtree(OUT, ignore_errors=True)
    OUT.mkdir(parents=True)
    press = OUT / "ax_press"
    window_tool = OUT / "window_id"
    if not compile_tool(PRESS_SOURCE, press, ["ApplicationServices"]):
        return 1
    if not compile_tool(WINDOW_SOURCE, window_tool, ["CoreGraphics", "CoreFoundation"]):
        return 1
    library = ":".join(str(ROOT / "build" / part) for part in ("engine", "yoga")) + ":/opt/homebrew/lib"
    link_args = [arg for name in LINKS for arg in ("--link", name)]
    results = [run_case(case, press, window_tool, library, link_args) for case in CASES]
    passed = all(result["pass"] for result in results)
    report = {"pass": passed, "cases": results}
    (OUT / "result.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report))
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
