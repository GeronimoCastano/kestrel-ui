"""The generic macOS packager writes the bundle layout its runtime reads."""
import importlib.util
import json
import plistlib
import stat
import tempfile
import unittest
from pathlib import Path
from unittest import mock


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("macos_app", ROOT / "tools/package/macos_app.py")
macos_app = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(macos_app)


class MacOSApp(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.temp = Path(scratch.name)
        self.source_root = self.temp / "source"
        self.source_root.mkdir()
        (self.source_root / "main.kes").write_text(
            'let _ := "assets/icons/search.svg"\n', encoding="utf-8"
        )
        (self.source_root / "data").mkdir()
        (self.source_root / "data/hello.txt").write_text("hello\n", encoding="utf-8")
        (self.source_root / "NOTES.md").write_text("notes\n", encoding="utf-8")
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
        self.out = self.temp / "out"

    def args(self, *extra):
        return macos_app.parser().parse_args([
            "main.kes", "--name", "Test App", "--bundle-id", "com.example.testapp",
            "--executable", "testapp", "--version", "0.2.0", "--root", str(self.source_root),
            "--out", str(self.out), "--kestrel", str(self.compiler),
            "--extra-resource", "NOTES.md", *extra,
        ])

    def build(self, *extra):
        with mock.patch.object(macos_app, "bundle_libraries"), mock.patch.object(macos_app, "sign"):
            return macos_app.build_bundle(self.args(*extra))

    def test_bundle_contains_manifest_resources_ui_assets_and_plist(self):
        app = self.build()
        self.assertEqual(app.resolve(), (self.out / "Test App.app").resolve())
        self.assertTrue((app / "Contents/MacOS/testapp").is_file())
        self.assertTrue((app / "Contents/MacOS/data/hello.txt").is_file())
        self.assertEqual((app / "Contents/MacOS/NOTES.md").read_text(), "notes\n")
        self.assertTrue((app / "Contents/Resources/assets/icons/search.svg").is_file())
        for font in macos_app.CORE_FONTS:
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
        self.assertEqual(sorted(path.name for path in self.out.iterdir()), ["Test App.app"])

    def test_icon_is_copied_and_configured(self):
        icon = self.temp / "Test.icns"
        icon.write_bytes(b"fake icon")
        app = self.build("--icon", str(icon))
        self.assertEqual((app / "Contents/Resources/Test.icns").read_bytes(), b"fake icon")
        with open(app / "Contents/Info.plist", "rb") as handle:
            self.assertEqual(plistlib.load(handle)["CFBundleIconFile"], "Test")

    def test_resource_paths_cannot_escape_the_root(self):
        with self.assertRaises(SystemExit):
            macos_app.copy_resource(self.source_root, "../outside.txt", self.out)


if __name__ == "__main__":
    unittest.main()
