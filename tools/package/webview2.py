#!/usr/bin/env python3
"""Puts Microsoft's WebView2 header and loader beside a build: webview2.py ARCH FOLDER

kui.web needs them on Windows. They come from Microsoft's own package on nuget.org, checked against the sum
below. WEBVIEW2_ARCHIVE names a copy of the package to use offline.
"""
import hashlib
import os
import pathlib
import shutil
import sys
import tempfile
import urllib.request
import zipfile

VERSION = "1.0.4402.50"
SHA256 = "ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b"
URL = f"https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/{VERSION}/microsoft.web.webview2.{VERSION}.nupkg"
ARCHITECTURES = {"amd64": "x64", "x64": "x64", "x86_64": "x64", "arm64": "arm64", "aarch64": "arm64"}


def main():
    if len(sys.argv) != 3 or sys.argv[1].lower() not in ARCHITECTURES:
        sys.exit(__doc__.splitlines()[0])
    arch, folder = ARCHITECTURES[sys.argv[1].lower()], pathlib.Path(sys.argv[2])
    stamp = folder / "webview2.version"
    if stamp.exists() and stamp.read_text() == f"{VERSION} {arch}":
        return
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temporary:
        archive = os.environ.get("WEBVIEW2_ARCHIVE")
        if not archive:
            archive = pathlib.Path(temporary) / "webview2.zip"
            with urllib.request.urlopen(URL, timeout=120) as reply, open(archive, "wb") as out:
                shutil.copyfileobj(reply, out)
        if hashlib.sha256(pathlib.Path(archive).read_bytes()).hexdigest() != SHA256:
            sys.exit(f"webview2.py: {archive} is not the {VERSION} package")
        with zipfile.ZipFile(archive) as package:
            for member, name in (("build/native/include/WebView2.h", "WebView2.h"),
                                 (f"build/native/{arch}/WebView2Loader.dll", "WebView2Loader.dll"),
                                 ("LICENSE.txt", "webview2-license.txt")):
                (folder / name).write_bytes(package.read(member))
    stamp.write_text(f"{VERSION} {arch}")


main()
