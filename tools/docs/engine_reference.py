#!/usr/bin/env python3
"""Keep the engine's reference pages complete.

Writes docs/site/reference/c-functions.md from the public C headers. With --check it writes
nothing and exits 1 when that page is out of date, or when a KUI_* variable, make target, CMake
option or packaging variable in the source has no entry in its reference page, or when a page
still names one that is gone.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REFERENCE = ROOT / "docs" / "site" / "reference"
HEADERS = ("kui.h", "kui_worker.h", "kui_dom.h", "kui_js.h")
GROUPS = {
    "app": "App and window", "node": "Nodes", "event": "Events", "native": "Native controls",
    "db": "Database", "dom": "DOM and CSSOM", "js": "QuickJS host", "worker": "Workers",
    "audio": "Audio", "http": "HTTP", "clipboard": "Clipboard", "text": "Text", "image": "Images",
}
OTHER = "Other functions"
TOKEN = re.compile(r"/\*.*?\*/|//[^\n]*|\n[ \t]*\n|^[ \t]*#(?:[^\n\\]|\\.|\\\n)*|[^;{}/#]+|.", re.S | re.M)
FUNCTION = re.compile(r"\b(kui_\w+)\s*\(")


def comment_text(token: str) -> str:
    lines = [re.sub(r"^\s*\*? ?", "", line) for line in token[2:-2].splitlines()]
    return " ".join(line.strip() for line in lines if line.strip())


def functions(source: str) -> list[tuple[str, str, str]]:
    """(name, signature, comment) of each function; a comment belongs to the declaration under it."""
    found: list[tuple[str, str, str]] = []
    comment, statement, depth = "", "", 0
    for match in TOKEN.finditer(source):
        token = match[0]
        if token.startswith("/*"):
            if not statement.strip():
                comment = comment_text(token)
        elif token.startswith("//") or token.lstrip().startswith("#") or not token.strip():
            if not statement.strip() and (token.startswith("\n") or token.lstrip().startswith("#")):
                comment = ""
        elif token == "{":
            depth = 0 if statement.strip() == 'extern "C"' else depth + 1
            statement = "" if depth == 0 else statement
        elif token == "}":
            depth = max(0, depth - 1)
        elif token == ";":
            if depth:
                continue
            name = FUNCTION.search(statement)
            if name and not statement.lstrip().startswith("typedef"):
                found.append((name[1], " ".join(statement.split()) + ";", comment))
            statement, comment = "", ""
        elif depth == 0:
            statement += token
    return found


def page() -> str:
    groups: dict[str, list[tuple[str, str, str, str]]] = {title: [] for title in GROUPS.values()}
    groups[OTHER] = []
    for header in HEADERS:
        for name, signature, comment in functions((ROOT / "engine/include/kui" / header).read_text()):
            groups[GROUPS.get(name.split("_")[1], OTHER)].append((name, signature, comment, header))
    total = sum(len(entries) for entries in groups.values())
    out = ["---", "hide:", "  - toc", "---", "", "# C functions", "",
           f"The {total} functions in the public headers, with the comments from the source.",
           "Read [C ABI](c-abi.md) first for handles, strings and ownership.", "",
           "<!-- Written by tools/docs/engine_reference.py from engine/include/kui. Do not edit. -->", ""]
    for title, entries in groups.items():
        if not entries:
            continue
        out += [f"## {title}", ""]
        for name, signature, comment, header in sorted(entries):
            out += [f"### `{name}`", "", "```c", signature, "```", ""]
            if len(comment.split()) > 2:  # shorter ones title a section of the header
                out += [re.sub(r"([<*_\[])", r"\\\1", comment), ""]
            out += [f"Declared in `{header}`.", ""]
    return "\n".join(out).rstrip() + "\n"


def names(pattern: str, paths) -> set[str]:
    return {name for path in paths for name in re.findall(pattern, path.read_text(errors="replace"), re.M)}


def gaps() -> list[str]:
    engine = [p for p in (ROOT / "engine/src").rglob("*") if p.suffix in (".c", ".h", ".m", ".mm", ".cpp")]
    apps = list((ROOT / "apps").rglob("*.kes")) + list((ROOT / "kui").rglob("*.kes"))
    read = names(r'(?:getenv\(|scroll_env\(|first_window\(\w+, |open_app_file\(\w+, )"([A-Z][A-Z0-9_]+)"', engine)
    read |= names(r'(?:process\.env\(|isSet\(|openDatabaseOrNone\([^)\n]*, )"([A-Z][A-Z0-9_]+)"', apps)
    targets = {name for line in re.findall(r"^([a-z][\w. ]*):(?!=)", (ROOT / "Makefile").read_text(), re.M)
               for name in line.split()}
    options = names(r"^\s*option\((\w+)", [ROOT / "CMakeLists.txt", ROOT / "engine/CMakeLists.txt"])
    scripts = names(r"\$\{([A-Z][A-Z0-9_]+):?[-?=]", (ROOT / "tools/package").glob("*.sh"))
    system = {"HOME", "USERPROFILE", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME", "LANG", "LC_ALL", "LC_TIME"}  # the system sets these
    read, scripts = read - system, scripts - system
    problems = []
    for page_name, kind, wanted in (("environment.md", "variable", read), ("build.md", "make target", targets),
                                    ("build.md", "CMake option", options), ("packaging.md", "variable", scripts)):
        text = (REFERENCE / page_name).read_text()
        listed = set(re.findall(r"`(?:make )?([\w.]+)(?:=[^`]*)?`", text))
        problems += [f"{page_name}: no entry for the {kind} {name}" for name in sorted(wanted - listed)]
        if page_name == "environment.md":
            stale = {name for name in listed if re.fullmatch(r"(KUI|KMUSIC|CHAT)_[A-Z0-9_]+", name)} - wanted - options
            problems += [f"{page_name}: {name} is not read by the source" for name in sorted(stale)]
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="report problems instead of writing the page")
    args = parser.parse_args()
    target, text = REFERENCE / "c-functions.md", page()
    problems = gaps()
    if not args.check:
        target.write_text(text)
    elif not target.exists() or target.read_text() != text:
        problems.insert(0, "c-functions.md is out of date: run make docs.reference")
    for problem in problems:
        print(problem)
    if not problems:
        print(f"engine reference: {text.count(chr(10) + '### ')} C functions and every variable, target and option listed")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
