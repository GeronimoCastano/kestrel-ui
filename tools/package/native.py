#!/usr/bin/env python3
"""Build the app's own native files for a package.

A Kestrel file that says `import c "lib/power.h"` calls the functions of a header. The files beside that
header with its name implement them, and `kestrel build --manifest` lists them. The ending says where a file
belongs: .c everywhere, .m and .swift on macOS and iOS, .java on Android.

  native.py objects OUT MANIFEST COMPILER...   compiles the C files with this command, and prints the objects
  native.py apple OUT MANIFEST SDK TARGET      the same for C, Objective-C and Swift, with a linker flag for Swift
  native.py list ENDING MANIFEST               prints the files with this ending, separated by semicolons
  native.py java OUT MANIFEST                  copies the Java files to OUT, and prints OUT when there are any

Objects print on one line, relative to this folder, so a shell script can pass them on without quotes.
"""
import json
from pathlib import Path
import shutil
import subprocess
import sys


def files(manifest, *endings):
    listed = json.loads(Path(manifest).read_text(encoding="utf-8")).get("native", [])
    return [Path(path) for path in listed if Path(path).suffix in endings]


def compile_all(out, sources, command):
    """Compiles each source with the command that command(source, object) gives, and returns the objects."""
    out = Path(out)
    if " " in str(out):
        sys.exit(f"native.py: the output folder cannot contain a space: {out}")
    shutil.rmtree(out, ignore_errors=True)
    objects = []
    for index, source in enumerate(sources):
        out.mkdir(parents=True, exist_ok=True)
        built = out / f"{index}{source.suffix}.o"
        done = subprocess.run(command(source, built), stdout=sys.stderr)
        if done.returncode:
            sys.exit(f"native.py: cannot compile {source}")
        objects.append(str(built))
    return objects


def apple(out, manifest, sdk, target):
    xcrun = ["xcrun", "--sdk", sdk]

    def command(source, built):
        if source.suffix == ".swift":
            return [*xcrun, "swiftc", "-O", "-parse-as-library", "-emit-object", "-target", target, "-module-name", source.stem,
                    "-import-objc-header", str(source.with_suffix(".h")), str(source), "-o", str(built)]
        flags = ["-fobjc-arc", "-fmodules"] if source.suffix == ".m" else ["-std=c11"]
        return [*xcrun, "clang", "-target", target, "-O2", *flags, "-c", str(source), "-o", str(built)]

    sources = files(manifest, ".c", ".m", ".swift")
    objects = compile_all(out, sources, command)
    if any(source.suffix == ".swift" for source in sources):
        # Swift's own libraries are part of the system. The compiler has small ones for older systems.
        def ask(*words):
            return Path(subprocess.run([*xcrun, *words], check=True, capture_output=True, text=True).stdout.strip())
        folder = {"macosx": "macosx", "iphoneos": "iphoneos", "iphonesimulator": "iphonesimulator"}[sdk]
        links = Path(out) / "swift"
        links.mkdir()
        # Xcode's path may hold a space. A link does not.
        (links / "system").symlink_to(ask("--show-sdk-path") / "usr/lib/swift")
        (links / "compiler").symlink_to(ask("--find", "swiftc").parent.parent / "lib/swift" / folder)
        objects += [f"-L{links}/system", f"-L{links}/compiler"]
    return objects


def java(out, manifest):
    shutil.rmtree(out, ignore_errors=True)
    sources = files(manifest, ".java")
    for index, source in enumerate(sources):
        # Two packages may each have a file of this name.
        folder = Path(out) / str(index)
        folder.mkdir(parents=True)
        shutil.copyfile(source, folder / source.name)
    return [str(Path(out).resolve())] if sources else []


if __name__ == "__main__":
    kind, *words = sys.argv[1:]
    if kind == "objects":
        out, manifest, *compiler = words
        print(*compile_all(out, files(manifest, ".c"), lambda source, built: [*compiler, "-c", str(source), "-o", str(built)]))
    elif kind == "apple":
        print(*apple(*words))
    elif kind == "list":
        print(*files(words[1], words[0]), sep=";")
    elif kind == "java":
        print(*java(*words))
    else:
        sys.exit(__doc__)
