#!/usr/bin/env python3
"""Puts the AccessKit library beside a build: accesskit.py windows|linux ARCH FOLDER

Apps on Windows and Linux load it for screen readers. It comes from AccessKit's own release, checked
against the sum below. That release has no library for Linux on ARM, so there it is built from the source
in the same release, which needs cargo. ACCESSKIT_ARCHIVE names a copy of the release to use offline.
"""
import hashlib
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

VERSION = "0.24.0"
SHA256 = "648da01c966ad94aef91d15b3af3ffb1f988c137368608b441e3ca4e949cc186"
TOP = f"accesskit-c-{VERSION}"
URL = f"https://github.com/AccessKit/accesskit-c/releases/download/{VERSION}/{TOP}.zip"
ARCHITECTURES = {"amd64": "x86_64", "x64": "x86_64", "x86_64": "x86_64", "arm64": "arm64", "aarch64": "arm64"}
# The MinGW build needs no Microsoft runtime, which a PC may lack. There is none for ARM.
MEMBERS = {
    ("windows", "x86_64"): "lib/windows/x86_64/mingw/shared/accesskit.dll",
    ("windows", "arm64"): "lib/windows/arm64/msvc/shared/accesskit.dll",
    ("linux", "x86_64"): "lib/linux/x86_64/shared/libaccesskit.so",
}


def fetch(work):
    archive = os.environ.get("ACCESSKIT_ARCHIVE")
    if not archive:
        archive = work / "accesskit.zip"
        with urllib.request.urlopen(URL, timeout=120) as reply, open(archive, "wb") as out:
            shutil.copyfileobj(reply, out)
    digest = hashlib.sha256()
    with open(archive, "rb") as file:
        while block := file.read(1 << 20):
            digest.update(block)
    if digest.hexdigest() != SHA256:
        sys.exit(f"accesskit.py: {archive} is not the {VERSION} release")
    return zipfile.ZipFile(archive)


def build(release, work):
    if not shutil.which("cargo"):
        sys.exit("accesskit.py: AccessKit has no library for this computer; install Rust to build it")
    names = [name for name in release.namelist() if not name.startswith((f"{TOP}/lib/", f"{TOP}/examples/"))]
    release.extractall(work, names)
    subprocess.run(["cargo", "build", "--release", "--locked", "--target-dir", work / "target"],
                   cwd=work / TOP, check=True)
    return work / "target/release/libaccesskit.so"


def strip(path, system):
    names = ["x86_64-w64-mingw32-strip", "strip", "llvm-strip"] if system == "windows" else ["strip", "llvm-strip"]
    for name in names:
        if shutil.which(name) and subprocess.run([name, path], stderr=subprocess.DEVNULL).returncode == 0:
            return


def main():
    if len(sys.argv) != 4 or sys.argv[1] not in ("windows", "linux") or sys.argv[2].lower() not in ARCHITECTURES:
        sys.exit(__doc__.splitlines()[0])
    system, arch, folder = sys.argv[1], ARCHITECTURES[sys.argv[2].lower()], pathlib.Path(sys.argv[3])
    target = folder / ("accesskit.dll" if system == "windows" else "libaccesskit.so")
    stamp = folder / "accesskit.version"
    if target.exists() and stamp.exists() and stamp.read_text() == VERSION:
        return
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temporary:
        work = pathlib.Path(temporary)
        with fetch(work) as release:
            made = work / target.name
            member = MEMBERS.get((system, arch))
            if member:
                with release.open(f"{TOP}/{member}") as source, open(made, "wb") as out:
                    shutil.copyfileobj(source, out)
            else:
                made = build(release, work)
            strip(made, system)
            shutil.copyfile(made, target)
            target.chmod(0o755)
            with open(folder / "accesskit-license.txt", "wb") as out:
                for name in ("LICENSE-MIT", "LICENSE.chromium"):
                    out.write(release.read(f"{TOP}/{name}") + b"\n")
    stamp.write_text(VERSION)
    print(f"{target}: {target.stat().st_size // 1024} KB")


main()
