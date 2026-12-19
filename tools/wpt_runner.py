#!/usr/bin/env python3
"""Run the pinned, vendored Web Platform Tests subset in the live DOM host.

Each selected upstream test is wrapped in a generated page containing:

* the upstream HTML fixture (for ``.html`` tests) or no fixture (``.any.js``);
* ``wpt_shim.js``, a small testharness.js-compatible shim;
* the vendored upstream test body.

The page is converted with ``web2kui.py --live``, built with the Kestrel
compiler, and run headless. The shim writes machine-readable JSON lines into
static ``<p id="wpt-result-N">`` elements, which the native DOM text binding
copies into ``KUI_TREE``. Evidence is written to ``evidence/G18/wpt/``.

This is a subset runner, not a browser or a WPT harness replacement. It does
not fetch, run iframes, or silently skip unsupported APIs: an upstream
assertion that cannot run is recorded as a failure.

Exit codes:
  0  every selected file ran, produced well-formed results, and passed
  1  at least one file produced well-formed results with an upstream failure
  2  configuration, vendor, converter, build, run, or result-format error
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
KESTREL = Path(os.environ.get("KESTREL_BIN", ROOT.parent / "kestrel" / "target" / "release" / "kestrel"))
SELECTION = ROOT / "tests" / "web-live" / "wpt" / "selected.json"
EVIDENCE_DIR = ROOT / "evidence" / "G18" / "wpt"
CONVERTER = ROOT / "tools" / "web2kui" / "web2kui.py"
LIBRARY_PATH = (
    f"{BUILD / 'engine'}:{BUILD / 'yoga'}:{BUILD / 'third_party' / 'quickjs'}"
    ":/opt/homebrew/lib"
)
LINK_FLAGS = [
    "--link", "kui",
    "--link", "yogacore",
    "--link", "kui_quickjs",
    "--link", "c++",
    "--link", "SDL3",
    "--link", "freetype",
    "--link", "harfbuzz",
    "--link", "unibreak",
    "--link", "fribidi",
    "--link", "sqlite3",
]
RESULT_KEY = re.compile(r"^wpt-result-(\d+)$")
HOST_SOURCES = (
    "engine/src/js.c",
    "engine/src/app.c",
    "engine/src/dom.c",
    "tools/web2kui/web2kui.py",
)
BODY_RE = re.compile(r"<body\b([^>]*)>(.*?)</body\s*>", re.IGNORECASE | re.DOTALL)
SCRIPT_RE = re.compile(r"<script\b([^>]*)>(.*?)</script\s*>", re.IGNORECASE | re.DOTALL)
HARNESS_SCRIPTS = {
    "/resources/testharness.js",
    "/resources/testharnessreport.js",
    "resources/testharness.js",
    "resources/testharnessreport.js",
    "/resources/testharness.js?",
}


class RunnerError(Exception):
    """A configuration, conversion, build, run or result-format failure."""


def display(path: Path) -> str:
    try:
        return path.relative_to(ROOT).as_posix()
    except ValueError:
        return str(path)


def sha256_text(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(65536), b""):
            digest.update(block)
    return digest.hexdigest()


def run(command: list[str], env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(command, cwd=ROOT, env=env, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def load_selection() -> dict:
    try:
        selection = json.loads(SELECTION.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise RunnerError(f"cannot read {display(SELECTION)}: {exc}") from exc
    if selection.get("format") != "kestrel-wpt-selection-v1":
        raise RunnerError("selected.json has an unknown format")
    commit = selection.get("commit", "")
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise RunnerError("selected.json needs an exact 40-character commit")
    tests = selection.get("tests")
    if not isinstance(tests, list) or not 2 <= len(tests) <= 4:
        raise RunnerError("selected.json must select 2 to 4 tests")
    names = set()
    for index, test in enumerate(tests):
        where = f"selected.json tests[{index}]"
        for field in ("name", "kind", "upstream_path", "upstream_url", "vendor", "sha256"):
            if not isinstance(test.get(field), str) or not test[field]:
                raise RunnerError(f"{where}: {field} is required")
        if test["kind"] not in {"any-js", "html"}:
            raise RunnerError(f"{where}: kind must be any-js or html")
        if test["name"] in names:
            raise RunnerError(f"{where}: duplicate name {test['name']!r}")
        names.add(test["name"])
        expected_url = f"{selection['upstream']}/blob/{commit}/{test['upstream_path']}"
        if test["upstream_url"] != expected_url:
            raise RunnerError(
                f"{where}: upstream_url does not name the pinned commit and path; "
                f"expected {expected_url}"
            )
        vendor = ROOT / test["vendor"]
        if not vendor.is_file():
            raise RunnerError(f"{where}: vendored file is missing: {test['vendor']}")
        actual = sha256_file(vendor)
        if actual != test["sha256"]:
            raise RunnerError(
                f"{where}: vendor hash mismatch for {test['vendor']}: "
                f"expected {test['sha256']}, got {actual}"
            )
        if vendor.stat().st_size != test.get("bytes"):
            raise RunnerError(
                f"{where}: vendor byte count mismatch for {test['vendor']}: "
                f"expected {test.get('bytes')}, got {vendor.stat().st_size}"
            )
    return selection


def strip_harness_tags(value: str) -> str:
    value = re.sub(r"<!doctype[^>]*>", " ", value, flags=re.IGNORECASE)
    value = re.sub(r"</?(?:html|head|body)\b[^>]*>", " ", value, flags=re.IGNORECASE)
    value = re.sub(r"<title\b[^>]*>.*?</title\s*>", " ", value, flags=re.IGNORECASE | re.DOTALL)
    value = re.sub(r"<style\b[^>]*>.*?</style\s*>", " ", value, flags=re.IGNORECASE | re.DOTALL)
    value = re.sub(r"<meta\b[^>]*>", " ", value, flags=re.IGNORECASE)
    value = re.sub(r"<link\b[^>]*>", " ", value, flags=re.IGNORECASE)
    value = re.sub(r"<!--.*?-->", " ", value, flags=re.DOTALL)
    return value.strip()


def extract_html_test(text: str) -> tuple[str, str, list[str]]:
    """Return (body attributes, fixture markup, inline scripts)."""
    match = BODY_RE.search(text)
    if match:
        attributes = match.group(1).strip()
        inner = match.group(2)
    else:
        attributes = ""
        inner = text
    scripts: list[str] = []

    def replace_script(script_match: re.Match) -> str:
        attrs = script_match.group(1)
        source = re.search(r"\bsrc\s*=\s*[\"']?([^\"'\s>]+)", attrs, re.IGNORECASE)
        if source:
            url = source.group(1)
            if url in HARNESS_SCRIPTS or url.endswith("/testharness.js") or url.endswith("/testharnessreport.js"):
                return " "
            raise RunnerError(
                f"test depends on an external script that is not vendored: {url!r}"
            )
        body = script_match.group(2)
        if body.strip():
            scripts.append(body)
        return " "

    fixture = SCRIPT_RE.sub(replace_script, inner)
    fixture = strip_harness_tags(fixture)
    return attributes, fixture, scripts


def generated_page(test: dict, vendor_text: str, selection: dict) -> tuple[str, str]:
    if test["kind"] == "html":
        attributes, fixture, scripts = extract_html_test(vendor_text)
        body_attrs = f" {attributes}" if attributes else ""
        test_body = "\n".join(scripts)
    else:
        body_attrs = ""
        fixture = ""
        test_body = vendor_text
    if not test_body.strip():
        raise RunnerError(f"{test['name']}: the vendored file contains no test script")
    width = selection.get("viewport", {}).get("width", 480)
    height = selection.get("viewport", {}).get("height", 360)
    sink_count = int(selection.get("sink_count", 10))
    deadline = int(selection.get("deadline_ms", 1000))
    sinks = "\n".join(f'<p id="wpt-result-{index}"></p>' for index in range(sink_count))
    config = (
        f"globalThis.__WPT_FILE__ = {json.dumps(test['upstream_path'])};\n"
        f"globalThis.__WPT_NAME__ = {json.dumps(test['name'])};\n"
        f"globalThis.__WPT_DEADLINE_MS__ = {deadline};\n"
        f"globalThis.__WPT_SINK_COUNT__ = {sink_count};"
    )
    page = f"""<!DOCTYPE html>
<html>
<head><meta charset="utf-8"><title>Kestrel WPT: {test['name']}</title></head>
<body{body_attrs}>
{fixture}
{sinks}
<script>{config}</script>
<script src="harness-shim.js"></script>
<script src="test.js"></script>
</body>
</html>
"""
    test_js = (
        "try {\n"
        f"{test_body}\n"
        "} catch (error) {\n"
        "    wptShim.crash(error);\n"
        "}\n"
    )
    # Keep width/height available for the caller's converter invocation.
    test["_viewport"] = {"width": width, "height": height}
    return page, test_js


def flatten(tree: dict) -> list[dict]:
    nodes: list[dict] = []

    def walk(node: dict) -> None:
        if not isinstance(node, dict):
            return
        nodes.append(node)
        for child in node.get("children") or []:
            walk(child)

    for element in tree.get("elements") or []:
        walk(element)
    return nodes


def collect_result_text(tree: dict) -> tuple[str, list[str]]:
    chunks: dict[int, str] = {}
    for node in flatten(tree):
        key = node.get("key")
        if not isinstance(key, str):
            continue
        match = RESULT_KEY.match(key)
        if match is None:
            continue
        text = node.get("text")
        if isinstance(text, str):
            chunks[int(match.group(1))] = text
    ordered = [chunks[index] for index in sorted(chunks)]
    return "".join(ordered), ordered


def parse_results(payload: str) -> tuple[dict, list[dict]]:
    if not payload.strip():
        raise RunnerError("KUI_TREE contains no wpt-result text")
    summary = None
    tests: dict[int, dict] = {}
    order: list[int] = []
    truncated = False
    for line_number, line in enumerate(payload.split("\n"), 1):
        line = line.rstrip("\r")
        if not line.strip():
            continue
        try:
            item = json.loads(line)
        except json.JSONDecodeError as exc:
            raise RunnerError(f"result line {line_number} is not JSON: {exc}: {line[:160]!r}") from exc
        if not isinstance(item, dict):
            raise RunnerError(f"result line {line_number} is not an object")
        kind = item.get("k")
        if kind == "summary":
            if summary is not None:
                raise RunnerError("multiple summary lines in results")
            summary = item
        elif kind == "test":
            index = item.get("i")
            if not isinstance(index, int) or index < 0:
                raise RunnerError(f"result line {line_number} has an invalid test index")
            if index in tests:
                raise RunnerError(f"duplicate test record {index}")
            tests[index] = {
                "index": index,
                "name": item.get("name"),
                "kind": item.get("kind"),
                "status": item.get("status"),
                "message": item.get("message"),
                "assertions": [],
            }
            order.append(index)
        elif kind == "assert":
            index = item.get("i")
            if index not in tests:
                raise RunnerError(f"assertion before its test record at line {line_number}")
            tests[index]["assertions"].append({
                "type": item.get("t"),
                "passed": bool(item.get("ok")),
                "message": item.get("m"),
                **({"actual": item["a"]} if "a" in item else {}),
                **({"expected": item["e"]} if "e" in item else {}),
            })
        elif kind == "truncated":
            truncated = True
        else:
            raise RunnerError(f"unknown result kind {kind!r} at line {line_number}")
    if summary is None:
        raise RunnerError("results have no summary line")
    if not order:
        raise RunnerError("results have no test records")
    records = [tests[index] for index in order]
    for record in records:
        if record["status"] not in {"pass", "fail", "skip"}:
            raise RunnerError(f"test {record['name']!r} has invalid status {record['status']!r}")
        if not isinstance(record["name"], str) or not record["name"]:
            raise RunnerError("a test record has no name")
        for assertion in record["assertions"]:
            if not isinstance(assertion["type"], str):
                raise RunnerError(f"test {record['name']!r} has an assertion without a type")
    counts = {
        "total": len(records),
        "pass": sum(1 for record in records if record["status"] == "pass"),
        "fail": sum(1 for record in records if record["status"] == "fail"),
        "skip": sum(1 for record in records if record["status"] == "skip"),
        "assertions": sum(len(record["assertions"]) for record in records),
    }
    if summary.get("finalized") is not True:
        raise RunnerError("results were not finalized before the app stopped")
    for key in ("total", "pass", "fail", "skip", "assertions"):
        if summary.get(key) != counts[key]:
            raise RunnerError(
                f"summary {key}={summary.get(key)!r} does not match records {counts[key]!r}"
            )
    if truncated:
        raise RunnerError("result payload was truncated by the shim")
    return summary, records


def run_one(test: dict, selection: dict, evidence_dir: Path, keep_temp: bool) -> dict:
    name = test["name"]
    vendor_path = ROOT / test["vendor"]
    vendor_text = vendor_path.read_text(encoding="utf-8")
    page, test_js = generated_page(test, vendor_text, selection)
    width = test["_viewport"]["width"]
    height = test["_viewport"]["height"]
    frames = int(selection.get("frames", 90))
    evidence_path = evidence_dir / f"{name}.json"
    screenshot = evidence_dir / f"{name}.png"
    evidence = {
        "format": "kestrel-wpt-evidence-v1",
        "name": name,
        "upstream": {
            "repo": selection["upstream"],
            "commit": selection["commit"],
            "commit_date": selection.get("commit_date"),
            "path": test["upstream_path"],
            "url": test["upstream_url"],
            "sha256": test["sha256"],
            "bytes": test.get("bytes"),
        },
        "vendor": {"path": test["vendor"], "sha256": sha256_file(vendor_path)},
        "host_sources": {
            source: sha256_file(ROOT / source)
            for source in HOST_SOURCES if (ROOT / source).is_file()
        },
        "harness": {
            "path": selection["harness"],
            "sha256": sha256_file(ROOT / selection["harness"]),
        },
        "selection_reason": test.get("reason"),
        "page": {
            "viewport": {"width": width, "height": height},
            "frames": frames,
            "deadline_ms": selection.get("deadline_ms", 1000),
            "html": page,
            "html_sha256": sha256_text(page),
            "test_js": test_js,
            "test_js_sha256": sha256_text(test_js),
        },
        "commands": {},
        "counts": {"total": 0, "pass": 0, "fail": 0, "skip": 0, "assertions": 0},
        "results": {"summary": None, "tests": []},
        "status": "error",
        "passed": False,
        "generated_at": datetime.now(timezone.utc).isoformat(timespec="seconds"),
    }

    holder = tempfile.mkdtemp(prefix=f"kui-wpt-{name}-") if keep_temp else tempfile.TemporaryDirectory(
        prefix=f"kui-wpt-{name}-"
    )
    work = Path(holder.name if hasattr(holder, "name") else holder)
    try:
        page_dir = work / "page"
        page_dir.mkdir(parents=True, exist_ok=True)
        (page_dir / "index.html").write_text(page, encoding="utf-8")
        (page_dir / "test.js").write_text(test_js, encoding="utf-8")
        shutil.copyfile(ROOT / selection["harness"], page_dir / "harness-shim.js")
        out = work / "out"
        convert_command = [
            sys.executable, display(CONVERTER), str(page_dir),
            "-o", str(out), "--width", str(width), "--height", str(height), "--live",
        ]
        converted = run(convert_command)
        evidence["commands"]["convert"] = {
            "argv": convert_command, "returncode": converted.returncode,
            "output": converted.stdout[-4000:],
        }
        if converted.returncode != 0:
            raise RunnerError(f"web2kui --live failed with {converted.returncode}: {converted.stdout[-2000:]}")
        report_path = out / "REPORT.md"
        evidence["converter_report"] = report_path.read_text(encoding="utf-8") if report_path.exists() else None
        build_command = [
            str(KESTREL), "build", *LINK_FLAGS, str(out / "app.kes"), "-o", str(out / "app"),
        ]
        built = run(build_command, env=dict(os.environ, LIBRARY_PATH=LIBRARY_PATH))
        evidence["commands"]["build"] = {
            "argv": build_command, "returncode": built.returncode, "output": built.stdout[-4000:],
        }
        if built.returncode != 0:
            raise RunnerError(f"kestrel build failed with {built.returncode}: {built.stdout[-2000:]}")
        tree_path = work / "tree.json"
        run_command = [str(out / "app")]
        run_env = dict(
            os.environ,
            KUI_HEADLESS="1",
            KUI_FRAMES=str(frames),
            KUI_TREE=str(tree_path),
            KUI_SNAPSHOT=str(screenshot),
        )
        ran = run(run_command, env=run_env)
        evidence["commands"]["run"] = {
            "argv": run_command, "returncode": ran.returncode, "output": ran.stdout[-4000:],
            "env": {"KUI_HEADLESS": "1", "KUI_FRAMES": str(frames),
                    "KUI_TREE": "tree.json", "KUI_SNAPSHOT": display(screenshot)},
        }
        if ran.returncode != 0:
            raise RunnerError(f"headless app failed with {ran.returncode}: {ran.stdout[-2000:]}")
        if not tree_path.exists():
            raise RunnerError("KUI_TREE output is missing")
        try:
            tree = json.loads(tree_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise RunnerError(f"KUI_TREE is not valid JSON: {exc}") from exc
        payload, chunks = collect_result_text(tree)
        evidence["tree"] = {
            "chunks": chunks,
            "text": payload,
            "snapshot": display(screenshot) if screenshot.exists() else None,
        }
        summary, records = parse_results(payload)
        evidence["results"] = {"summary": summary, "tests": records}
        evidence["counts"] = {
            "total": len(records),
            "pass": sum(1 for record in records if record["status"] == "pass"),
            "fail": sum(1 for record in records if record["status"] == "fail"),
            "skip": sum(1 for record in records if record["status"] == "skip"),
            "assertions": sum(len(record["assertions"]) for record in records),
        }
        if evidence["counts"]["fail"] > 0:
            evidence["status"] = "fail"
        elif evidence["counts"]["pass"] == 0:
            evidence["status"] = "skip"
        else:
            evidence["status"] = "pass"
        evidence["passed"] = evidence["status"] == "pass"
        return evidence
    except RunnerError as exc:
        evidence["error"] = {"stage": "run", "message": str(exc)}
        return evidence
    except Exception as exc:  # keep every failure auditable as evidence
        evidence["error"] = {
            "stage": "runner",
            "message": f"{type(exc).__name__}: {exc}",
        }
        return evidence
    finally:
        if isinstance(holder, tempfile.TemporaryDirectory):
            holder.cleanup()
        else:
            print(f"[wpt] kept temporary build at {work}", file=sys.stderr)


def summarize(evidence: dict, evidence_path: Path) -> str:
    counts = evidence.get("counts", {})
    if evidence.get("status") == "error":
        error = evidence.get("error", {}).get("message", "unknown error")
        return f"{evidence['name']}: ERROR ({error})"
    return (
        f"{evidence['name']}: {evidence['status'].upper()} "
        f"tests {counts.get('pass', 0)}/{counts.get('total', 0)} pass, "
        f"{counts.get('fail', 0)} fail, {counts.get('skip', 0)} skip, "
        f"{counts.get('assertions', 0)} assertions ({display(evidence_path)})"
    )


def check(selection: dict) -> int:
    problems: list[str] = []
    harness = ROOT / selection["harness"]
    if not harness.is_file():
        problems.append(f"harness is missing: {selection['harness']}")
    for test in selection["tests"]:
        try:
            text = (ROOT / test["vendor"]).read_text(encoding="utf-8")
            generated_page(test, text, selection)
        except (OSError, RunnerError) as exc:
            problems.append(f"{test['name']}: {exc}")
    result = {
        "selection": display(SELECTION),
        "commit": selection["commit"],
        "tests": [test["name"] for test in selection["tests"]],
        "problems": problems,
        "ok": not problems,
    }
    print(json.dumps(result, indent=2))
    return 0 if not problems else 2


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--test", action="append", default=[], metavar="NAME",
                        help="test name or upstream path; repeatable (default: every selected test)")
    parser.add_argument("--evidence", type=Path, default=EVIDENCE_DIR,
                        help="evidence directory (default: evidence/G18/wpt)")
    parser.add_argument("--check", action="store_true",
                        help="verify the pin and page generation without running")
    parser.add_argument("--keep-temp", action="store_true",
                        help="keep generated pages and builds, print their temp path")
    args = parser.parse_args()
    try:
        selection = load_selection()
    except RunnerError as exc:
        print(f"wpt_runner: {exc}", file=sys.stderr)
        return 2
    if args.check:
        return check(selection)
    if not KESTREL.exists():
        print(f"wpt_runner: kestrel compiler missing at {KESTREL}", file=sys.stderr)
        return 2
    selected = selection["tests"]
    if args.test:
        wanted = set(args.test)
        selected = [test for test in selected
                    if test["name"] in wanted or test["upstream_path"] in wanted]
        if not selected:
            print(f"wpt_runner: no selected test matches {sorted(wanted)}", file=sys.stderr)
            return 2
    args.evidence.mkdir(parents=True, exist_ok=True)
    summary = {"passed": True, "exit_code": 0, "files": {}}
    for test in selected:
        evidence = run_one(test, selection, args.evidence, args.keep_temp)
        evidence_path = args.evidence / f"{test['name']}.json"
        evidence_path.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
        summary["files"][test["name"]] = {
            "status": evidence.get("status"),
            "counts": evidence.get("counts"),
            "evidence": display(evidence_path),
            "upstream_url": test["upstream_url"],
        }
        print(f"[wpt] {summarize(evidence, evidence_path)}", file=sys.stderr)
        if evidence.get("status") == "error":
            summary["passed"] = False
            summary["exit_code"] = max(summary["exit_code"], 2)
        elif evidence.get("status") == "fail":
            summary["passed"] = False
            summary["exit_code"] = max(summary["exit_code"], 1)
    if summary["exit_code"] == 0:
        summary["passed"] = True
    print(json.dumps(summary, indent=2))
    return summary["exit_code"]


if __name__ == "__main__":
    raise SystemExit(main())
