#!/usr/bin/env python3
"""Lists the asset files one app needs, so a package carries those and nothing else.

    tools/package/assets.py apps/chat/app.kes            # one path per line, relative to the repo
    tools/package/assets.py apps/tempo/tempo.kes --size
    KUI_PROJECT=../notes tools/package/assets.py ../notes/app.kes --project   # those of the project, relative to it

The app's module graph is read from its imports (`import apps.chat.view.{...}` is
apps/chat/app.kes, `import kui.ui` is kui/ui.kes). Every string literal that starts
with `assets/` names what the app loads: a literal naming a file adds that file, and one that names
a folder, or is cut short by an f-string's `{...}`, adds that folder. Inter and Lexend Deca ship with the app.
JetBrains Mono is included for the monospace family.
An app in a project of its own keeps its modules and files there, and KUI_PROJECT names that folder. Script
fallback faces (Arabic, Hebrew, Devanagari, CJK) are not: the engine finds them among the
system's fonts on every platform.
"""
import os
import re
import sys
from pathlib import Path

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PROJECT = os.path.abspath(os.environ.get("KUI_PROJECT") or ROOT)
IMPORT = re.compile(r"^\s*import\s+([A-Za-z_][\w.]*)", re.M)
LITERAL = re.compile(r'f?"(assets/[^"]*)"')
ALWAYS = ["assets/fonts/InterVariable.ttf", "assets/fonts/LexendDeca-Regular.ttf"]
MONO = "assets/fonts/JetBrainsMono-Regular.ttf"


def module_file(name):
    parts = name.split(".")
    for cut in range(len(parts), 0, -1):
        for root in (PROJECT, ROOT):
            path = os.path.join(root, *parts[:cut]) + ".kes"
            if os.path.isfile(path):
                return path
    return None


def modules(entry):
    seen, todo = set(), [os.path.abspath(entry)]
    while todo:
        path = todo.pop()
        if path in seen:
            continue
        seen.add(path)
        text = Path(path).read_text(encoding="utf-8")
        for name in IMPORT.findall(text):
            found = module_file(name)
            if found and found not in seen:
                todo.append(found)
    return seen


def needed(entry, root=ROOT):
    """The assets under `root` that the app names, relative to it. The project's own file wins over the framework's."""
    paths = set(ALWAYS) if root == ROOT else set()
    for module in modules(entry):
        text = Path(module).read_text(encoding="utf-8")
        for literal in LITERAL.findall(text):
            fixed = literal.split("{", 1)[0]
            if ".." in Path(fixed).parts:
                raise ValueError(f"asset outside the asset folder: {literal}")
            if fixed == literal and os.path.isfile(os.path.join(PROJECT, fixed)) and root != PROJECT:
                continue
            if fixed == literal and os.path.isfile(os.path.join(root, fixed)):
                paths.add(fixed)
            else:
                folder = fixed if fixed.endswith("/") else os.path.dirname(fixed) + "/"
                if os.path.isdir(os.path.join(root, folder)):
                    paths.add(folder.rstrip("/"))
        if root == ROOT and re.search(r"JetBrainsMono|monospace|fontFamily\s*=\s*FONT_MONO", text):
            paths.add(MONO)
    # A folder already listed covers the files inside it.
    folders = [p for p in paths if os.path.isdir(os.path.join(root, p))]
    return sorted(p for p in paths if not any(p != f and p.startswith(f + "/") for f in folders))


def size(path, root):
    full = os.path.join(root, path)
    if os.path.isfile(full):
        return os.path.getsize(full)
    return sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(full) for f in fs)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    root = PROJECT if "--project" in sys.argv else ROOT
    if "--project" in sys.argv and PROJECT == ROOT:
        return
    paths = needed(sys.argv[1], root)
    for path in paths:
        print(f"{size(path, root) / 1024:8.0f} KB  {path}" if "--size" in sys.argv else path)
    if "--size" in sys.argv:
        print(f"{sum(size(p, root) for p in paths) / 1024:8.0f} KB  total")


if __name__ == "__main__":
    main()
