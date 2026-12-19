#!/usr/bin/env python3
"""Compile every `.kes` example under docs/site/examples, and every complete program printed in a page."""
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


def programs(page: Path) -> list[tuple[int, str]]:
    """The fenced Kestrel blocks that a reader can paste and build: they import KUI and call `run`."""
    text = page.read_text()
    found = []
    for block in re.finditer(r"^```kestrel[^\n]*\n(.*?)^```", text, re.S | re.M):
        source = block.group(1)
        if re.search(r"^import kui", source, re.M) and re.search(r"^run\(", source, re.M):
            found.append((text.count("\n", 0, block.start()) + 1, source))
    return found


def check_pages(env: dict[str, str]) -> int:
    count = 0
    for page in [ROOT / "README.md", *sorted((ROOT / "docs/site").rglob("*.md"))]:
        for line, source in programs(page):
            with tempfile.TemporaryDirectory(prefix="kui-docs-page-") as temp:
                file = Path(temp) / "app.kes"
                file.write_text(source)
                subprocess.run([compiler(), "build", "--root", str(ROOT), str(file), "-o", str(Path(temp) / "app")],
                               cwd=ROOT, env=env, check=True)
            print(f"ok {page.relative_to(ROOT)}:{line}")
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
    print(f"compiled {len(examples)} docs examples and {check_pages(env)} programs from pages")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
