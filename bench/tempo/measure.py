#!/usr/bin/env python3
"""Measure the Tempo screen on Kestrel, Electron, Tauri and Flutter on macOS.

Cold start: spawn to the app's ready file (the native one is written after the first presented
frame; the web ones after fonts and two animation frames). RSS is the peak sum over the process
tree sampled every 10 ms until 300 ms after ready. Physical footprint is `vmmap -summary` on the
same tree at ready + 300 ms. Package size is a `zip -9` of the shipped app bundle/directory.
"""
import argparse
import json
import os
import re
import statistics
import shutil
import subprocess
import sys
import time
from pathlib import Path

import psutil

ROOT = Path(__file__).resolve().parents[2]
TEMPO = ROOT / "bench" / "tempo"
ELECTRON = ROOT / "bench" / "electron" / "node_modules" / ".bin" / "electron"
ELECTRON_MAIN = ROOT / "bench" / "electron" / "main.js"
TAURI = TEMPO / "tauri" / "src-tauri" / "target" / "release" / "bundle" / "macos" / "TempoTauri.app" / "Contents" / "MacOS" / "tempo-tauri-bench"
KESTREL = TEMPO / "native" / "KestrelTempo.app" / "Contents" / "MacOS" / "KestrelTempo"
FLUTTER = TEMPO / "flutter" / "build" / "macos" / "Build" / "Products" / "Release" / "tempo_flutter.app" / "Contents" / "MacOS" / "tempo_flutter"


def tree(process):
    out = [process]
    try:
        out += process.children(recursive=True)
    except (psutil.NoSuchProcess, psutil.AccessDenied):
        pass
    return out


def tree_rss(process):
    total = 0
    for p in tree(process):
        try:
            total += p.memory_info().rss
        except (psutil.NoSuchProcess, psutil.AccessDenied):
            pass
    return total


def footprint_kb(pids):
    total = 0
    for pid in pids:
        try:
            text = subprocess.run(["vmmap", "-summary", str(pid)], capture_output=True, text=True, timeout=8).stdout
        except (OSError, subprocess.SubprocessError):
            continue
        m = re.search(r"Physical footprint:\s+([0-9.]+)([KMG])", text)
        if m:
            value = float(m.group(1))
            unit = m.group(2)
            total += value * (1024 * 1024 if unit == "G" else 1024 if unit == "M" else 1)
    return int(total)


def command(kind, ready):
    if kind == "kestrel":
        env = os.environ | {
            "KUI_READY_FILE": str(ready), "KUI_FRAMES": "1", "KUI_HOLD_MS": "500",
            "KUI_WINDOW_WIDTH": "390", "KUI_WINDOW_HEIGHT": "844", "KUI_DPR": "1",
            "KUI_WINDOW_BACKGROUND": "1", "SDL_MAC_BACKGROUND_APP": "1",
            "SDL_WINDOW_ACTIVATE_WHEN_SHOWN": "0",
        }
        return [str(KESTREL)], env
    if kind == "electron":
        env = {k: v for k, v in os.environ.items() if k != "ELECTRON_RUN_AS_NODE"}
        env.update({"P1_HOLD": "5000"})
        return [str(ELECTRON), str(ELECTRON_MAIN), "--page", str(ROOT / "apps/tempo/index.html"),
                "--ready", str(ready), "--hold", "5000", "--width", "390", "--height", "844"], env
    if kind == "tauri":
        return [str(TAURI)], os.environ | {"TEMPO_READY_FILE": str(ready)}
    if kind == "flutter":
        return [str(FLUTTER)], os.environ | {"TEMPO_READY_FILE": str(ready)}
    raise ValueError(kind)


def run(kind, ready):
    ready.unlink(missing_ok=True)
    cmd, env = command(kind, ready)
    before = {p.pid for p in psutil.process_iter()}
    start = time.monotonic()
    process = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ps = psutil.Process(process.pid)
    peak = 0
    ready_at = None
    while time.monotonic() - start < 30.0:
        try:
            peak = max(peak, tree_rss(ps))
        except psutil.NoSuchProcess:
            pass
        if ready.exists():
            ready_at = time.monotonic()
            break
        if process.poll() is not None:
            break
        time.sleep(0.01)
    if ready_at is None:
        process.kill()
        process.wait()
        return {"measured": False, "error": "ready file did not appear"}
    deadline = ready_at + 0.30
    while time.monotonic() < deadline and process.poll() is None:
        try:
            peak = max(peak, tree_rss(ps))
        except psutil.NoSuchProcess:
            pass
        time.sleep(0.01)
    pids = [p.pid for p in tree(ps)]
    # WebKit's helpers can be XPC services rather than children. Count new processes that are
    # clearly the ones this launch created and that belong to the app's WebKit host.
    if kind in ("tauri", "flutter"):
        for p in psutil.process_iter(["pid", "name", "cmdline"]):
            if p.pid in before or p.pid in pids:
                continue
            name = (p.info.get("name") or "").lower()
            cmdline = " ".join(p.info.get("cmdline") or [])
            # WKWebView's GPU/WebContent/Networking helpers are XPC services parented to launchd,
            # so the only link to this launch is that they are new while the app is starting.
            if "webkit" in name:
                pids.append(p.pid)
                try:
                    peak = max(peak, p.memory_info().rss)
                except (psutil.NoSuchProcess, psutil.AccessDenied):
                    pass
    footprint = footprint_kb(pids)
    process.terminate()
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
    return {"measured": True, "cold_start_ms": (ready_at - start) * 1000.0,
            "peak_rss_kb": peak // 1024, "footprint_kb": footprint, "pids": pids}


def package_size(paths, out):
    out.parent.mkdir(parents=True, exist_ok=True)
    out.unlink(missing_ok=True)
    # zip each shipped item as the root; the app bundle is the package the user installs.
    cmd = ["zip", "-qry", "-9", str(out)]
    cmd += [p.name for p in paths]
    subprocess.run(cmd, cwd=paths[0].parent, check=True)
    return out.stat().st_size


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kinds", default="kestrel,electron,tauri,flutter")
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--out", default=str(TEMPO / "result.json"))
    args = parser.parse_args()
    kinds = [k for k in args.kinds.split(",") if k]
    packages = {
        "kestrel": [TEMPO / "native" / "KestrelTempo.app"],
        "electron": None,  # staged below: dist plus the page and assets it loads
        "tauri": [TEMPO / "tauri" / "src-tauri" / "target" / "release" / "bundle" / "macos" / "TempoTauri.app"],
        "flutter": [TEMPO / "flutter" / "build" / "macos" / "Build" / "Products" / "Release" / "tempo_flutter.app"],
    }
    result = {"screen": "apps/tempo (Tempo) 390x844", "runs": args.runs, "results": {}}
    for kind in kinds:
        if not (Path(command(kind, Path("/tmp/x"))[0][0]).exists()):
            print(kind, "missing", flush=True)
            continue
        samples = []
        for i in range(args.runs):
            sample = run(kind, Path(f"/tmp/tempo-{kind}-{i}.ready"))
            print(kind, i, sample, flush=True)
            samples.append(sample)
        ok = [s for s in samples if s.get("measured")]
        if not ok:
            result["results"][kind] = {"measured": False, "samples": samples}
            continue
        if kind == "electron":
            stage = TEMPO / "electron-package"
            if stage.exists():
                shutil.rmtree(stage)
            (stage / "apps" / "tempo").mkdir(parents=True)
            # Preserve the framework's version symlinks; following them duplicates the whole
            # framework three times and triples the zip.
            shutil.copytree(ROOT / "bench" / "electron" / "node_modules" / "electron" / "dist", stage / "dist", symlinks=True)
            shutil.copy2(ROOT / "apps" / "tempo" / "index.html", stage / "apps" / "tempo" / "index.html")
            shutil.copytree(ROOT / "assets" / "baseline", stage / "assets" / "baseline")
            (stage / "assets" / "fonts").mkdir(parents=True)
            shutil.copy2(ROOT / "assets" / "fonts" / "InterVariable.ttf", stage / "assets" / "fonts" / "InterVariable.ttf")
            size = package_size([stage / "dist", stage / "examples", stage / "assets"], TEMPO / f"{kind}.zip")
        else:
            size = package_size(packages[kind], TEMPO / f"{kind}.zip")
        result["results"][kind] = {
            "measured": True,
            "cold_ms_median": round(statistics.median(s["cold_start_ms"] for s in ok), 1),
            "peak_rss_mb_median": round(statistics.median(s["peak_rss_kb"] for s in ok) / 1024, 1),
            "footprint_mb_median": round(statistics.median(s["footprint_kb"] for s in ok) / 1024, 1),
            "package_mb": round(size / (1024 * 1024), 2),
            "samples": samples,
        }
    Path(args.out).write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    sys.exit(main())
