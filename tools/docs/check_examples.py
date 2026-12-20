#!/usr/bin/env python3
"""Compile every `.kes` example under docs/site/examples, every complete program printed in a page,
and check the `## Example` blocks in the framework's documentation comments. The guides also print
fragments that do not compile alone; the script lists them, because nothing checks their calls."""
from __future__ import annotations

import os
import re
import subprocess
import tempfile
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


def check_pages(env: dict[str, str]) -> int:
    count = 0
    for page in [ROOT / "README.md", *sorted((ROOT / "docs/site").rglob("*.md"))]:
        found, fragments = programs(page)
        # The reference pages are generated from the source, so their signatures are current.
        if ROOT / "docs/site/reference" not in page.parents:
            for line in fragments:
                print(f"not compiled (fragment) {page.relative_to(ROOT)}:{line}")
        for line, source in found:
            with tempfile.TemporaryDirectory(prefix="kui-docs-page-") as temp:
                file = Path(temp) / "app.kes"
                file.write_text(source)
                subprocess.run([compiler(), "build", "--root", str(ROOT), str(file), "-o", str(Path(temp) / "app")],
                               cwd=ROOT, env=env, check=True)
            print(f"ok {page.relative_to(ROOT)}:{line}")
            count += 1
    return count


# The names that the examples in documentation comments may use without showing them.
COMMENT_PROGRAM = """import kui.ui.{Node, InputKind, column, row, box, text, button, input, scroll, image}
import kui.app.{run, Ui, ALIGN}

class Counter(public var saved : Bool = false, public var email : String = "ana@example.com") {}

function view(s : Counter, mut ui : Ui[Counter]) : Node or Error {
    let messages := ["One", "Two"]
    %s
}

%s
"""


def check_comments(env: dict[str, str]) -> int:
    count = 0
    for module in (ROOT / "kui/ui.kes", ROOT / "kui/app.kes"):
        text = module.read_text()
        for block in re.finditer(r"^/// ## Example\n/// ```kestrel\n(.*?)^/// ```", text, re.S | re.M):
            lines = [line[4:] for line in block.group(1).splitlines()]
            source = "\n".join(lines)
            if source.startswith("run("):
                program = COMMENT_PROGRAM % ("text(messages.at(0))", source)
            else:
                program = COMMENT_PROGRAM % ("\n    ".join(lines), 'run("Example", 320, 180, Counter(), view)?')
            with tempfile.TemporaryDirectory(prefix="kui-docs-comment-") as temp:
                file = Path(temp) / "app.kes"
                file.write_text(program)
                subprocess.run([compiler(), "check", "--root", str(ROOT), str(file)], cwd=ROOT, env=env, check=True)
            print(f"ok {module.relative_to(ROOT)}:{text.count(chr(10), 0, block.start()) + 1}")
            count += 1
    return count


def main() -> int:
    env = environment()
    examples = sorted((ROOT / "docs/site/examples").rglob("*.kes"))
    for source in examples:
        with tempfile.TemporaryDirectory(prefix="kui-docs-example-") as temp:
            output = Path(temp) / "example"
            subprocess.run([compiler(), "build", "--root", str(ROOT), str(source), "-o", str(output)],
                           cwd=ROOT, env=env, check=True)
        print("ok " + str(source.relative_to(ROOT)))
    print(f"compiled {len(examples)} docs examples and {check_pages(env)} programs from pages, "
          f"checked {check_comments(env)} examples from comments")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
