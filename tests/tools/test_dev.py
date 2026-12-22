"""Tests for tools/dev.py, the save-to-reload supervisor, with no compiler and no window.

A fake compiler writes a small Python script as the app. The script logs each start and stop, writes
its state file on stop the way a hot build does, and prints the first-frame marker. The tests check
how the supervisor reacts to saves, failed builds, module changes and shutdown.
"""
import importlib.util
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("dev", ROOT / "tools" / "dev.py")
dev = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(dev)

# The fake compiler: `build --hot ... -o OUT SRC`. A source with BROKEN in any .kes file under the
# root fails. Otherwise it writes the app template with the GENERATION value of the source.
FAKE_COMPILER = r'''#!PYTHON
import os
import re
import sys
from pathlib import Path

args = sys.argv[1:]
if args[:1] != ["build"] or "--hot" not in args:
    sys.exit("fake kestrel: expected build --hot")
output = Path(args[args.index("-o") + 1])
source = Path(args[-1])
root = Path(args[args.index("--root") + 1])
with open(os.environ["FAKE_BUILD_LOG"], "a", encoding="utf-8") as log:
    log.write(source.name + "\n")
text = "".join(path.read_text(encoding="utf-8") for path in sorted(root.rglob("*.kes")))
if "BROKEN" in text:
    print(source.name + ":1:1: error[E_FAKE]: broken on purpose", file=sys.stderr)
    sys.exit(1)
generation = re.search(r"GENERATION = (\d+)", source.read_text(encoding="utf-8")).group(1)
template = Path(os.environ["FAKE_APP_TEMPLATE"]).read_text(encoding="utf-8")
output.write_text(template.replace("GENERATION_VALUE", generation), encoding="utf-8")
output.chmod(0o755)
print("Built " + str(output))
'''

APP_TEMPLATE = r'''#!PYTHON
import os
import signal
import sys
import time

GENERATION = GENERATION_VALUE
LOG = os.environ["FAKE_RUN_LOG"]
STATE = os.environ.get("KESTREL_HOT_STATE")
WINDOW = os.environ.get("KESTREL_HOT_WINDOW")


def note(text):
    with open(LOG, "a", encoding="utf-8") as log:
        log.write(text + "\n")


def stop(number, _frame):
    if STATE:
        with open(STATE, "w", encoding="utf-8") as state:
            state.write(f"generation {GENERATION}\n")
    note(f"stop {GENERATION} {os.getpid()}")
    sys.exit(0)


signal.signal(signal.SIGTERM, stop)
signal.signal(signal.SIGINT, stop)
mode = oct(os.stat(STATE).st_mode & 0o777) if STATE else "none"
note(f"start {GENERATION} {os.getpid()} {STATE} mode {mode} window {bool(WINDOW)}")
if WINDOW:
    print("kestrel hot: first frame", file=sys.stderr, flush=True)
exit_after = os.environ.get("FAKE_EXIT_AFTER")
deadline = time.monotonic() + float(exit_after) if exit_after else None
while True:
    if deadline is not None and time.monotonic() >= deadline:
        note(f"closed {GENERATION} {os.getpid()}")
        sys.exit(0)
    time.sleep(0.02)
'''


def alive(pid):
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    return True


class Project:
    """A temporary project with a fake compiler, a fake build folder and one supervisor process."""

    def __init__(self):
        self.dir = Path(tempfile.mkdtemp(prefix="dev-test-"))
        self.root = self.dir / "project"
        (self.root / "helpers").mkdir(parents=True)
        self.app = self.root / "app.kes"
        self.build_dir = self.dir / "build"
        (self.build_dir / "engine").mkdir(parents=True)
        self.compiler = self.dir / "fake-kestrel"
        self.template = self.dir / "app-template.py"
        self.build_log = self.dir / "builds.log"
        self.run_log = self.dir / "runs.log"
        self.template.write_text(APP_TEMPLATE.replace("#!PYTHON", "#!" + sys.executable))
        self.compiler.write_text(FAKE_COMPILER.replace("#!PYTHON", "#!" + sys.executable))
        self.compiler.chmod(0o755)
        self.proc = None
        self.lines = []

    def write(self, path, text):
        path.write_text(text, encoding="utf-8")

    def app_text(self, generation, extra=""):
        return f"import helpers.util\n// GENERATION = {generation}\n{extra}"

    def start(self, fake_exit_after=None):
        env = dict(os.environ, FAKE_BUILD_LOG=str(self.build_log), FAKE_RUN_LOG=str(self.run_log),
                   FAKE_APP_TEMPLATE=str(self.template))
        env.pop("FAKE_EXIT_AFTER", None)
        if fake_exit_after is not None:
            env["FAKE_EXIT_AFTER"] = str(fake_exit_after)
        command = [sys.executable, str(ROOT / "tools" / "dev.py"), "--compiler", str(self.compiler),
                   "--build-dir", str(self.build_dir), "--root", str(self.root), str(self.app)]
        self.proc = subprocess.Popen(command, env=env, stdout=subprocess.DEVNULL,
                                     stderr=subprocess.PIPE, text=True, bufsize=1,
                                     start_new_session=True)
        self.reader = threading.Thread(target=self._collect, daemon=True)
        self.reader.start()

    def _collect(self):
        for line in self.proc.stderr:
            self.lines.append(line.rstrip("\n"))
        self.proc.stderr.close()

    def wait_for(self, pattern, count=1, timeout=30.0):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if sum(1 for line in self.lines if re.search(pattern, line)) >= count:
                return
            if self.proc.poll() is not None:
                break
            time.sleep(0.02)
        raise AssertionError(f"no {count} line(s) matching {pattern!r}; supervisor said:\n"
                             + "\n".join(self.lines))

    def wait_exit(self, timeout=30.0):
        code = self.proc.wait(timeout=timeout)
        self.reader.join(timeout=5)
        return code

    def runs(self):
        return self.run_log.read_text(encoding="utf-8").splitlines() if self.run_log.exists() else []

    def builds(self):
        return self.build_log.read_text(encoding="utf-8").splitlines() if self.build_log.exists() else []

    def stop_supervisor(self):
        if self.proc is not None and self.proc.poll() is None:
            self.proc.send_signal(signal.SIGINT)
            code = self.proc.wait(timeout=30)
            self.reader.join(timeout=5)
            return code
        return self.proc.returncode if self.proc is not None else None

    def close(self):
        if self.proc is not None and self.proc.poll() is None:
            try:
                os.killpg(self.proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            self.proc.wait()
        shutil.rmtree(self.dir, ignore_errors=True)


class DevTests(unittest.TestCase):
    def setUp(self):
        self.project = Project()
        self.addCleanup(self.project.close)
        self.project.write(self.project.root / "helpers" / "util.kes", "// helper v1\n")
        self.project.write(self.project.app, self.project.app_text(1))

    def test_build_command_asks_for_a_hot_build_with_the_app_links(self):
        command = dev.build_command("kestrel", ROOT, Path("app.kes"), Path("out"))
        self.assertIn("--hot", command)
        self.assertEqual(command[command.index("-o") + 1], "out")
        links = [command[i + 1] for i, flag in enumerate(command) if flag == "--link"]
        for name in ("kui", "kui_quickjs", "SDL3", "curl"):
            self.assertIn(name, links)
        self.assertIn("c++" if sys.platform == "darwin" else "stdc++", links)

    def test_local_modules_follow_imports_and_skip_the_standard_library(self):
        root = self.project.dir / "modules"
        (root / "kui").mkdir(parents=True)
        (root / "helpers").mkdir()
        self.project.write(root / "app.kes", "import kui.app.{run}\nimport helpers.util\n"
                           "import std.fs\n")
        self.project.write(root / "kui" / "app.kes", "import kui.ui.{Node}\n")
        self.project.write(root / "kui" / "ui.kes", "// no imports\n")
        self.project.write(root / "helpers" / "util.kes", "import helpers.missing\n")
        found = {path.relative_to(root.resolve()).as_posix()
                 for path in dev.local_modules(root.resolve(), root / "app.kes")}
        self.assertEqual(found, {"app.kes", "kui/app.kes", "kui/ui.kes", "helpers/util.kes"})

    def test_signature_sees_saves_and_removals(self):
        path = self.project.dir / "watched.kes"
        self.project.write(path, "a\n")
        before = dev.signature([path])
        self.project.write(path, "a longer line\n")
        self.assertNotEqual(dev.signature([path]), before)
        path.unlink()
        self.assertNotIn(path, dev.signature([path]))

    def test_a_good_save_replaces_the_window_and_a_failed_build_keeps_it(self):
        self.project.start()
        self.project.wait_for(r"^dev: first frame [0-9.]+ s after start", 1)
        runs = self.project.runs()
        self.assertRegex(runs[0], r"^start 1 \d+ .* mode 0o600 window True$")

        self.project.write(self.project.app, self.project.app_text(2))
        self.project.wait_for(r"save to first frame", 1)
        runs = self.project.runs()
        self.assertTrue(runs.index(next(r for r in runs if r.startswith("stop 1"))) <
                        runs.index(next(r for r in runs if r.startswith("start 2"))))

        self.project.write(self.project.app, self.project.app_text(2, "BROKEN\n"))
        self.project.wait_for(r"build failed; the window keeps running", 1)
        self.assertFalse(any(r.startswith("stop 2") for r in self.project.runs()))
        self.assertEqual(sum(r.startswith("start ") for r in self.project.runs()), 2)

        self.project.write(self.project.app, self.project.app_text(3))
        self.project.wait_for(r"save to first frame", 2)
        self.assertTrue(any(r.startswith("stop 2") for r in self.project.runs()))
        self.assertTrue(any(r.startswith("start 3") for r in self.project.runs()))
        state = Path(self.project.runs()[0].split()[3])
        self.assertEqual(state.read_text(encoding="utf-8"), "generation 2\n")

        self.assertEqual(self.project.stop_supervisor(), 0)
        self.assertIn("dev: stopped: SIGINT", self.project.lines)
        last_pid = int(next(r for r in reversed(self.project.runs()) if r.startswith("start 3")).split()[2])
        self.assertFalse(alive(last_pid))
        self.assertFalse(state.parent.exists(), "the private snapshot folder was not removed")

    def test_a_first_build_that_fails_waits_for_a_fix(self):
        self.project.write(self.project.app, self.project.app_text(1, "BROKEN\n"))
        self.project.start()
        self.project.wait_for(r"no window is running", 1)
        self.project.write(self.project.app, self.project.app_text(1))
        self.project.wait_for(r"save to first frame", 1)
        self.assertEqual(self.project.stop_supervisor(), 0)

    def test_a_changed_imported_module_rebuilds(self):
        self.project.start()
        self.project.wait_for(r"^dev: first frame", 1)
        self.project.write(self.project.root / "helpers" / "util.kes", "// helper v2\n")
        self.project.wait_for(r"save to first frame", 1)
        self.assertEqual(self.project.builds(), ["app.kes", "app.kes"])
        self.assertEqual(self.project.stop_supervisor(), 0)

    def test_a_burst_of_saves_builds_once(self):
        self.project.start()
        self.project.wait_for(r"^dev: first frame", 1)
        for generation in (2, 3, 4):
            self.project.write(self.project.app, self.project.app_text(generation))
        self.project.wait_for(r"save to first frame", 1)
        time.sleep(0.5)
        self.assertEqual(self.project.builds(), ["app.kes", "app.kes"])
        self.assertEqual(self.project.stop_supervisor(), 0)

    def test_closing_the_window_ends_the_supervisor(self):
        self.project.start(fake_exit_after=0.5)
        self.assertEqual(self.project.wait_exit(), 0)
        self.assertIn("dev: stopped: the window closed", self.project.lines)


if __name__ == "__main__":
    unittest.main()
