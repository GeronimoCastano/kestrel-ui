#!/usr/bin/env python3
"""Adversarial smoke fuzzing for the web2kui converter.

Each seed writes a minimal page, runs the converter with a timeout and records
whether it exited cleanly. A crash, signal, timeout or traceback fails the run.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CONVERTER = ROOT / "tools" / "web2kui" / "web2kui.py"

SEEDS = [
    ("empty", "", "", ""),
    ("unclosed-html", "<html><body><div><p>hello", "p { color: #fff", ""),
    ("unclosed-style", "<html><head><style>.a { color: red", "<html><body><p>x</p>", ""),
    ("deep", "<div>" * 400 + "deep" + "</div>" * 400, ".x { padding: 1px; }", ""),
    ("long-text", "<p>" + "A" * 60000 + "</p>", "p { font-size: 14px; }", ""),
    ("long-token", "<div class='" + "x" * 5000 + "'>y</div>", ".x { width: 10px; }", ""),
    ("attrs", "<div id='a b' class='x  y' data-z='" + "1" * 2000 + "'>z</div>",
     ".x { width: 10px; }", ""),
    ("entities", "<p>&lt;&amp;&#x1F600; &#0;</p>", "p { color: #fff; }", ""),
    ("bad-css", "<p>x</p>", "@media { .a { width: } } @unknown {", ""),
    ("nested-media", "<p>x</p>",
     "@media (max-width: 900px) { @media (max-width: 600px) { p { color: red } } }", ""),
    ("script-throw", "<p id='x'>a</p>", "p { color: #fff; }",
     "throw new Error('boom');"),
    ("script-loop", "<p>x</p>", "p { color: #fff; }",
     "while (true) {}"),
    ("null", "<p>a\x00b</p>", "p { color: #fff; }", ""),
    ("unicode", "<p>مرحبا 你好 🙂</p>", "p { font-size: 18px; }", ""),
    ("comments", "<!-- a --><p><!-- b -->x</p>", "/* c */ p { color: #fff; }", "// d"),
    ("table", "<table><tr><td>a</td><td>b</td></tr></table>", "td { padding: 2px; }", ""),
    ("form", "<form><input type='checkbox' checked><button>go</button></form>",
     "input { width: 20px; }", ""),
    ("svg", "<svg width='20' height='20'><rect width='10' height='10'/></svg>", "", ""),
    ("huge-nesting", "<section>" * 200 + "x" + "</section>" * 200, "", ""),
]


def run_seed(name: str, html: str, css: str, js: str, live: bool) -> dict:
    with tempfile.TemporaryDirectory(prefix="kui-fuzz-") as directory:
        out = Path(directory) / "out"
        source = Path(directory) / "src"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8", errors="surrogateescape")
        (source / "style.css").write_text(css, encoding="utf-8", errors="surrogateescape")
        if js:
            (source / "app.js").write_text(js, encoding="utf-8")
        command = [sys.executable, str(CONVERTER), str(source), "-o", str(out),
                   "--width", "800", "--height", "600"]
        if live:
            command.append("--live")
        try:
            result = subprocess.run(command, cwd=ROOT, text=True, timeout=20,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        except subprocess.TimeoutExpired:
            return {"name": name, "live": live, "status": "timeout", "output": ""}
        output = result.stdout[-4000:]
        crashed = result.returncode < 0
        traceback = "Traceback (most recent call last)" in output
        return {
            "name": name,
            "live": live,
            "status": "crash" if crashed else "traceback" if traceback else "ok",
            "returncode": result.returncode,
            "output": output if crashed or traceback else "",
        }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--live", action="store_true", help="also fuzz live conversion")
    args = parser.parse_args()
    cases = []
    for name, html, css, js in SEEDS:
        cases.append(run_seed(name, html, css, js, False))
        if args.live:
            cases.append(run_seed(name, html, css, js, True))
    failures = [case for case in cases if case["status"] not in {"ok"}]
    report = {"seeds": len(cases), "failures": failures, "results": cases}
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"seeds": len(cases), "failures": len(failures),
                      "failed": [case["name"] for case in failures]}))
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
