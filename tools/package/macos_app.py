#!/usr/bin/env python3
"""Build one Kestrel source into a self-contained macOS .app bundle.

    python3 tools/package/macos_app.py SOURCE --name "My App" --bundle-id com.example.myapp

The source is compiled with kestrel build (the same KESTREL_BIN and library
environment the Makefile uses). Its --manifest resources are copied beside the
executable, where fs.resource finds them. The shared faces and licences this
repository supplies are added under Contents/Resources/assets, non-system
libraries are collected with dylibbundler when it is installed, and the result
is signed ad hoc so Finder can launch it.
"""

import argparse
import json
import os
import plistlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


UI_ROOT = Path(__file__).resolve().parents[2]

# The three built-in faces an app can ask for by number. The larger script
# fallback fonts are intentionally left out: the engine asks the system for
# Arabic, Hebrew, Devanagari and CJK when they are needed.
CORE_FONTS = [
    "InterVariable.ttf",
    "JetBrainsMono-Regular.ttf",
    "LexendDeca-Regular.ttf",
]


def fail(message):
    raise SystemExit(f"macos_app: {message}")


def compiler_from(args):
    for candidate in (args.kestrel, os.environ.get("KESTREL_BIN"), os.environ.get("KESTREL")):
        if candidate:
            path = shutil.which(candidate) if os.sep not in candidate else candidate
            if path:
                return path
    for candidate in (UI_ROOT.parent / "kestrel/target/release/kestrel", Path("/opt/homebrew/bin/kestrel")):
        if candidate.exists():
            return str(candidate)
    found = shutil.which("kestrel")
    if found:
        return found
    fail("no Kestrel compiler; pass --kestrel or set KESTREL_BIN")


def copy_one(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)


def copy_resource(root, relative, destination):
    rel = Path(relative)
    if rel.is_absolute() or ".." in rel.parts or not rel.parts:
        fail(f"resource path must be relative to the source root: {relative}")
    source = root / rel
    if not source.exists():
        fail(f"resource not found: {source}")
    target = destination / rel
    if source.is_dir():
        shutil.copytree(source, target, dirs_exist_ok=True)
    else:
        copy_one(source, target)


def extra_ui_assets(source):
    """Reuse the asset discovery the other package scripts use.

    For a source outside this repository the module walk can miss app-local
    imports, but it still finds direct assets/ literals in the entry module.
    The three essential faces are added separately below in every case.
    """
    try:
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import assets
        return assets.needed(str(Path(source).resolve()))
    except Exception as error:
        print(f"macos_app: asset discovery skipped: {error}", file=sys.stderr)
        return []


def add_kui_assets(bundle, source):
    resources = bundle / "Contents/Resources"
    fonts = UI_ROOT / "assets/fonts"
    for name in CORE_FONTS:
        source_font = fonts / name
        if not source_font.exists():
            fail(f"Kestrel UI font is missing: {source_font}")
        copy_one(source_font, resources / "assets/fonts" / name)
    licences = UI_ROOT / "assets/licenses"
    if licences.is_dir():
        shutil.copytree(licences, resources / "assets/licenses", dirs_exist_ok=True)
    for asset in extra_ui_assets(source):
        copy_resource(UI_ROOT, asset, resources)


def write_plist(bundle, args, executable, icon_name=None):
    info = {
        "CFBundleExecutable": executable,
        "CFBundleIdentifier": args.bundle_id,
        "CFBundleName": args.name,
        "CFBundleDisplayName": args.name,
        "CFBundlePackageType": "APPL",
        "CFBundleShortVersionString": args.version,
        "CFBundleVersion": args.build_version,
        "LSMinimumSystemVersion": args.minimum_os,
        "NSHighResolutionCapable": True,
    }
    if icon_name:
        info["CFBundleIconFile"] = icon_name
    with open(bundle / "Contents/Info.plist", "wb") as handle:
        plistlib.dump(info, handle)


def bundle_libraries(bundle, executable):
    helper = shutil.which("dylibbundler")
    if helper is None:
        print("macos_app: dylibbundler not installed; third-party libraries were not bundled", file=sys.stderr)
        return
    command = [helper, "-od", "-b", "-x", str(bundle / "Contents/MacOS" / executable),
               "-d", str(bundle / "Contents/Frameworks"),
               "-p", "@executable_path/../Frameworks"]
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if result.returncode != 0:
        fail(f"dylibbundler failed:\n{result.stdout}")


def sign(bundle):
    helper = shutil.which("codesign")
    if helper is None:
        print("macos_app: codesign not installed; skipping the ad hoc signature", file=sys.stderr)
        return
    for command in (
        [helper, "--force", "--deep", "--sign", "-", str(bundle)],
        [helper, "--verify", "--deep", "--strict", str(bundle)],
    ):
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if result.returncode != 0:
            fail(f"codesign failed:\n{result.stdout}")


def build_bundle(args):
    root = Path(args.root).expanduser().resolve()
    source = Path(args.source).expanduser()
    if not source.is_absolute():
        source = root / source
    source = source.resolve()
    if not source.is_file():
        fail(f"source not found: {source}")
    if "/" in args.name or args.name in ("", ".", ".."):
        fail("the app name must not contain a path separator")
    executable = args.executable or source.stem
    if "/" in executable or executable in ("", ".", ".."):
        fail("the executable name must not contain a path separator")

    out = Path(args.out).expanduser().resolve()
    out.mkdir(parents=True, exist_ok=True)
    compiler = compiler_from(args)
    env = os.environ.copy()
    env.setdefault("KESTREL_LIBRARY_PATH", str(UI_ROOT))
    if "LIBRARY_PATH" not in env and (UI_ROOT / "build/engine").is_dir():
        folders = [UI_ROOT / "build/engine", UI_ROOT / "build/yoga",
                   UI_ROOT / "build/third_party/quickjs"]
        brew = shutil.which("brew")
        if brew:
            prefix = subprocess.run([brew, "--prefix"], stdout=subprocess.PIPE, text=True).stdout.strip()
            if prefix:
                folders.append(Path(prefix) / "lib")
        env["LIBRARY_PATH"] = ":".join(map(str, folders))

    with tempfile.TemporaryDirectory(prefix=f".{args.name}.package-", dir=out) as scratch:
        scratch = Path(scratch)
        binary = scratch / executable
        manifest = scratch / "resources.json"
        command = [compiler, "build", "--root", str(root), str(source),
                   "-o", str(binary), "--manifest", str(manifest)]
        result = subprocess.run(command, cwd=root, env=env, text=True)
        if result.returncode != 0:
            fail("kestrel build failed")
        if not binary.is_file() or not manifest.is_file():
            fail("kestrel build did not produce the executable and resource manifest")

        try:
            listed = json.loads(manifest.read_text(encoding="utf-8")).get("resources", [])
        except (OSError, ValueError) as error:
            fail(f"unreadable resource manifest: {error}")

        bundle = scratch / f"{args.name}.app"
        macos = bundle / "Contents/MacOS"
        macos.mkdir(parents=True)
        copied = macos / executable
        shutil.copy2(binary, copied)
        copied.chmod(copied.stat().st_mode | 0o111)
        for resource in listed:
            copy_resource(root, resource, macos)
        for resource in args.extra_resource or []:
            copy_resource(root, resource, macos)
        add_kui_assets(bundle, source)

        icon_name = None
        if args.icon:
            icon = Path(args.icon).expanduser()
            if not icon.is_absolute():
                icon = Path.cwd() / icon
            icon = icon.resolve()
            if icon.suffix.lower() != ".icns":
                fail("--icon wants a .icns file")
            if not icon.is_file():
                fail(f"icon not found: {icon}")
            icon_name = icon.stem
            copy_one(icon, bundle / "Contents/Resources" / icon.name)
        write_plist(bundle, args, executable, icon_name)
        bundle_libraries(bundle, executable)
        sign(bundle)

        destination = out / f"{args.name}.app"
        if destination.exists():
            shutil.rmtree(destination)
        shutil.move(str(bundle), destination)
        print(f"built {destination}")
        return destination


def parser():
    result = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    result.add_argument("source", help="entry .kes file, relative to --root when not absolute")
    result.add_argument("--name", required=True, help="the .app and display name")
    result.add_argument("--bundle-id", required=True, help="the CFBundleIdentifier")
    result.add_argument("--executable", help="name of the executable (default: source stem)")
    result.add_argument("--version", default="1.0.0", help="CFBundleShortVersionString")
    result.add_argument("--build-version", default="1", help="CFBundleVersion")
    result.add_argument("--minimum-os", default="13.0", help="LSMinimumSystemVersion")
    result.add_argument("--out", default="build/apps", help="folder that receives NAME.app")
    result.add_argument("--root", default=".", help="source package root / working folder for the build")
    result.add_argument("--kestrel", help="Kestrel compiler (otherwise KESTREL_BIN or the sibling checkout)")
    result.add_argument("--icon", help="a .icns file for the bundle")
    result.add_argument("--extra-resource", action="append", default=[],
                        help="another path under --root to copy beside the executable (repeatable)")
    return result


if __name__ == "__main__":
    build_bundle(parser().parse_args())
