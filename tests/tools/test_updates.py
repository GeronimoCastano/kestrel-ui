"""An installed app finds a signed release, replaces itself and starts the new version.

Packages tests/kui/updatesapp.kes by hand as an old and a new version, signs the new one with
release.py, serves it on this computer and answers the dialogs from a script. Runs where an app
replaces its own files: macOS bundles, and folders and AppImages on Linux.
"""
import contextlib
import functools
import http.server
import io
import json
import os
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/package"))
import release  # noqa: E402

BINARY = Path(os.environ.get("KUI_BUILD_DIR", ROOT / "build")) / "test-updates"
MAC = sys.platform == "darwin"
SEED = bytes(range(32))
ACCEPT = ["Install Update", "Relaunch Now"]


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_request(self, *_):
        self.server.requested.append(self.path.lstrip("/"))

    def log_message(self, *_):
        pass


@unittest.skipUnless(BINARY.exists() and (MAC or sys.platform == "linux"), "run make test.updates")
class Updates(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.temp = Path(scratch.name).resolve()
        # Downloads go to a folder named after the app, so each test is an app of its own.
        self.identity = "org.example.updates." + self.temp.name.replace("_", "-")
        if MAC:
            support = Path.home() / "Library/Application Support/KestrelUI" / self.identity
            self.addCleanup(shutil.rmtree, support, ignore_errors=True)
        self.site = self.temp / "site"
        self.site.mkdir()
        self.installed = self.build("installed", "1.9.0")
        handler = functools.partial(Quiet, directory=str(self.site))
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
        self.requested = server.requested = []
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        self.url = f"http://127.0.0.1:{server.server_port}/update.json"

    def build(self, folder, version, identity=None, minimum="13.0"):
        identity = identity or self.identity
        parent = self.temp / folder
        app = parent / ("Up dates.app" if MAC else "updates")
        info = json.dumps({"id": identity, "name": "updates", "title": "Up dates", "version": version})
        if MAC:
            (app / "Contents/MacOS").mkdir(parents=True)
            (app / "Contents/Resources").mkdir()
            shutil.copy(BINARY, app / "Contents/MacOS/updates")
            (app / "Contents/Resources/app.json").write_text(info)
            (app / "Contents/Info.plist").write_text(
                '<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict>'
                "<key>CFBundleExecutable</key><string>updates</string>"
                "<key>CFBundlePackageType</key><string>APPL</string>"
                f"<key>CFBundleIdentifier</key><string>{identity}</string>"
                f"<key>LSMinimumSystemVersion</key><string>{minimum}</string>"
                f"<key>CFBundleShortVersionString</key><string>{version}</string></dict></plist>")
            subprocess.run(["codesign", "--force", "--sign", "-", str(app)], check=True, capture_output=True)
        else:
            app.mkdir(parents=True)
            shutil.copy(BINARY, app / "updates")
            (app / "app.json").write_text(info)
            start = app / "AppRun"
            start.write_text('#!/bin/sh\nexec "$(dirname "$(readlink -f "$0")")/updates" "$@"\n')
            start.chmod(0o755)
        return app

    def publish(self, version, **options):
        app = self.build("release-" + version, version, **options)
        if MAC:
            subprocess.run(["ditto", "-c", "-k", "--keepParent", str(app), str(self.site / "updates-macos.zip")], check=True)
        else:
            name = f"updates-linux-{platform.machine()}.tar.gz"
            with tarfile.open(self.site / name, "w:gz") as archive:
                archive.add(app, app.name)
        self.sign("Faster.\n“Quotes” and é.")

    def sign(self, notes=""):
        # The test app takes its key from the environment, which release.py warns about.
        with contextlib.redirect_stderr(io.StringIO()), contextlib.redirect_stdout(io.StringIO()):
            release.write_manifest(self.site, SEED, notes, "")

    def run_app(self, answers, key=None, seconds=30):
        """Runs the installed copy and returns how its update went, as its last frame shows it."""
        script = self.temp / "script.jsonl"
        script.write_text("".join(json.dumps({"type": "menu", "choose": label}) + "\n" for label in answers))
        inside = "Contents/MacOS/updates" if MAC else "updates"
        env = dict(os.environ, KUI_HEADLESS="1", KUI_HTTP_LIVE="1", KUI_FRAMES="1500", KUI_FRAME_MS="16",
                   KUI_SCRIPT=str(script), KUI_TEST_UPDATE_URL=self.url, XDG_DATA_HOME=str(self.temp / "data"),
                   KUI_TEST_UPDATE_KEY=key or release.public_key(SEED).hex())
        tree = self.temp / "tree.json"
        env["KUI_INSPECT_TREE"] = str(tree)
        subprocess.run([str(self.installed / inside)], env=env, timeout=seconds, check=True, cwd=self.temp)
        return tree.read_text(encoding="utf-8")

    def version(self, app=None):
        inside = "Contents/Resources/app.json" if MAC else "app.json"
        return json.loads(((app or self.installed) / inside).read_text())["version"]

    def started(self):
        """Whether the installed copy, which is the new version, was opened."""
        mark = self.installed / ("Contents/Resources/started" if MAC else "started")
        deadline = time.monotonic() + 60  # it returns as soon as the app opens; a busy machine takes long
        while not mark.exists() and time.monotonic() < deadline:
            time.sleep(0.05)
        # Off macOS the new copy inherits this test's settings, so end it before its folder goes.
        subprocess.run(["pkill", "-f", str(self.installed)])
        while subprocess.run(["pgrep", "-f", str(self.installed)], capture_output=True).returncode == 0 and time.monotonic() < deadline:
            time.sleep(0.05)
        return mark.exists()

    def assert_clean(self):
        """Nothing stays behind next to the app."""
        self.assertEqual([path.name for path in self.installed.parent.iterdir()], [self.installed.name])

    def test_installs_and_relaunches(self):
        self.publish("1.10.0")
        self.run_app(ACCEPT)
        self.assertEqual(self.version(), "1.10.0")
        self.assertTrue(self.started())
        self.assert_clean()

    def test_installs_on_quit(self):
        self.publish("1.10.0")
        self.assertIn("1.9.0: Ready", self.run_app(["Install Update", "When I Quit"]))
        self.assertEqual(self.version(), "1.10.0")
        time.sleep(1)
        self.assertFalse((self.installed / ("Contents/Resources/started" if MAC else "started")).exists())
        self.assert_clean()

    def test_later_and_older_change_nothing(self):
        for version, answers, status in (("1.10.0", ["Later"], "Available"), ("1.8.9", ACCEPT, "Current"),
                                         ("1.9.0", ACCEPT, "Current")):
            with self.subTest(version=version):
                shutil.rmtree(self.site)
                self.site.mkdir()
                self.publish(version)
                self.assertIn(status, self.run_app(answers))
                self.assertEqual(self.version(), "1.9.0")
                self.assert_clean()

    def test_refuses_what_the_developer_did_not_sign(self):
        self.publish("1.10.0")
        self.assertIn("not signed", self.run_app(ACCEPT, key=release.public_key(bytes(32)).hex()))
        self.assertEqual(self.version(), "1.9.0")
        manifest = json.loads((self.site / "update.json").read_text())
        manifest["release"] = manifest["release"].replace("1.10.0", "1.11.0")
        (self.site / "update.json").write_text(json.dumps(manifest))
        self.assertIn("not signed", self.run_app(ACCEPT))
        self.assertEqual(self.version(), "1.9.0")
        self.assert_clean()

    def test_refuses_a_changed_package(self):
        self.publish("1.10.0")
        package = next(path for path in self.site.iterdir() if path.name != "update.json")
        with package.open("ab") as out:
            out.write(b"x")
        self.assertIn("damaged", self.run_app(ACCEPT))
        self.assertEqual(self.version(), "1.9.0")
        self.assert_clean()

    def test_refuses_another_app(self):
        self.publish("1.10.0", identity="org.example.other")
        self.assertIn("another app", self.run_app(ACCEPT))
        self.assertEqual(self.version(), "1.9.0")

    @unittest.skipUnless(MAC, "a bundle names its oldest macOS")
    def test_refuses_a_version_for_a_newer_system(self):
        self.publish("1.10.0", minimum="99.0")
        self.assertIn("newer version of macOS", self.run_app(ACCEPT))
        self.assertEqual(self.version(), "1.9.0")
        self.assert_clean()

    @unittest.skipIf(os.geteuid() == 0, "root may write anywhere")
    def test_leaves_a_read_only_copy_alone(self):
        self.publish("1.10.0")
        self.installed.parent.chmod(0o555)
        self.addCleanup(self.installed.parent.chmod, 0o755)
        self.assertIn("Available", self.run_app(["Download"]))
        self.assertEqual(self.requested, ["update.json"])
        self.assertEqual(self.version(), "1.9.0")

    def test_reports_a_server_that_is_missing(self):
        self.assertIn("answered with an error (404)", self.run_app(ACCEPT))
        self.url = "http://127.0.0.1:1/update.json"
        self.assertIn("did not answer", self.run_app(ACCEPT))
        self.url = "http://example.com/update.json"
        self.assertIn("must use HTTPS", self.run_app(ACCEPT))

    @unittest.skipUnless(sys.platform == "linux", "AppImages run on Linux")
    def test_replaces_an_appimage(self):
        # An AppImage runs its program from a mount and names itself in APPIMAGE.
        image = self.temp / "images" / "updates.AppImage"
        image.parent.mkdir()
        image.write_bytes(b"old")
        self.publish("1.10.0")
        new = self.site / f"updates-linux-{platform.machine()}.AppImage"
        new.write_text(f'#!/bin/sh\necho yes > "{self.temp}/image-started"\n')
        self.sign()
        os.environ.update(APPIMAGE=str(image), APPDIR=str(self.installed))
        self.addCleanup(os.environ.pop, "APPIMAGE")
        self.addCleanup(os.environ.pop, "APPDIR")
        self.run_app(ACCEPT)
        self.assertEqual(image.read_bytes(), new.read_bytes())
        self.assertEqual(self.version(), "1.9.0")
        deadline = time.monotonic() + 10
        while not (self.temp / "image-started").exists() and time.monotonic() < deadline:
            time.sleep(0.05)
        self.assertTrue((self.temp / "image-started").exists())
        self.assertEqual([path.name for path in image.parent.iterdir()], [image.name])


if __name__ == "__main__":
    unittest.main()
