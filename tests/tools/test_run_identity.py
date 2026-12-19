import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "run_identity.py"


class RunIdentityTests(unittest.TestCase):
    def test_records_dirty_hash_and_metadata(self):
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            subprocess.run(["git", "init", "-q"], cwd=repo, check=True)
            subprocess.run(["git", "config", "user.email", "test@example.com"], cwd=repo, check=True)
            subprocess.run(["git", "config", "user.name", "Test"], cwd=repo, check=True)
            (repo / "tracked.txt").write_text("one\n")
            subprocess.run(["git", "add", "tracked.txt"], cwd=repo, check=True)
            subprocess.run(["git", "commit", "-q", "-m", "init"], cwd=repo, check=True)
            (repo / "tracked.txt").write_text("two\n")
            out = repo / "identity.json"
            subprocess.run([sys.executable, str(TOOL), "--repo", str(repo),
                            "--out", str(out), "--label", "test"], check=True)
            record = json.loads(out.read_text())
            self.assertEqual(record["schema"], 1)
            self.assertTrue(record["git"]["dirty"])
            dirty = record["git"]["dirty_files"]
            self.assertEqual(dirty[0]["path"], "tracked.txt")
            self.assertEqual(len(dirty[0]["sha256"]), 64)
            self.assertEqual(record["git"]["dirty_sha256"], record["git"]["dirty_sha256"])
            for key in ("os", "compiler", "backend", "scale", "color_pipeline", "seed"):
                self.assertIn(key, record)

    def test_clean_tree_has_no_dirty_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            subprocess.run(["git", "init", "-q"], cwd=repo, check=True)
            subprocess.run(["git", "config", "user.email", "test@example.com"], cwd=repo, check=True)
            subprocess.run(["git", "config", "user.name", "Test"], cwd=repo, check=True)
            (repo / "a").write_text("a\n")
            subprocess.run(["git", "add", "a"], cwd=repo, check=True)
            subprocess.run(["git", "commit", "-q", "-m", "init"], cwd=repo, check=True)
            out = repo / "identity.json"
            subprocess.run([sys.executable, str(TOOL), "--repo", str(repo),
                            "--out", str(out)], check=True)
            record = json.loads(out.read_text())
            self.assertFalse(record["git"]["dirty"])
            self.assertEqual(record["git"]["dirty_files"], [])


if __name__ == "__main__":
    unittest.main()
