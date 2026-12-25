"""An app's own native files: which ones each platform gets, and that they compile and link."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
BATTERY = ROOT / "docs/site/examples/native/battery"


class NativeFiles(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.out = self.folder / "out"
        self.manifest = self.folder / "app.json"
        self.name([BATTERY / f"power.{ending}" for ending in ("c", "m", "java")])

    def name(self, paths):
        self.manifest.write_text(json.dumps({"native": [str(path) for path in paths]}))

    def tool(self, *words):
        return subprocess.run([sys.executable, str(ROOT / "tools/package/native.py"), *map(str, words)],
                              capture_output=True, text=True)

    def test_each_ending_goes_to_its_platform(self):
        self.assertEqual(self.tool("list", ".c", self.manifest).stdout.strip(), str(BATTERY / "power.c"))
        self.assertEqual(self.tool("java", self.out, self.manifest).stdout.strip(), str(self.out.resolve()))
        self.assertEqual([path.name for path in self.out.rglob("*.java")], ["power.java"])

    def test_two_java_files_with_one_name_both_stay(self):
        other = self.folder / "power.java"
        other.write_text("class Other {}\n")
        self.name([BATTERY / "power.java", other])
        self.tool("java", self.out, self.manifest)
        self.assertEqual(len(list(self.out.rglob("power.java"))), 2)

    def test_an_app_without_native_files_adds_nothing(self):
        for text in ('{"resources": []}', '{"native": [], "resources": []}'):
            self.manifest.write_text(text)
            for words in (["list", ".c", self.manifest], ["java", self.out, self.manifest], ["objects", self.out, self.manifest, "cc"]):
                done = self.tool(*words)
                self.assertEqual((done.returncode, done.stdout.strip()), (0, ""), done.stderr)
            self.assertFalse(self.out.exists())

    @unittest.skipUnless(shutil.which("cc"), "needs a C compiler")
    def test_a_c_file_becomes_an_object(self):
        source = self.folder / "a file.c"
        source.write_text("int seven(void) { return 7; }\n")
        self.name([source])
        done = self.tool("objects", self.out, self.manifest, "cc", "-O1")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertTrue(Path(done.stdout.strip()).is_file())

    @unittest.skipUnless(shutil.which("cc"), "needs a C compiler")
    def test_a_mistake_stops_the_package(self):
        source = self.folder / "wrong.c"
        source.write_text("int seven(void) { return }\n")
        self.name([source])
        done = self.tool("objects", self.out, self.manifest, "cc")
        self.assertNotEqual(done.returncode, 0)
        self.assertIn("wrong.c", done.stderr)

    @unittest.skipUnless(sys.platform == "darwin", "needs Apple's compilers")
    def test_objective_c_and_swift_link_into_one_program(self):
        (self.folder / "words.h").write_text("int words(void);\n")
        (self.folder / "words.swift").write_text(
            'import Foundation\n@_cdecl("words")\npublic func count() -> CInt { CInt("a b".split(separator: " ").count) }\n')
        main = self.folder / "main.c"
        main.write_text("int words(void);\nint power_level(void);\nint main(void) { return words() == 2 && power_level() >= -1 ? 0 : 1; }\n")
        self.name([BATTERY / "power.m", self.folder / "words.swift", main])
        done = self.tool("apple", self.out, self.manifest, "macosx", "arm64-apple-macos13.0")
        self.assertEqual(done.returncode, 0, done.stderr)
        program = self.folder / "program"
        subprocess.run(["xcrun", "clang", "-target", "arm64-apple-macos13.0", *done.stdout.split(), "-o", str(program)], check=True)
        self.assertEqual(subprocess.run([str(program)]).returncode, 0)


if __name__ == "__main__":
    unittest.main()
