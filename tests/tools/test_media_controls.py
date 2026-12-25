"""A Linux desktop reads and uses the media controls of an app, over MPRIS.

The app is tests/kui/mediaapp.kes. It needs a display, a session bus and gdbus.
"""
import os
import subprocess
import sys
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("KUI_BUILD_DIR", ROOT / "build")) / "test-media"
PLACE, PLAYER = "/org/mpris/MediaPlayer2", "org.mpris.MediaPlayer2.Player"


def gdbus(name, place, method, *given):
    done = subprocess.run(["gdbus", "call", "--session", "--dest", name, "--object-path", place, "--method", method, *given],
                          capture_output=True, text=True)
    return done.stdout.strip() if done.returncode == 0 else None


def until(what, seconds=10):
    end = time.time() + seconds
    while True:
        found = what()
        if found or time.time() > end:
            return found
        time.sleep(0.05)


@unittest.skipUnless(sys.platform == "linux", "MPRIS is Linux's")
class MediaControls(unittest.TestCase):
    def setUp(self):
        self.app = subprocess.Popen([BINARY], cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(self.stop)
        self.name = until(self.find, 20)
        self.assertTrue(self.name, "the app never showed its sound")

    def stop(self):
        self.app.kill()
        self.app.wait()

    def find(self):
        names = gdbus("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus.ListNames") or ""
        return next((name for name in names.split("'") if name.startswith("org.mpris.MediaPlayer2.")), None)

    def read(self, name, interface=PLAYER):
        return gdbus(self.name, PLACE, "org.freedesktop.DBus.Properties.Get", interface, name)

    def press(self, name, *given):
        self.assertIsNotNone(gdbus(self.name, PLACE, f"{PLAYER}.{name}", *given))

    def place(self):
        return int(self.read("Position").split("int64 ")[1].split(">")[0])

    def test_controls(self):
        self.assertIn("'Radio'", self.read("Identity", "org.mpris.MediaPlayer2"))
        words = self.read("Metadata")
        for part in ('Räin "loud"', "['Somebody']", "It's sky", "file:///", "poster.jpg"):
            self.assertIn(part, words)
        self.assertIn("int64 4", words.split("mpris:length")[1])
        self.assertIn("Paused", self.read("PlaybackStatus"))
        self.assertIn("true", self.read("CanGoNext"))
        self.press("Play")
        self.assertTrue(until(lambda: "Playing" in self.read("PlaybackStatus")))
        self.press("PlayPause")
        self.assertTrue(until(lambda: "Paused" in self.read("PlaybackStatus")))
        self.press("SetPosition", "/org/kestrel/sound/1", "1000000")
        self.assertTrue(until(lambda: abs(self.place() - 1000000) < 100000))
        self.press("Seek", "2000000")
        self.assertTrue(until(lambda: abs(self.place() - 3000000) < 100000))
        self.press("Seek", "--", "-9000000")
        self.assertTrue(until(lambda: self.place() < 100000))
        self.press("Next")
        self.assertTrue(until(lambda: "'Wind'" in self.read("Metadata")))
        self.press("Previous")
        self.assertTrue(until(lambda: self.find() is None), "the controls stayed after the app took the sound away")


if __name__ == "__main__":
    unittest.main()
