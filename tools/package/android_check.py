#!/usr/bin/env python3
"""Refuse an Android bundle that Google Play would refuse for its native code or its name.

  android_check.py APP.aab

Newer Android devices load a library only when each of its parts starts on a page of 16 KB.
"""
import struct
import sys
import zipfile

PAGE = 16 * 1024


def alignments(program):
    """The alignment of each part that the system loads from a 64-bit ELF file."""
    if program[:5] != b"\x7fELF\x02":
        return []
    offset, = struct.unpack_from("<Q", program, 32)
    size, count = struct.unpack_from("<HH", program, 54)
    parts = [struct.unpack_from("<IIQQQQQQ", program, offset + size * i) for i in range(count)]
    return [part[7] for part in parts if part[0] == 1]


def problems(path):
    found = []
    with zipfile.ZipFile(path) as bundle:
        libraries = [name for name in bundle.namelist() if name.endswith(".so")]
        if not any("/arm64-v8a/" in name for name in libraries):
            found.append("it holds no 64-bit code for phones (arm64-v8a)")
        for name in libraries:
            if "/arm64-v8a/" in name or "/x86_64/" in name:
                parts = alignments(bundle.read(name))
                if not parts or min(parts) < PAGE:
                    found.append(f"{name} is not built for pages of 16 KB. Rebuild it with NDK 28 or later")
        manifest = next((bundle.read(name) for name in bundle.namelist() if name.endswith("manifest/AndroidManifest.xml")), b"")
        if b"org.example." in manifest:
            found.append("its identifier is an example, which Google Play refuses. Choose your own")
    return found


if __name__ == "__main__":
    lines = problems(sys.argv[1])
    if lines:
        sys.exit(f"{sys.argv[1]} is not ready for Google Play:\n" + "\n".join(f"  - {line}" for line in lines))
