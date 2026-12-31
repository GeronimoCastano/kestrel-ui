import json
import os
from pathlib import Path
import subprocess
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

class ProjectAssets(unittest.TestCase):
    def test_pictures_of_a_project_and_its_modules(self):
        """An app outside the framework's checkout names its own files under assets/."""
        with tempfile.TemporaryDirectory() as temp:
            root, dest = Path(temp) / "my app", Path(temp) / "bundle"
            (root / "assets/icons").mkdir(parents=True)
            (root / "views").mkdir()
            for name in ["cover.png", "unused.png", "icons/one.svg"]:
                (root / "assets" / name).write_text(name)
            (root / "main.kes").write_text('import views.home\nlet cover := "assets/cover.png"\n')
            (root / "views/home.kes").write_text('let icon := f"assets/icons/{name}.svg"\n')
            dest.mkdir()
            script = Path(__file__).resolve().parents[2] / "tools/package/copy_assets.sh"
            environment = {**os.environ, "KUI_PROJECT": str(root)}
            environment.pop("APP_NAME", None)
            subprocess.run([script, root / "main.kes", dest], env=environment, check=True)
            self.assertEqual((dest / "assets/cover.png").read_text(), "cover.png")
            self.assertEqual((dest / "assets/icons/one.svg").read_text(), "icons/one.svg")
            self.assertFalse((dest / "assets/unused.png").exists())
            self.assertTrue((dest / "assets/fonts/InterVariable.ttf").is_file())
