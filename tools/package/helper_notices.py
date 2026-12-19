#!/usr/bin/env python3
"""Print the licence texts of every crate linked into the Kestrel Chat helper.

    tools/package/helper_notices.py > chat-helper.txt

Crates that share a text are listed together above it.
"""
import json
import subprocess
from pathlib import Path

MANIFEST = Path(__file__).resolve().parents[2] / "apps/chat/bridge/Cargo.toml"
NAMES = ("LICENSE", "LICENCE", "COPYING", "NOTICE", "UNLICENSE")


def main():
    host = next(line.split()[1] for line in subprocess.check_output(["rustc", "-vV"], text=True).splitlines() if line.startswith("host:"))
    data = json.loads(subprocess.check_output(
        ["cargo", "metadata", "--locked", "--format-version", "1", "--filter-platform", host, "--manifest-path", str(MANIFEST)], text=True))
    texts, bare = {}, []
    for package in sorted(data["packages"], key=lambda p: p["name"]):
        folder = Path(package["manifest_path"]).parent
        if folder == MANIFEST.parent:
            continue
        label = f"{package['name']} {package['version']} ({package.get('license') or 'see text'})"
        files = [f for f in sorted(folder.iterdir()) if f.is_file() and f.name.upper().startswith(NAMES)]
        for file in files:
            texts.setdefault(file.read_text(errors="replace").strip(), []).append(label)
        if not files:
            bare.append(f"{label} {package.get('repository') or ''}")
    print("Kestrel Chat's WhatsApp helper contains these open-source crates.\n")
    for text, labels in texts.items():
        print("=" * 78 + "\n" + "\n".join(dict.fromkeys(labels)) + "\n" + "-" * 78 + "\n" + text + "\n")
    if bare:
        print("=" * 78 + "\nThese crates name a licence without shipping its text:\n" + "\n".join(bare))


if __name__ == "__main__":
    main()
