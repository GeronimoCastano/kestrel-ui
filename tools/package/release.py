#!/usr/bin/env python3
"""Sign and publish releases that installed apps update to (kui/updates.kes).

    release.py key                          make the signing key once, or print its public half
    release.py sign FOLDER                  write FOLDER/update.json for the packages in it
    release.py github FOLDER OWNER/NAME     sign, then publish a GitHub release with gh

Put the packages of one version in FOLDER, from every platform. Upload the folder's files to one
place, or let the github command do it. Standard library only, so it runs on any build machine.
"""
import argparse
import datetime
import hashlib
import json
import os
import re
import secrets
import subprocess
import sys
import tarfile
import zipfile
from pathlib import Path

DEFAULT_KEY = Path.home() / ".config/kestrel-ui/update-key"

# ---- Ed25519 signing (RFC 8032, section 6) ----

P = 2**255 - 19
ORDER = 2**252 + 27742317777372353535851937790883648493
D = -121665 * pow(121666, -1, P) % P


def _add(a, b):
    m = (a[1] - a[0]) * (b[1] - b[0]) % P
    n = (a[1] + a[0]) * (b[1] + b[0]) % P
    c = 2 * a[3] * b[3] * D % P
    z = 2 * a[2] * b[2] % P
    e, f, g, h = n - m, z - c, z + c, n + m
    return e * f % P, g * h % P, f * g % P, e * h % P


def _multiply(scalar, point):
    out = (0, 1, 1, 0)
    while scalar:
        if scalar & 1:
            out = _add(out, point)
        point = _add(point, point)
        scalar >>= 1
    return out


def _pack(point):
    inverse = pow(point[2], -1, P)
    x, y = point[0] * inverse % P, point[1] * inverse % P
    return (y | (x & 1) << 255).to_bytes(32, "little")


_Y = 4 * pow(5, -1, P) % P
_X = 15112221349535400772501151409588531511454012693041857206046113283949847762202
BASE = (_X, _Y, 1, _X * _Y % P)


def _expand(seed):
    digest = hashlib.sha512(seed).digest()
    scalar = int.from_bytes(digest[:32], "little") & ((1 << 254) - 8) | 1 << 254
    return scalar, digest[32:]


def public_key(seed):
    return _pack(_multiply(_expand(seed)[0], BASE))


def sign(seed, message):
    scalar, prefix = _expand(seed)
    key = public_key(seed)
    r = int.from_bytes(hashlib.sha512(prefix + message).digest(), "little") % ORDER
    commitment = _pack(_multiply(r, BASE))
    k = int.from_bytes(hashlib.sha512(commitment + key + message).digest(), "little") % ORDER
    return commitment + ((r + k * scalar) % ORDER).to_bytes(32, "little")


# ---- the signing key ----

def load_key(path):
    text = os.environ.get("KUI_UPDATE_KEY", "").strip()
    if not text:
        if not path.exists():
            sys.exit(f"No signing key in {path}. Make one with: release.py key")
        text = path.read_text(encoding="ascii").strip()
    if not re.fullmatch(r"[0-9a-f]{64}", text):
        sys.exit("The signing key is damaged: it should be 64 hexadecimal digits.")
    return bytes.fromhex(text)


def make_key(path):
    path.parent.mkdir(parents=True, exist_ok=True)
    # Never replaces a key: apps in use accept no other.
    with os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as out:
        out.write(secrets.token_bytes(32).hex() + "\n")
    print(f"Made {path}. Back it up and keep it private: without it, installed apps cannot\n"
          "accept another update.", file=sys.stderr)


# ---- packages ----

# The file that replaces a copy of the app, by how that copy was installed. kui/updates.kes and
# engine/src/update.c use the same names. Other files, such as a .dmg or .deb, are for people.
KINDS = [
    (re.compile(r"-macos\.zip$"), "macos"),
    (re.compile(r"-windows-x64-setup\.exe$"), "windows-x64"),
    (re.compile(r"-linux-(x86_64|aarch64)\.AppImage$"), "linux-{}-appimage"),
    (re.compile(r"-linux-(x86_64|aarch64)\.tar\.gz$"), "linux-{}"),
]


def kind_of(name):
    for pattern, kind in KINDS:
        match = pattern.search(name)
        if match:
            return kind.format(*match.groups())
    return None


def contents(path):
    """The app.json and the program of an archive, or None for a file that is no archive."""
    info, program = None, b""
    if path.name.endswith(".zip"):
        with zipfile.ZipFile(path) as archive:
            for name in archive.namelist():
                if re.fullmatch(r"[^/]+/(Contents/Resources/)?app\.json", name):
                    info = json.loads(archive.read(name))
                elif re.fullmatch(r"[^/]+/(Contents/MacOS/[^/]+|[^/]+\.exe)", name):
                    program += archive.read(name)
    elif path.name.endswith(".tar.gz"):
        with tarfile.open(path) as archive:
            for entry in archive:
                if re.fullmatch(r"[^/]+/app\.json", entry.name):
                    info = json.load(archive.extractfile(entry))
                elif re.fullmatch(r"([^/]+)/\1", entry.name) and entry.isfile():
                    program += archive.extractfile(entry).read()
    else:
        return None
    if info is None:
        sys.exit(f"{path.name} has no app.json. Package it with tools/package/app.sh.")
    return info, program


def write_manifest(folder, seed, notes, page):
    files, infos, unkeyed = {}, {}, []
    key = public_key(seed).hex()
    for path in sorted(folder.iterdir()):
        if not path.is_file():
            continue
        kind = kind_of(path.name)
        if kind in files:
            sys.exit(f"{files[kind]['file']} and {path.name} are for the same platform. "
                     "Keep the packages of one version in the folder.")
        if kind:
            with path.open("rb") as data:
                digest = hashlib.file_digest(data, "sha512") if hasattr(hashlib, "file_digest") else None
                if digest is None:
                    digest = hashlib.sha512(data.read())
            files[kind] = {"file": path.name, "size": path.stat().st_size, "sha512": digest.hexdigest()}
        found = contents(path)
        if found:
            infos[path.name] = found[0]
            if key.encode() not in found[1]:
                unkeyed.append(path.name)
    if not files:
        sys.exit(f"{folder} has no package that an app can update to.")
    # A version that differs from the app inside would offer the same update for ever.
    identities = {(info["id"], info["version"]) for info in infos.values()}
    if len(identities) != 1:
        lines = "".join(f"\n  {name}: {info['id']} {info['version']}" for name, info in infos.items())
        sys.exit(f"The packages must hold one version of one app.{lines or ' None of them says which.'}")
    for name in unkeyed:
        print(f"warning: the app in {name} does not hold the public key {key}.\n"
              "         It will not accept releases signed with this key.", file=sys.stderr)
    info = next(iter(infos.values()))
    release = {"id": info["id"], "title": info["title"], "version": info["version"],
               "date": datetime.date.today().isoformat(), "notes": notes, "page": page, "files": files}
    text = json.dumps(release, indent=1)
    out = folder / "update.json"
    out.write_text(json.dumps({"release": text, "signature": sign(seed, text.encode()).hex()}, indent=1) + "\n",
                   encoding="utf-8")
    print(f"wrote {out}: {info['title']} {info['version']} for {', '.join(files)}")
    return release


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--key", type=Path, default=DEFAULT_KEY,
                        help="signing key file; KUI_UPDATE_KEY holds the key itself on a build server")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("key", help="make the signing key once, or print its public half")
    for name in ("sign", "github"):
        command = commands.add_parser(name)
        command.add_argument("folder", type=Path)
        if name == "github":
            command.add_argument("repository", help="OWNER/NAME of a public repository")
        command.add_argument("--notes", type=Path, help="release notes, as plain text")
        command.add_argument("--page", default="", help="download page for copies that cannot replace themselves")
    options = parser.parse_args()
    if options.command == "key":
        if not options.key.exists() and not os.environ.get("KUI_UPDATE_KEY"):
            make_key(options.key)
        print(public_key(load_key(options.key)).hex())
        return
    notes = options.notes.read_text(encoding="utf-8").strip() if options.notes else ""
    release = write_manifest(options.folder, load_key(options.key), notes, options.page)
    if options.command == "github":
        version = release["version"]
        uploads = [str(path) for path in sorted(options.folder.iterdir()) if path.is_file()]
        # gh uploads to a draft and publishes it at the end, so no app sees half a release.
        subprocess.run(["gh", "release", "create", f"v{version}", *uploads, "--repo", options.repository,
                        "--title", f"{release['title']} {version}", "--notes", notes,
                        *(["--prerelease"] if "-" in version else [])], check=True)


if __name__ == "__main__":
    main()
