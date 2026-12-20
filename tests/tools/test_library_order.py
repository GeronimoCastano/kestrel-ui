"""A build in this checkout links its own engine, even with Kestrel UI installed through Homebrew."""
import re
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# A Homebrew library folder that comes just before the engine's build folder in the same path.
INSTALLED_FIRST = re.compile(r"(?:homebrew|prefix\}|HOMEBREW_PREFIX\}?|BREW_PREFIX\))/lib\b.{0,120}?\bengine\b", re.S)


class LibraryOrder(unittest.TestCase):
    def test_build_folders_come_before_installed_libraries(self):
        sources = [ROOT / "Makefile"]
        for folder in ("tools", "tests"):
            sources += [path for path in (ROOT / folder).rglob("*") if path.suffix in (".py", ".sh")]
        wrong = []
        for path in sources:
            if path == Path(__file__).resolve():
                continue
            text = path.read_text(encoding="utf-8")
            wrong += [f"{path.relative_to(ROOT)}:{text.count(chr(10), 0, match.start()) + 1}"
                      for match in INSTALLED_FIRST.finditer(text)]
        self.assertEqual(wrong, [], "put build/engine, build/yoga and build/third_party/quickjs first")

    def test_the_check_sees_each_way_to_write_a_path(self):
        for text in ('"/opt/homebrew/lib:$ROOT/build/engine:$ROOT/build/yoga"',
                     '(Path("/opt/homebrew/lib"), BUILD / "engine",',
                     '[f"{prefix}/lib", str(ROOT / "build/engine")]'):
            self.assertRegex(text, INSTALLED_FIRST)
        self.assertNotRegex('"$ROOT/build/engine:$ROOT/build/yoga:/opt/homebrew/lib"', INSTALLED_FIRST)


class RealCompiler(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.folder = Path(scratch.name)

    def program(self, name, text):
        path = self.folder / name
        path.write_text(text, encoding="utf-8")
        path.chmod(path.stat().st_mode | stat.S_IXUSR)
        return path

    def resolve(self, command):
        return subprocess.run([ROOT / "tools/real_compiler.sh", str(command)], check=True,
                              capture_output=True, text=True).stdout.strip()

    def wrapper(self, compiler):
        """The script Homebrew's write_env_script makes."""
        return self.program("kestrel", '#!/bin/bash\nKESTREL_LIBRARY_PATH="/installed/share" '
                            f'LIBRARY_PATH="/installed/lib:/brew/lib" exec "{compiler}"  "$@"\n')

    def test_homebrew_wrapper_gives_the_compiler_it_starts(self):
        compiler = self.program("compiler", "binary")
        self.assertEqual(self.resolve(self.wrapper(compiler)), str(compiler))

    def test_other_commands_are_unchanged(self):
        self.assertEqual(self.resolve(self.program("compiler", "binary")), str(self.folder / "compiler"))
        script = self.program("own", '#!/bin/sh\nexec "/bin/echo" "$@"\n')
        self.assertEqual(self.resolve(script), str(script))
        broken = self.wrapper(self.folder / "missing")
        self.assertEqual(self.resolve(broken), str(broken))
        self.assertEqual(self.resolve("kestrel"), "kestrel")
        self.assertEqual(self.resolve(""), "")

    def test_make_builds_with_the_compiler_behind_the_wrapper(self):
        compiler = self.program("compiler", "binary")
        plan = subprocess.run(["make", "-n", f"KESTREL_BIN={self.wrapper(compiler)}", "app"], cwd=ROOT,
                              check=True, capture_output=True, text=True).stdout
        self.assertIn(f"{compiler} build --link kui", plan)


if __name__ == "__main__":
    unittest.main()
