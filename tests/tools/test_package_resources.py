import json
from pathlib import Path
import tempfile
import unittest

from tools.package.resources import stage


class Resources(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        base = Path(temp.name)
        self.root = base / "sample project"
        self.dest = base / "bundle"
        self.manifest = base / "app.json"
        (self.root / "data").mkdir(parents=True)
        (self.root / "data/words.txt").write_text("one")
        (self.root / "private.txt").write_text("never packaged")

    def copy(self, name):
        self.manifest.write_text(json.dumps({"resources": [name]}))
        stage(self.root, self.manifest, self.dest)

    def test_only_declared_files(self):
        self.copy("data/words.txt")
        self.assertEqual((self.dest / "data/words.txt").read_text(), "one")
        self.assertFalse((self.dest / "private.txt").exists())

    def test_reject_escape_and_collision(self):
        for path in ["../app.json", str(self.manifest)]:
            with self.assertRaises(ValueError):
                self.copy(path)
        self.copy("data/words.txt")
        (self.root / "data/words.txt").write_text("different")
        with self.assertRaises(ValueError):
            self.copy("data/words.txt")
