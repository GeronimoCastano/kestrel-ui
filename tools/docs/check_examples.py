#!/usr/bin/env python3
"""Compile every `.kes` example under docs/site/examples, every complete program printed in a page,
and check the `## Example` blocks in the framework's documentation comments. The guides also print
fragments that do not compile alone; the script lists them, because nothing checks their calls."""
from __future__ import annotations

import os
import re
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def compiler() -> str:
    return os.environ.get("KESTREL_BIN", str(ROOT.parent / "kestrel/target/release/kestrel"))


def environment() -> dict[str, str]:
    env = os.environ.copy()
    # The build folder comes first, so an installed Kestrel UI never stands in for this checkout.
    libs = [ROOT / "build/engine", ROOT / "build/yoga", ROOT / "build/third_party/quickjs", Path("/opt/homebrew/lib")]
    existing = env.get("LIBRARY_PATH", "")
    env["LIBRARY_PATH"] = os.pathsep.join(str(p) for p in libs if p.exists()) + (os.pathsep + existing if existing else "")
    return env


def programs(page: Path) -> tuple[list[tuple[int, str]], list[int]]:
    """The fenced Kestrel blocks that a reader can paste and build: they import KUI and call `run`.
    The second list holds the lines of the other blocks."""
    text = page.read_text()
    found, fragments = [], []
    for block in re.finditer(r"^```kestrel[^\n]*\n(.*?)^```", text, re.S | re.M):
        source = block.group(1)
        line = text.count("\n", 0, block.start()) + 1
        if re.search(r"^import kui", source, re.M) and re.search(r"^run\(", source, re.M):
            found.append((line, source))
        elif "--8<--" not in source:  # An included file is compiled from docs/site/examples.
            fragments.append(line)
    return found, fragments


def compile_one(env: dict[str, str], command: str, name: str, program: Path | str) -> str:
    """Builds or checks a file, or the text of one. Returns its name; the compiler's message goes with a failure."""
    with tempfile.TemporaryDirectory(prefix="kui-docs-") as temp:
        source = Path(temp) / "app.kes"
        if isinstance(program, Path):
            source = program
        else:
            source.write_text(program)
        output = ["-o", str(Path(temp) / "app")] if command == "build" else []
        done = subprocess.run([compiler(), command, "--root", str(ROOT), str(source), *output],
                              cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if done.returncode != 0:
        raise SystemExit(f"{name} does not compile:\n{done.stdout}")
    return name


def compile_all(env: dict[str, str], command: str, work: list[tuple[str, Path | str]]) -> int:
    # Clang needs about a gigabyte for one of these, so not every core gets one.
    with ThreadPoolExecutor(max(1, min(6, (os.cpu_count() or 2) // 2))) as pool:
        jobs = [pool.submit(compile_one, env, command, name, program) for name, program in work]
        try:
            for job in jobs:
                print("ok " + job.result(), flush=True)
        except SystemExit:
            pool.shutdown(cancel_futures=True)
            raise
    return len(work)


def check_pages(env: dict[str, str]) -> int:
    work = []
    for page in [ROOT / "README.md", *sorted((ROOT / "docs/site").rglob("*.md"))]:
        # MkDocs prints a block with a second word, such as "kestrel ignore", as text and hides the code after it.
        if (odd := re.search(r"^```kestrel +\w+$", page.read_text(), re.M)) is not None:
            raise SystemExit(f"{page.relative_to(ROOT)}: write ```kestrel without {odd.group().split()[-1]!r}")
        found, fragments = programs(page)
        # The reference pages are generated from the source, so their signatures are current.
        if ROOT / "docs/site/reference" not in page.parents:
            for line in fragments:
                print(f"not compiled (fragment) {page.relative_to(ROOT)}:{line}")
        work += [(f"{page.relative_to(ROOT)}:{line}", source) for line, source in found]
    return compile_all(env, "build", work)


# The names that the examples in documentation comments may use without showing them.
COMMENT_PROGRAM = """import kui.ui.{Node, InputKind, column, row, box, text, button, input, scroll, image, spring}
import kui.app.{run, Ui, ALIGN}

class Counter(public var saved : Bool = false, public var email : String = "ana@example.com") {}

function view(s : Counter, mut ui : Ui[Counter]) : Node or Error {
    %s
}

%s
"""


def check_comments(env: dict[str, str]) -> int:
    work = []
    for module in (ROOT / "kui/ui.kes", ROOT / "kui/app.kes"):
        text = module.read_text()
        for block in re.finditer(r"^/// ## Example\n/// ```kestrel(?: ignore)?\n(.*?)^/// ```", text, re.S | re.M):
            lines = [line[4:] for line in block.group(1).splitlines()]
            source = "\n".join(lines)
            if source.startswith("run("):
                program = COMMENT_PROGRAM % ("text(\"One\")", source)
            else:
                program = COMMENT_PROGRAM % ("\n    ".join(lines), 'run("Example", 320, 180, Counter(), view)?')
            work.append((f"{module.relative_to(ROOT)}:{text.count(chr(10), 0, block.start()) + 1}", program))
    return compile_all(env, "check", work)


def main() -> int:
    env = environment()
    examples = [(str(source.relative_to(ROOT)), source) for source in sorted((ROOT / "docs/site/examples").rglob("*.kes"))]
    print(f"compiled {compile_all(env, 'build', examples)} docs examples and {check_pages(env)} programs from pages, "
          f"checked {check_comments(env)} examples from comments")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
