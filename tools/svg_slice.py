#!/usr/bin/env python3
"""Prove an external SVG imported by <img> becomes a visible native image."""
from __future__ import annotations
import json, os, re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def png_rgba(path: Path):
    import struct, zlib
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    offset, width, height, depth, kind, raw = 8, 0, 0, 0, 0, b""
    while offset < len(data):
        length = struct.unpack(">I", data[offset:offset + 4])[0]
        tag = data[offset + 4:offset + 8]
        body = data[offset + 8:offset + 8 + length]
        if tag == b"IHDR":
            width, height, depth, kind = struct.unpack(">IIBB", body[:10])
        elif tag == b"IDAT":
            raw += body
        offset += 12 + length
    assert depth == 8 and kind in (2, 6)
    channels = 4 if kind == 6 else 3
    stream = zlib.decompress(raw)
    stride = width * channels
    rows, prior, cursor = [], bytearray(stride), 0
    for _ in range(height):
        filter_kind = stream[cursor]; cursor += 1
        row = bytearray(stream[cursor:cursor + stride]); cursor += stride
        for x in range(stride):
            left = row[x - channels] if x >= channels else 0
            up = prior[x]
            upper_left = prior[x - channels] if x >= channels else 0
            if filter_kind == 1: row[x] = (row[x] + left) & 255
            elif filter_kind == 2: row[x] = (row[x] + up) & 255
            elif filter_kind == 3: row[x] = (row[x] + (left + up) // 2) & 255
            elif filter_kind == 4:
                p = left + up - upper_left
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - upper_left)
                predictor = left if pa <= pb and pa <= pc else up if pb <= pc else upper_left
                row[x] = (row[x] + predictor) & 255
        rows.append(row); prior = row
    return width, height, channels, rows
BUILD = ROOT / "build"
KESTREL = Path(os.environ.get("KESTREL_BIN", ROOT.parent / "kestrel" / "target" / "release" / "kestrel"))
OUT = ROOT / "evidence" / "G18" / "svg-slice.json"

def run(argv, **kwargs):
    return subprocess.run(argv, cwd=ROOT, capture_output=True, text=True, **kwargs)

def main() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        temp = Path(tmp)
        conv = run([sys.executable, "tools/web2kui/web2kui.py", "tests/web-live/svg",
                    "-o", str(temp / "build"), "--width", "200", "--height", "120"])
        if conv.returncode != 0:
            print(conv.stdout + conv.stderr); return 1
        library = ":".join(str(p) for p in (BUILD / "engine", BUILD / "yoga",
                          BUILD / "third_party" / "quickjs", Path("/opt/homebrew/lib")))
        built = run([str(KESTREL), "build", "--link", "kui", "--link", "kui_quickjs",
                     "--link", "yogacore", "--link", "c++", "--link", "SDL3",
                     "--link", "freetype", "--link", "harfbuzz", "--link", "unibreak",
                     "--link", "fribidi", "--link", "sqlite3",
                     str(temp / "build" / "app.kes"), "-o", str(temp / "build" / "app")],
                    env=dict(os.environ, LIBRARY_PATH=library))
        if built.returncode != 0:
            print(built.stdout + built.stderr); return 1
        tree_path = temp / "tree.json"
        shot_path = temp / "svg.png"
        ran = run([str(temp / "build" / "app")], env=dict(os.environ, KUI_HEADLESS="1",
                  KUI_FRAMES="2", KUI_TREE=str(tree_path), KUI_SNAPSHOT=str(shot_path), KUI_SCALE="1"))
        if ran.returncode != 0 or not tree_path.exists() or not shot_path.exists():
            print(ran.stdout + ran.stderr); return 1
        tree = json.loads(tree_path.read_text())
        def find(nodes, key):
            for node in nodes:
                if node.get("key") == key:
                    return node
                found = find(node.get("children", []), key)
                if found:
                    return found
            return None
        icon = find(tree.get("elements", []), "icon") or {}
        background = find(tree.get("elements", []), "bg-bg") or {}
        frame = icon.get("frame") or [0, 0, 0, 0]
        width, height, channels, rows = png_rgba(shot_path)
        def visible_pixels(box):
            count = 0
            for y in range(max(0, int(box[1])), min(height, int(box[1] + box[3]))):
                for x in range(max(0, int(box[0])), min(width, int(box[0] + box[2]))):
                    i = x * channels
                    if rows[y][i] + rows[y][i + 1] + rows[y][i + 2] > 15:
                        count += 1
            return count
        visible = visible_pixels(frame)
        background_visible = visible_pixels(background.get("frame") or [0, 0, 0, 0])
        data = {
            "fixture": "svg-img-import",
            "observation_layer": "headless native SVG raster",
            "image_node": icon.get("kind") == 6,
            "background_node": background.get("kind") == 6,
            "background_frame": background.get("frame") or [0, 0, 0, 0],
            "frame": frame,
            "visible_pixels": visible,
            "background_visible_pixels": background_visible,
            "passed": bool(icon.get("kind") == 6 and background.get("kind") == 6 and
                           visible > 20 and background_visible > 20),
        }
        OUT.parent.mkdir(parents=True, exist_ok=True)
        OUT.write_text(json.dumps(data, indent=2) + "\n")
        print(json.dumps(data, indent=2))
        return 0 if data["passed"] else 1

if __name__ == "__main__":
    raise SystemExit(main())
