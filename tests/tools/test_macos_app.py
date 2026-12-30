"""The Kestrel-native macOS packager writes the bundle layout its runtime reads."""
import json
import os
import plistlib
import shutil
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
PACKAGER = ROOT / "tools/package/macos_app.kes"
KESTREL = Path(os.environ.get("KESTREL_BIN", ROOT.parent / "kestrel/target/release/kestrel"))


@unittest.skipUnless(KESTREL.exists(), "the sibling Kestrel compiler is required")
class NativeMacOSApp(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.temp = Path(scratch.name)
        self.root = self.temp / "source root"
        self.root.mkdir()
        (self.root / "main.kes").write_text("// built by the fake compiler\n", encoding="utf-8")
        (self.root / "data").mkdir()
        (self.root / "data/hello.txt").write_text("hello\n", encoding="utf-8")
        (self.root / "NOTES.md").write_text("notes\n", encoding="utf-8")
        self.compiler = self.temp / "fake-kestrel"
        self.compiler.write_text(
            "#!/usr/bin/env python3\n"
            "import json, pathlib, sys\n"
            "out = pathlib.Path(sys.argv[sys.argv.index('-o') + 1])\n"
            "manifest = pathlib.Path(sys.argv[sys.argv.index('--manifest') + 1])\n"
            "out.write_bytes(b'fake executable')\n"
            "out.chmod(0o755)\n"
            "manifest.write_text(json.dumps({'resources': ['data/hello.txt']}))\n",
            encoding="utf-8",
        )
        self.compiler.chmod(self.compiler.stat().st_mode | stat.S_IXUSR)
        stubs = self.temp / "stubs"
        stubs.mkdir()
        self.log = self.temp / "tools.log"
        for name in ("dylibbundler", "codesign"):
            script = stubs / name
            script.write_text(
                "#!/bin/sh\n"
                f'printf "%s %s\\n" "{name}" "$*" >> "$PACKAGING_TEST_LOG"\n'
                "exit 0\n",
                encoding="utf-8",
            )
            script.chmod(script.stat().st_mode | stat.S_IXUSR)
        self.env = dict(os.environ)
        self.env["PATH"] = str(stubs) + os.pathsep + self.env.get("PATH", "")
        self.env["PACKAGING_TEST_LOG"] = str(self.log)
        self.out = self.temp / "out"

    def package(self, *extra, source="main.kes"):
        command = [
            str(KESTREL), "run", "--root", str(ROOT), str(PACKAGER), "--",
            source, "--name", "Test App", "--bundle-id", "com.example.testapp",
            "--executable", "testapp", "--version", "0.2.0",
            "--root", str(self.root), "--out", str(self.out),
            "--ui-root", str(ROOT), "--kestrel", str(self.compiler),
            "--extra-resource", "NOTES.md", *extra,
        ]
        return subprocess.run(command, cwd=ROOT, env=self.env,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    def test_bundle_contains_manifest_resources_ui_fonts_and_plist(self):
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stdout)
        app = self.out / "Test App.app"
        self.assertTrue((app / "Contents/MacOS/testapp").is_file())
        self.assertTrue((app / "Contents/MacOS/data/hello.txt").is_file())
        self.assertEqual((app / "Contents/MacOS/NOTES.md").read_text(), "notes\n")
        for font in ("InterVariable.ttf", "JetBrainsMono-Regular.ttf", "LexendDeca-Regular.ttf", "NewCMMath-Regular.otf"):
            self.assertTrue((app / "Contents/Resources/assets/fonts" / font).is_file(), font)
        self.assertTrue((app / "Contents/Resources/assets/licenses/Inter-OFL.txt").is_file())
        with open(app / "Contents/Info.plist", "rb") as handle:
            info = plistlib.load(handle)
        self.assertEqual(info["CFBundleExecutable"], "testapp")
        self.assertEqual(info["CFBundleIdentifier"], "com.example.testapp")
        self.assertEqual(info["CFBundleName"], "Test App")
        self.assertEqual(info["CFBundleShortVersionString"], "0.2.0")
        self.assertEqual(info["CFBundleVersion"], "1")
        self.assertTrue(info["NSHighResolutionCapable"])
        self.assertEqual(json.loads((app / "Contents/Resources/app.json").read_text(encoding="utf-8")),
                         {"id": "com.example.testapp", "name": "testapp", "title": "Test App", "version": "0.2.0"})
        self.assertEqual(sorted(path.name for path in self.out.iterdir()), ["Test App.app"])
        called = self.log.read_text(encoding="utf-8")
        self.assertIn("dylibbundler -od -b -x", called)
        self.assertIn("codesign --force --deep --sign -", called)
        self.assertIn("codesign --verify --deep --strict", called)

    def test_icon_is_copied_and_configured(self):
        icon = self.temp / "Test.icns"
        icon.write_bytes(b"fake icon")
        result = self.package("--icon", str(icon), "--microphone", "Records <notes>", "--camera", "Scans tickets")
        self.assertEqual(result.returncode, 0, result.stdout)
        app = self.out / "Test App.app"
        self.assertEqual((app / "Contents/Resources/Test.icns").read_bytes(), b"fake icon")
        with open(app / "Contents/Info.plist", "rb") as handle:
            info = plistlib.load(handle)
        self.assertEqual(info["CFBundleIconFile"], "Test")
        self.assertEqual(info["NSMicrophoneUsageDescription"], "Records <notes>")
        self.assertEqual(info["NSCameraUsageDescription"], "Scans tickets")

    def test_resource_paths_cannot_escape_the_root(self):
        result = self.package("--extra-resource", "../outside.txt")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("unsafe extra resource path", result.stdout)


if __name__ == "__main__":
    unittest.main()
