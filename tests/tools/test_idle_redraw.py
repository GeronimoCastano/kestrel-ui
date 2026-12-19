"""Idle redraw: a native window with no input draws almost nothing.

Opens the built counter in a window, sends no input, and counts the frames
the engine renders while it sits idle. Skips when the app is not built or when no
window can open, so it runs only where a display exists.
"""
import os
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
APP = ROOT / "build" / "counter"
IDLE_SECONDS = 2.0
MAX_IDLE_FRAMES = 3


def frames_drawn(path):
    """Count the frame-metrics lines the engine writes once per rendered frame."""
    with open(path, encoding="utf-8") as handle:
        return sum(1 for line in handle if line.startswith("{"))


class IdleRedraw(unittest.TestCase):
    def test_idle_window_draws_no_frames(self):
        if not APP.exists():
            self.skipTest("run make counter first")
        with tempfile.TemporaryDirectory() as scratch:
            ready = os.path.join(scratch, "ready")
            metrics = os.path.join(scratch, "frames.jsonl")
            # The window opens behind other apps' windows and without taking focus, so the
            # test never comes forward or takes the keyboard.
            env = dict(os.environ, KUI_READY_FILE=ready, KUI_DPR="1", KUI_WINDOW_WIDTH="1280",
                       KUI_WINDOW_HEIGHT="800", KUI_FRAME_METRICS="1", KUI_WINDOW_BACKGROUND="1",
                       SDL_MAC_BACKGROUND_APP="1", SDL_WINDOW_ACTIVATE_WHEN_SHOWN="0")
            with open(metrics, "w", encoding="utf-8") as output:
                process = subprocess.Popen([str(APP)], env=env, stdout=output, stderr=subprocess.DEVNULL)
                try:
                    deadline = time.monotonic() + 15.0
                    while (not os.path.exists(ready) and process.poll() is None
                           and time.monotonic() < deadline):
                        time.sleep(0.02)
                    if not os.path.exists(ready):
                        self.skipTest("the window did not open")
                    time.sleep(0.5)
                    before = frames_drawn(metrics)
                    time.sleep(IDLE_SECONDS)
                    drawn = frames_drawn(metrics) - before
                finally:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
        self.assertLessEqual(drawn, MAX_IDLE_FRAMES,
                             f"{drawn} frames drawn in {IDLE_SECONDS} s with no input")


if __name__ == "__main__":
    unittest.main()
