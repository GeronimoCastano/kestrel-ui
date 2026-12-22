"""Rebuild a Kestrel UI app on each save and keep its state and its window.

`make dev APP=path/to/app.kes` runs this file. It watches the app and the local .kes modules it
imports. After a save it builds the app with `kestrel build --hot`. Only a build that succeeds
replaces the window: the running process is asked to stop with SIGTERM, it writes its state and
the window's place into a private snapshot folder, and the new process starts from them. A failed
build prints the compiler's error and the running window stays up.

This is for development. A plain `kestrel build` or `run` never passes --hot, and the engine reads
the snapshot variables only when they are set. Tested on macOS; Linux and Windows are not finished.
"""
import argparse
import collections
import os
from pathlib import Path
import platform
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
DEBOUNCE_SECONDS = 0.15
POLL_SECONDS = 0.05
STOP_SECONDS = 10.0
FIRST_FRAME = "kestrel hot: first frame"
STATE_VARIABLE = "KESTREL_HOT_STATE"
WINDOW_VARIABLE = "KESTREL_HOT_WINDOW"
IMPORT = re.compile(r"^\s*import\s+([A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*)")
Timing = collections.namedtuple("Timing", "run save_ns build_seconds stop_seconds")


def log(message):
    print(f"dev: {message}", file=sys.stderr, flush=True)


def link_flags():
    """The --link flags the Makefile gives each app (KUI_LINKS)."""
    runtime = "c++" if platform.system() == "Darwin" else "stdc++"
    names = ["kui", "yogacore", "kui_quickjs", runtime, "SDL3", "freetype", "harfbuzz",
             "unibreak", "fribidi", "sqlite3", "curl"]
    return [flag for name in names for flag in ("--link", name)]


def brew_prefix():
    """Homebrew's prefix, found the way the Makefile finds it (BREW_PREFIX)."""
    try:
        result = subprocess.run(["brew", "--prefix"], capture_output=True, text=True, check=True)
        return result.stdout.strip() or "/usr/local"
    except (OSError, subprocess.CalledProcessError):
        return "/usr/local"


def library_path(build_dir):
    """LIBRARY_PATH for a build: the same value the Makefile sets (LIB_PATH)."""
    folders = [build_dir / "engine", build_dir / "yoga", build_dir / "third_party" / "quickjs",
               Path(brew_prefix()) / "lib"]
    return os.pathsep.join(str(folder) for folder in folders)


def build_command(compiler, root, app, output):
    """The argument list for one hot build: the Makefile's app build with --hot."""
    return [compiler, "build", "--hot", *link_flags(), "--root", str(root), "-o", str(output),
            str(app)]


def find_compiler(requested):
    """The kestrel binary to build with. As with the Makefile's KESTREL_BIN, a Homebrew script is
    replaced by the binary it runs (tools/real_compiler.sh), so LIBRARY_PATH takes effect."""
    if requested:
        candidates = [requested]
    else:
        candidates = [os.environ.get("KESTREL_BIN", ""),
                      str(ROOT / ".." / "kestrel" / "target" / "release" / "kestrel"),
                      shutil.which("kestrel") or ""]
    for candidate in candidates:
        if candidate and (Path(candidate).is_file() or shutil.which(candidate)):
            resolved = subprocess.run([str(ROOT / "tools" / "real_compiler.sh"), candidate],
                                      capture_output=True, text=True, check=True).stdout.strip()
            return resolved or candidate
    raise SystemExit("dev: no kestrel compiler found; set KESTREL_BIN or pass --compiler")


def local_modules(root, app):
    """The app and each local module it imports, directly or through another. An import with no
    file under the root (the standard library, the engine) is skipped."""
    entry = app.resolve()
    found = {entry}
    seen = set()
    pending = [entry]
    while pending:
        path = pending.pop()
        if path in seen or not path.is_file():
            continue
        seen.add(path)
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            match = IMPORT.match(line)
            if match is None:
                continue
            module = root.joinpath(*match.group(1).split(".")).with_suffix(".kes")
            if module.is_file():
                module = module.resolve()
                found.add(module)
                pending.append(module)
    return sorted(found)


def signature(paths):
    """Each watched file's modification time and size. A file that is missing has no entry."""
    result = {}
    for path in paths:
        try:
            info = path.stat()
        except OSError:
            continue
        result[path] = (info.st_mtime_ns, info.st_size)
    return result


def stop_group(process):
    """Stop a build and the compiler processes it started. A build runs in its own session."""
    if process.poll() is not None:
        return
    signal_group(process, signal.SIGTERM)
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        signal_group(process, signal.SIGKILL)
        process.wait()


def signal_group(process, sent):
    try:
        if os.name == "posix":
            os.killpg(process.pid, sent)
        else:
            process.kill()
    except (ProcessLookupError, OSError):
        pass


class Build:
    """One running compile. Its output goes to a log file, so a long compiler message cannot fill
    a pipe and stall it."""

    def __init__(self, process, log_path, save_ns):
        self.process = process
        self.log_path = log_path
        self.save_ns = save_ns
        self.started = time.monotonic()


class Run:
    """One running window. A thread reads its stderr, drops the first-frame marker, and passes the
    rest through."""

    def __init__(self, process):
        self.process = process
        self.started_ns = time.time_ns()
        self.first_frame_ns = None
        self.reader = threading.Thread(target=self._read_stderr, daemon=True)
        self.reader.start()

    def _read_stderr(self):
        for line in self.process.stderr:
            if line.rstrip("\r\n") == FIRST_FRAME:
                self.first_frame_ns = time.time_ns()
            else:
                sys.stderr.write(line)
                sys.stderr.flush()
        self.process.stderr.close()


class Session:
    """The window and the build for one app, and the rules that connect them."""

    def __init__(self, app, root, compiler, build_dir, work):
        self.app = app
        self.root = root
        self.compiler = compiler
        self.build_dir = build_dir
        self.work = work
        self.output = build_dir / "dev" / app.stem
        self.next_output = self.output.with_name(self.output.name + ".next")
        self.output.parent.mkdir(parents=True, exist_ok=True)
        self.compile_environment = dict(os.environ, LIBRARY_PATH=library_path(build_dir))
        self.run = None
        self.build = None
        self.timing = None
        self.stop_reason = None
        self.pending = True          # a build is wanted
        self.pending_at = 0.0        # when the newest change was seen
        self.pending_save_ns = None  # the newest saved file's time, when a save asked for it
        self.deps = local_modules(root, app)
        self.seen = signature(self.deps)

    def watch(self):
        """Note the changes since the last look. A change restarts the debounce timer."""
        current = signature(self.deps)
        if current == self.seen:
            return
        changed = [path for path in set(current) | set(self.seen)
                   if current.get(path) != self.seen.get(path)]
        newest = max((current[path][0] for path in changed if path in current), default=None)
        self.deps = local_modules(self.root, self.app)
        self.seen = signature(self.deps)
        self.pending = True
        self.pending_at = time.monotonic()
        if newest is not None:
            self.pending_save_ns = (newest if self.pending_save_ns is None
                                    else max(self.pending_save_ns, newest))

    def start_build(self):
        log_path = self.work / "build.log"
        extra = {"start_new_session": True} if os.name == "posix" else {}
        with open(log_path, "w", encoding="utf-8") as log_file:
            process = subprocess.Popen(
                build_command(self.compiler, self.root, self.app, self.next_output),
                env=self.compile_environment, stdout=log_file, stderr=subprocess.STDOUT, **extra)
        self.build = Build(process, log_path, self.pending_save_ns)
        self.pending = False
        self.pending_save_ns = None
        log(f"building {self.app.name}")

    def finish_build(self):
        build = self.build
        self.build = None
        seconds = time.monotonic() - build.started
        if build.process.returncode != 0:
            self.next_output.unlink(missing_ok=True)
            text = build.log_path.read_text(encoding="utf-8", errors="replace")
            sys.stderr.write(text)
            if "Unknown option" in text and "--hot" in text:
                log("this kestrel has no --hot flag; use a build of the hot-reload compiler")
            kept = "the window keeps running" if self.run is not None else "no window is running"
            log(f"build failed; {kept}. Fix the error and save again.")
            return
        os.replace(self.next_output, self.output)
        stop_seconds = self.stop_run()
        if self.stop_reason is not None:
            return
        self.start_run()
        log(f"built in {seconds:.2f} s")
        self.timing = Timing(self.run, build.save_ns, seconds, stop_seconds)

    def start_run(self):
        environment = dict(os.environ)
        environment[STATE_VARIABLE] = str(self.work / "state.json")
        environment[WINDOW_VARIABLE] = str(self.work / "window.json")
        process = subprocess.Popen([str(self.output)], env=environment, stderr=subprocess.PIPE,
                                   text=True, bufsize=1)
        self.run = Run(process)

    def stop_run(self):
        """Ask the window to stop, and wait until it has written its state. Returns the seconds."""
        run = self.run
        self.run = None
        self.timing = None
        if run is None:
            return 0.0
        started = time.monotonic()
        if run.process.poll() is None:
            run.process.send_signal(signal.SIGTERM)
            try:
                run.process.wait(timeout=STOP_SECONDS)
            except subprocess.TimeoutExpired:
                log(f"the window did not stop within {STOP_SECONDS:.0f} s; killing it")
                run.process.kill()
                run.process.wait()
        run.reader.join(timeout=2)
        return time.monotonic() - started

    def step(self):
        if self.build is not None and self.build.process.poll() is not None:
            self.finish_build()
        if self.run is not None and self.run.process.poll() is not None:
            status = self.run.process.wait()
            self.run.reader.join(timeout=2)
            self.run = None
            self.timing = None
            if status == 0:
                self.stop_reason = "the window closed"
            else:
                log(f"the app exited with status {status}; save to start it again")
        self.watch()
        if (self.build is None and self.pending
                and time.monotonic() - self.pending_at >= DEBOUNCE_SECONDS):
            self.start_build()
        if self.timing is not None and self.timing.run.first_frame_ns is not None:
            self.report(self.timing)
            self.timing = None

    def report(self, timing):
        frame = (timing.run.first_frame_ns - timing.run.started_ns) / 1e9
        if timing.save_ns is None:
            log(f"first frame {frame:.2f} s after start (build {timing.build_seconds:.2f} s)")
            return
        save = (timing.run.first_frame_ns - timing.save_ns) / 1e9
        log(f"save to first frame {save:.2f} s (build {timing.build_seconds:.2f} s, "
            f"stop {timing.stop_seconds:.2f} s, start to first frame {frame:.2f} s)")

    def run_until_stopped(self):
        while self.stop_reason is None:
            self.step()
            time.sleep(POLL_SECONDS)

    def shutdown(self):
        if self.build is not None:
            stop_group(self.build.process)
            self.build = None
        self.next_output.unlink(missing_ok=True)
        self.stop_run()


def record_signal(session):
    def handler(number, _frame):
        session.stop_reason = signal.Signals(number).name
    return handler


def parse_args(argv):
    parser = argparse.ArgumentParser(
        description="Rebuild a Kestrel UI app on each save and keep its state and window.")
    parser.add_argument("app", help="the app's entry .kes file")
    parser.add_argument("--root", help="the folder that local imports resolve from "
                        "(default: the repository root)")
    parser.add_argument("--compiler", help="the kestrel binary (default: $KESTREL_BIN, then "
                        "../kestrel's release build, then kestrel on PATH)")
    parser.add_argument("--build-dir", default=str(ROOT / "build"),
                        help="the engine build folder made by make engine (default: build)")
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(sys.argv[1:] if argv is None else argv)
    if platform.system() != "Darwin":
        log("only macOS is tested; on this platform the state or the window place may not carry over")
    app = Path(args.app).resolve()
    if app.suffix != ".kes" or not app.is_file():
        raise SystemExit(f"dev: {args.app} is not a .kes file")
    build_dir = Path(args.build_dir).resolve()
    if not (build_dir / "engine").is_dir():
        raise SystemExit("dev: the engine is not built; run `make engine` first")
    root = Path(args.root).resolve() if args.root else ROOT
    compiler = find_compiler(args.compiler)
    work = Path(tempfile.mkdtemp(prefix="kestrel-hot-"))
    session = None
    try:
        for name in ("state.json", "window.json"):
            os.close(os.open(work / name, os.O_CREAT | os.O_WRONLY, 0o600))
        session = Session(app, root, compiler, build_dir, work)
        for number in (signal.SIGINT, signal.SIGTERM):
            signal.signal(number, record_signal(session))
        log(f"watching {app.name}; save to rebuild, Ctrl-C to stop")
        session.run_until_stopped()
        log(f"stopped: {session.stop_reason}")
    finally:
        if session is not None:
            session.shutdown()
        shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
