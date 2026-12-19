"""The trace runner samples every run on a fixed frame clock."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import trace_runner  # noqa: E402


class FixedFrameClock(unittest.TestCase):
    def test_each_run_sets_the_frame_step_and_records_it(self):
        seen = {}

        def fake_run(command, env=None):
            seen.update(env or {})
            return subprocess.CompletedProcess(command, 1, stdout="")

        spec = {"name": "clock", "frames": 6, "snapshot": False,
                "script": [], "assertions": []}
        with tempfile.TemporaryDirectory() as temp, \
                mock.patch.object(trace_runner, "run", fake_run):
            record = trace_runner.evaluate_run(
                Path("app"), spec, "clock", Path(temp), Path(temp))
        self.assertEqual(seen["KUI_FRAME_MS"], str(trace_runner.FRAME_MS))
        self.assertEqual(seen["KUI_FRAMES"], "6")
        self.assertEqual(record["input"]["frame_ms"], trace_runner.FRAME_MS)


if __name__ == "__main__":
    unittest.main()
