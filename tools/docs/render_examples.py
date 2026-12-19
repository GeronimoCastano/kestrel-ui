#!/usr/bin/env python3
"""Render the real Kestrel UI examples under docs/site/examples/ui to clips.

Each `<name>.kes` with a sibling `<name>.script` becomes
docs/site/assets/clips/<relative-path>.mp4 and a matching `.png` poster. The
example runs headless at scale 2 with a fixed clock of 60 frames a second, the
rate a browser animates at, so a clip moves as smoothly as the app does. The
script gives each frame its own pointer or scroll event. `--check` re-renders
and fails when a committed clip or poster differs. Fonts and encoders change the
bytes between macOS versions, so `--min-ssim` accepts a clip whose every frame is
at least that similar to the committed one.
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXAMPLES = ROOT / "docs/site/examples/ui"
CLIPS = ROOT / "docs/site/assets/clips"
FPS = 60
FRAMES = 240
SCALE = 2


def compiler() -> str:
    return os.environ.get("KESTREL_BIN", str(ROOT.parent / "kestrel/target/release/kestrel"))


def environment(frames: Path) -> dict[str, str]:
    env = os.environ.copy()
    env.update({
        "KUI_HEADLESS": "1", "KUI_FRAME_MS": f"{1000 / FPS:.6f}", "KUI_FRAMES": str(FRAMES),
        "KUI_SCALE": str(SCALE), "KUI_SNAPSHOT_DIR": str(frames), "KUI_SNAPSHOT_FROM": "0",
    })
    # The build folder comes first, so an installed Kestrel UI never stands in for this checkout.
    libs = [ROOT / "build/engine", ROOT / "build/yoga", ROOT / "build/third_party/quickjs", Path("/opt/homebrew/lib")]
    existing = env.get("LIBRARY_PATH", "")
    env["LIBRARY_PATH"] = os.pathsep.join(str(p) for p in libs if p.exists()) + (os.pathsep + existing if existing else "")
    return env


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def lowest_ssim(made: Path, committed: Path) -> float:
    """The similarity of the least similar frame, from 0 to 1. Clips of another size or length score 0."""
    def shape(path: Path) -> str:
        return subprocess.run(["ffprobe", "-v", "error", "-count_frames", "-select_streams", "v:0", "-show_entries",
                               "stream=width,height,nb_read_frames", "-of", "csv=p=0", str(path)],
                              check=True, capture_output=True, text=True).stdout.strip()
    if shape(made) != shape(committed):
        return 0.0
    report = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", str(made), "-i", str(committed), "-lavfi",
                             "ssim=stats_file=-", "-f", "null", "-"], check=True, capture_output=True, text=True).stdout
    return min((float(value) for value in re.findall(r"All:([0-9.]+)", report)), default=0.0)


def render(source: Path, script: Path, destination: Path, poster: Path, check: bool, min_ssim: float | None) -> bool:
    with tempfile.TemporaryDirectory(prefix="kui-docs-clip-") as temp:
        temp = Path(temp)
        frames = temp / "frames"; frames.mkdir()
        binary = temp / "example"
        env = environment(frames)
        subprocess.run([compiler(), "build", "--root", str(ROOT), str(source), "-o", str(binary)],
                       cwd=ROOT, env=env, check=True)
        run_env = {**env, "KUI_SCRIPT": str(script)}
        subprocess.run([str(binary)], cwd=ROOT, env=run_env, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        made = temp / "clip.mp4"
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-framerate", str(FPS), "-i", str(frames / "frame-%05d.png"),
                        # The tags say how to read the colours. With the sRGB curve a browser shows the
                        # same colours as the page around the clip; without one it shows them darker.
                        "-vf", "scale=out_color_matrix=bt709:out_range=tv:flags=accurate_rnd+full_chroma_int,"
                               "setparams=color_primaries=bt709:color_trc=iec61966-2-1:colorspace=bt709",
                        "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18", "-preset", "slow",
                        "-movflags", "+faststart", "-an", str(made)], check=True)
        if check and min_ssim is not None:
            lowest = lowest_ssim(made, destination)
            print(f"{destination.name}: least similar frame {lowest:.4f}")
            return lowest >= min_ssim
        if check:
            return digest(made) == digest(destination) and digest(frames / "frame-00000.png") == digest(poster)
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(made, destination)
        shutil.copyfile(frames / "frame-00000.png", poster)
        return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--min-ssim", type=float, help="with --check, compare frames instead of bytes")
    args = parser.parse_args()
    ok = True
    for source in sorted(EXAMPLES.rglob("*.kes")):
        script = source.with_suffix(".script")
        if not script.exists():
            continue
        stem = "ui-" + source.relative_to(EXAMPLES).with_suffix("").as_posix().replace("/", "-")
        destination = CLIPS / f"{stem}.mp4"
        poster = CLIPS / f"{stem}.png"
        good = render(source, script, destination, poster, args.check, args.min_ssim)
        print(("ok " if good else "changed ") + str(destination.relative_to(ROOT)))
        ok &= good
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
