"""A packaged app that crashes leaves a report, and its next launch offers to send it.

Packages tests/kui/crashapp.kes by hand, ends it in each way an app can end and answers the next
launch's question from a script. A server on this computer receives the reports.
"""
import http.server
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("KUI_BUILD_DIR", ROOT / "build")) / "test-crashes"
MAC = sys.platform == "darwin"


class Reports(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        self.server.received.append(json.loads(self.rfile.read(int(self.headers["Content-Length"]))))
        self.send_response(self.server.answer)
        self.end_headers()

    def log_message(self, *_):
        pass


@unittest.skipUnless(BINARY.exists() and (MAC or sys.platform == "linux"), "run make test.crashes")
class Crashes(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.temp = Path(scratch.name).resolve()
        identity = "org.example.crashes." + self.temp.name.replace("_", "-")
        root = Path.home() / "Library/Application Support" if MAC else self.temp / "data"
        self.folder = root / "KestrelUI" / identity / "cache"
        if MAC:
            self.addCleanup(shutil.rmtree, self.folder.parent, ignore_errors=True)
        app = self.temp / "Crashes.app"
        self.program = app / ("Contents/MacOS/crashes" if MAC else "crashes")
        self.program.parent.mkdir(parents=True)
        shutil.copy(BINARY, self.program)
        info = app / ("Contents/Resources/app.json" if MAC else "app.json")
        info.parent.mkdir(exist_ok=True)
        info.write_text(json.dumps({"id": identity, "name": "crashes", "title": "Crash “Test”", "version": "1.2.0"}))
        if MAC:
            (app / "Contents/Info.plist").write_text(
                '<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict>'
                "<key>CFBundleExecutable</key><string>crashes</string>"
                f"<key>CFBundleIdentifier</key><string>{identity}</string></dict></plist>")
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Reports)
        self.server.received, self.server.answer = [], 204
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)

    def start(self, how, answers=(), frames=300):
        script = self.temp / "script.jsonl"
        script.write_text("".join(json.dumps({"type": "menu", "choose": label}) + "\n" for label in answers))
        env = dict(os.environ, KUI_HEADLESS="1", KUI_HTTP_LIVE="1", KUI_FRAMES=str(frames), KUI_FRAME_MS="16",
                   KUI_SCRIPT=str(script), XDG_DATA_HOME=str(self.temp / "data"),
                   KUI_TEST_CRASH_URL=f"http://127.0.0.1:{self.server.server_port}/crash")
        return subprocess.Popen([str(self.program), *([how] if how else [])], env=env, cwd=self.temp,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    def run_app(self, how="", answers=(), frames=300):
        app = self.start(how, answers, frames)
        output, messages = app.communicate(timeout=60)
        return app.returncode, output, messages

    def report(self):
        path = self.folder / "crash.txt"
        return path.read_text(encoding="utf-8") if path.exists() else None

    def leftovers(self):
        return [path.name for path in self.folder.glob("messages-*")] if self.folder.exists() else []

    def test_a_normal_end_leaves_nothing(self):
        for how in ("", "--exit"):
            code, _, _ = self.run_app(how)
            self.assertEqual((code, self.report(), self.leftovers()), (0, None, []), how)

    @unittest.skipUnless(sys.platform == "linux", "only Linux tells the exit handler how the program ended")
    def test_a_line_of_a_library_is_no_crash(self):
        code, _, messages = self.run_app("--noise")
        self.assertIn("error: a library wrote this", messages)
        self.assertEqual((code, self.report(), self.leftovers()), (0, None, []))

    def test_runtime_error_is_reported_and_still_printed(self):
        code, _, messages = self.run_app("--list")
        self.assertEqual(code, 1)
        self.assertIn("List index out of bounds", messages)
        report = self.report()
        self.assertTrue(report.startswith("App: Crash “Test” 1.2.0\nSystem: "), report)
        self.assertIn("runtime error: List index out of bounds", report)
        self.assertIn("Stack:\n", report)
        self.assertEqual(self.leftovers(), [])

        # The next launch sends it once.
        self.assertEqual(self.run_app(answers=["Show Report", "Send Report"], frames=3000)[0], 0)
        self.assertEqual(len(self.server.received), 1)
        sent = self.server.received[0]
        self.assertEqual((sent["app"], sent["version"]), (self.folder.parent.name, "1.2.0"))
        self.assertIn("List index out of bounds", sent["report"])
        self.assertNotIn(str(Path.home()), sent["report"])
        self.assertIsNone(self.report())

    def test_a_returned_error_is_reported(self):
        self.assertEqual(self.run_app("--error")[0], 1)
        self.assertIn("The disk is full", self.report())
        self.assertEqual(self.run_app(answers=["Don't Send"])[0], 0)
        self.assertIsNone(self.report())
        self.assertEqual(self.server.received, [])

    def test_endless_calls_are_reported(self):
        self.assertNotEqual(self.run_app("--deep")[0], 0)
        self.assertIn("The app stopped on signal", self.report())

    def test_a_fault_is_reported_and_a_kill_is_not(self):
        for number, reported in ((signal.SIGSEGV, True), (signal.SIGKILL, False)):
            app = self.start("--wait", frames=90000)
            self.assertEqual(app.stdout.readline(), "running\n")
            app.send_signal(number)
            app.communicate(timeout=60)
            if reported:
                self.assertIn(f"The app stopped on signal {int(number)}", self.report())
                (self.folder / "crash.txt").unlink()
            else:
                self.assertIsNone(self.report())
                self.assertEqual(len(self.leftovers()), 1)
                self.run_app()
                self.assertEqual((self.report(), self.leftovers()), (None, []))

    def test_a_refused_report_waits(self):
        self.run_app("--error")
        self.server.answer = 500
        self.run_app(answers=["Send Report"], frames=3000)
        self.assertEqual(len(self.server.received), 1)
        self.assertIn("The disk is full", self.report())


if __name__ == "__main__":
    unittest.main()
