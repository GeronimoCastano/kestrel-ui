#!/usr/bin/env python3
"""Convert and compile every corpus/design viewport without claiming renders."""

from __future__ import annotations

import argparse
import json
import os
import subprocess
from pathlib import Path

from web2kui import Converter

ROOT = Path(__file__).resolve().parents[2]
PAGES = ("landing", "dashboard", "chat", "music", "settings", "table", "form", "modal", "tabs", "cards")
DESIGNS = ("aurora", "pulse", "feed", "overlay", "pricing")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--evidence", default="evidence/S2/compile")
    parser.add_argument("--only", choices=PAGES + DESIGNS)
    args = parser.parse_args()
    evidence = Path(args.evidence).resolve()
    evidence.mkdir(parents=True, exist_ok=True)
    compiler = os.environ.get("KESTREL_BIN", str(ROOT.parent / "kestrel/target/release/kestrel"))
    prefix = os.environ.get("BREW_PREFIX", "/opt/homebrew")
    env = dict(os.environ, LIBRARY_PATH=os.pathsep.join(
        [str(ROOT / "build/engine"), str(ROOT / "build/yoga"), str(ROOT / "build/third_party/quickjs"),
         f"{prefix}/lib"]))
    libraries = ("kui", "yogacore", "c++", "SDL3", "freetype", "harfbuzz", "unibreak", "fribidi", "sqlite3")
    links = [arg for library in libraries for arg in ("--link", library)]
    entries = []
    with (evidence / "build.log").open("w", encoding="utf-8") as log:
        for name in PAGES + DESIGNS:
            if args.only and name != args.only:
                continue
            source = ROOT / "tests" / ("web-corpus" if name in PAGES else "designs") / name
            for viewport, width, height in (("desktop", 1280, 800 if name in PAGES else 900), ("mobile", 390, 844)):
                out = ROOT / "build/compile-corpus" / f"{name}-{viewport}"
                converter = Converter(source, out, width, height)
                converter.convert()
                first = ((out / "app.kes").read_bytes(), (out / "REPORT.md").read_bytes())
                Converter(source, out, width, height).convert()
                deterministic = first == ((out / "app.kes").read_bytes(), (out / "REPORT.md").read_bytes())
                entry = {"page": name, "viewport": viewport, "deterministic": deterministic,
                         "unsupported": len(converter.unsupported), "render_verified": False}
                for stage, command in (
                    ("check", [compiler, "check", str(out / "app.kes"), "--root", str(ROOT)]),
                    ("build", [compiler, "build", *links, str(out / "app.kes"), "--root", str(ROOT), "-o", str(out / "app")]),
                ):
                    log.write("$ " + " ".join(command) + "\n")
                    try:
                        result = subprocess.run(command, cwd=ROOT, env=env, capture_output=True,
                                                text=True, timeout=180)
                        log.write(result.stdout + result.stderr)
                        entry[stage] = result.returncode == 0
                    except (OSError, subprocess.TimeoutExpired) as error:
                        log.write(str(error) + "\n")
                        entry[stage] = False
                    log.flush()
                entry["pass"] = deterministic and entry["check"] and entry["build"]
                entries.append(entry)
                print(f"{'PASS' if entry['pass'] else 'FAIL'} {name} {viewport}: convert/check/build; render unverified", flush=True)
    summary = {"scope": "convert-check-build", "render_verified": False, "entries": entries,
               "pass": bool(entries) and all(entry["pass"] for entry in entries)}
    (evidence / "results.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return 0 if summary["pass"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
