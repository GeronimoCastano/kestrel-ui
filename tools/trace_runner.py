#!/usr/bin/env python3
"""Run recorded interaction traces against live web2kui pages.

Each trace converts a page with ``web2kui.py --live``, builds the generated
Kestrel app, feeds ``KUI_SCRIPT`` input, and compares tree and pixel
assertions. Evidence lands in ``evidence/G18/traces/<name>.json``.
Each run uses a fixed 60 Hz clock, so transitions are sampled at the same frame on every machine.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parent / "web2kui"))

from live_counter import BUILD, KESTREL, run  # noqa: E402

TRACE_DIR = ROOT / "tests" / "traces"
EVIDENCE_DIR = ROOT / "evidence" / "G18" / "traces"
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
CHANNELS = {"red": 0, "green": 1, "blue": 2}
SCRIPT_TYPES = {"click", "pointer_down", "pointer_move", "pointer_up",
                "text", "key", "scroll", "wait", "resize"}
# The engine reads frame n as n * KUI_FRAME_MS when that variable is set. Without it, the clock
# follows wall time, and a 200 ms transition read after six frames lands at a different point on
# each run.
FRAME_MS = 16.6667


class TraceError(Exception):
    """A trace file or its evidence could not be processed."""


def display(path: Path) -> str:
    """Return a repository-relative path when possible."""
    try:
        return path.relative_to(ROOT).as_posix()
    except ValueError:
        return str(path)


def convert(page: str, out: Path, width: int, height: int):
    return run(
        [
            sys.executable,
            display(CONVERTER),
            page,
            "-o", str(out),
            "--width", str(width),
            "--height", str(height),
            "--live",
        ]
    )


def build(out: Path):
    env = dict(os.environ, LIBRARY_PATH=LIBRARY_PATH)
    return run(
        [str(KESTREL), "build", *LINK_FLAGS, str(out / "app.kes"), "-o", str(out / "app")],
        env=env,
    )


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


def find_node(nodes: list[dict], key: str) -> dict | None:
    for node in nodes:
        if node.get("key") == key:
            return node
    return None


def validate_assertion(assertion: dict, where: str) -> None:
    if not isinstance(assertion, dict):
        raise TraceError(f"{where}: assertion must be an object")
    kind = assertion.get("kind")
    if kind not in {"text", "text_contains", "width", "visual_frame", "visual_width", "focused", "pixel"}:
        raise TraceError(f"{where}: unknown assertion kind {kind!r}")
    if kind in {"text", "text_contains", "width", "visual_frame", "visual_width", "focused"}:
        if not isinstance(assertion.get("key"), str) or not assertion["key"]:
            raise TraceError(f"{where}: {kind} needs a key")
    if kind == "text":
        if not isinstance(assertion.get("equals"), str):
            raise TraceError(f"{where}: text needs a string equals")
    elif kind == "text_contains":
        values = assertion.get("values")
        if not isinstance(values, list) or not values or not all(isinstance(v, str) for v in values):
            raise TraceError(f"{where}: text_contains needs a non-empty string list")
    elif kind == "width":
        if not any(k in assertion for k in ("equals", "greater_than", "less_than", "min", "max")):
            raise TraceError(f"{where}: width needs equals, greater_than, less_than, min or max")
        for field in ("equals", "greater_than", "less_than", "min", "max", "tolerance"):
            if field in assertion and not isinstance(assertion[field], (int, float)):
                raise TraceError(f"{where}: width {field} must be a number")
    elif kind == "visual_width":
        if not any(k in assertion for k in ("equals", "greater_than", "less_than", "min", "max")):
            raise TraceError(f"{where}: visual_width needs equals, greater_than, less_than, min or max")
        for field in ("equals", "greater_than", "less_than", "min", "max", "tolerance"):
            if field in assertion and not isinstance(assertion[field], (int, float)):
                raise TraceError(f"{where}: visual_width {field} must be a number")
    elif kind == "visual_frame":
        equals = assertion.get("equals")
        if not isinstance(equals, list) or len(equals) != 4 or not all(
                isinstance(value, (int, float)) for value in equals):
            raise TraceError(f"{where}: visual_frame needs four numeric equals values")
        tolerance = assertion.get("tolerance", 0.5)
        if not isinstance(tolerance, (int, float)) or tolerance < 0:
            raise TraceError(f"{where}: visual_frame tolerance must be non-negative")
    elif kind == "focused":
        if not isinstance(assertion.get("equals"), bool):
            raise TraceError(f"{where}: focused needs a boolean equals")
    elif kind == "pixel":
        for field in ("x", "y"):
            if not isinstance(assertion.get(field), int):
                raise TraceError(f"{where}: pixel needs an integer {field}")
        if assertion.get("channel") not in CHANNELS:
            raise TraceError(f"{where}: pixel channel must be red, green or blue")
        if assertion.get("op") not in {">", ">=", "<", "<=", "==", "!="}:
            raise TraceError(f"{where}: pixel op must be >, >=, <, <=, == or !=")
        has_value = isinstance(assertion.get("value"), (int, float))
        has_relative = assertion.get("other_channel") in CHANNELS
        if has_value == has_relative:
            raise TraceError(f"{where}: pixel needs either value or other_channel")
        if has_relative and "offset" in assertion and not isinstance(assertion["offset"], (int, float)):
            raise TraceError(f"{where}: pixel offset must be a number")


def validate_trace(trace: dict, path: Path) -> None:
    if not isinstance(trace.get("name"), str) or not trace["name"]:
        raise TraceError(f"{display(path)}: name is required")
    if not all(c.isalnum() or c in "._-" for c in trace["name"]):
        raise TraceError(f"{display(path)}: name must contain only letters, digits, dot, dash or underscore")
    if not isinstance(trace.get("page"), str) or not trace["page"]:
        raise TraceError(f"{display(path)}: page is required")
    for field in ("width", "height"):
        if not isinstance(trace.get(field), int) or trace[field] < 1:
            raise TraceError(f"{display(path)}: {field} must be a positive integer")
    runs = trace.get("runs")
    if not isinstance(runs, list) or not runs:
        raise TraceError(f"{display(path)}: at least one run is required")
    for index, spec in enumerate(runs):
        where = f"{display(path)}: runs[{index}]"
        if not isinstance(spec.get("name"), str) or not spec["name"]:
            raise TraceError(f"{where}: name is required")
        if not isinstance(spec.get("frames"), int) or spec["frames"] < 1:
            raise TraceError(f"{where}: frames must be a positive integer")
        if spec["frames"] > 99999:
            raise TraceError(f"{where}: frames must be below 100000")
        if not isinstance(spec.get("script"), list) or not spec["script"]:
            raise TraceError(f"{where}: script must be a non-empty list")
        engine_events = 0
        for e_index, event in enumerate(spec["script"]):
            if not isinstance(event, dict) or not isinstance(event.get("type"), str):
                raise TraceError(f"{where}.script[{e_index}]: event needs a string type")
            if event["type"] not in SCRIPT_TYPES:
                raise TraceError(
                    f"{where}.script[{e_index}]: unknown type {event['type']!r}")
            engine_events += 2 if event["type"] == "click" else 1
        if engine_events > 256:
            raise TraceError(f"{where}: script expands past the 256 event engine limit")
        if not isinstance(spec.get("snapshot"), bool):
            raise TraceError(f"{where}: snapshot must be true or false")
        assertions = spec.get("assertions")
        if not isinstance(assertions, list) or not assertions:
            raise TraceError(f"{where}: assertions must be a non-empty list")
        for a_index, assertion in enumerate(assertions):
            validate_assertion(assertion, f"{where}.assertions[{a_index}]")
        for pixel in (a for a in assertions if a["kind"] == "pixel"):
            if not spec["snapshot"]:
                raise TraceError(f"{where}: pixel assertions need snapshot true")


def expected_of(assertion: dict):
    kind = assertion["kind"]
    if kind == "text_contains":
        return {"values": assertion["values"]}
    if kind == "width":
        return {k: assertion[k] for k in ("equals", "tolerance", "greater_than",
                                          "less_than", "min", "max") if k in assertion}
    if kind == "visual_width":
        return {k: assertion[k] for k in ("equals", "tolerance", "greater_than",
                                          "less_than", "min", "max") if k in assertion}
    if kind == "visual_frame":
        return {"equals": assertion["equals"], "tolerance": assertion.get("tolerance", 0.5)}
    if kind == "pixel":
        expected = {"channel": assertion["channel"], "op": assertion["op"]}
        if "value" in assertion:
            expected["value"] = assertion["value"]
        else:
            expected["other_channel"] = assertion["other_channel"]
            expected["offset"] = assertion.get("offset", 0)
        return expected
    return {"equals": assertion["equals"]}


def compare_number(observed: float, assertion: dict) -> bool:
    if "equals" in assertion:
        tolerance = float(assertion.get("tolerance", 0.0))
        if abs(float(observed) - float(assertion["equals"])) > tolerance:
            return False
    if "greater_than" in assertion and not observed > assertion["greater_than"]:
        return False
    if "less_than" in assertion and not observed < assertion["less_than"]:
        return False
    if "min" in assertion and not observed >= assertion["min"]:
        return False
    if "max" in assertion and not observed <= assertion["max"]:
        return False
    return True


def compare_pixel(rgb: list[int], assertion: dict) -> bool:
    left = rgb[CHANNELS[assertion["channel"]]]
    if "value" in assertion:
        right = assertion["value"]
    else:
        right = rgb[CHANNELS[assertion["other_channel"]]] + assertion.get("offset", 0)
    op = assertion["op"]
    if op == ">":
        return left > right
    if op == ">=":
        return left >= right
    if op == "<":
        return left < right
    if op == "<=":
        return left <= right
    if op == "==":
        return left == right
    return left != right


def evaluate_run(app: Path, spec: dict, trace_name: str, evidence_dir: Path, tmp: Path) -> dict:
    name = spec["name"]
    script_path = tmp / f"{name}.jsonl"
    tree_path = tmp / f"{name}-tree.json"
    screenshot = evidence_dir / f"{trace_name}-{name}.png"
    tree_path.unlink(missing_ok=True)
    screenshot.unlink(missing_ok=True)
    script_path.write_text(
        "".join(json.dumps(event, separators=(",", ":")) + "\n" for event in spec["script"]),
        encoding="utf-8",
    )
    env = dict(
        os.environ,
        KUI_HEADLESS="1",
        KUI_FRAMES=str(spec["frames"]),
        KUI_SCRIPT=str(script_path),
        KUI_TREE=str(tree_path),
        KUI_FRAME_MS=str(FRAME_MS),
    )
    if spec["snapshot"]:
        env["KUI_SNAPSHOT"] = str(screenshot)
    record = {
        "name": name,
        "input": {
            "script": spec["script"],
            "script_jsonl": script_path.read_text(encoding="utf-8"),
            "frames": spec["frames"],
            "frame_ms": FRAME_MS,
            "snapshot": display(screenshot) if spec["snapshot"] else None,
        },
        "observed": {"text": {}, "width": {}, "visual_width": {}, "visual_frame": {}, "focused": {}, "pixels": {}},
        "expected": [expected_of(a) for a in spec["assertions"]],
        "assertions": [],
        "passed": False,
    }
    proc = run([str(app)], env=env)
    if proc.returncode != 0:
        record["error"] = {
            "stage": "run",
            "returncode": proc.returncode,
            "output": proc.stdout,
        }
        return record
    if not tree_path.exists():
        record["error"] = {"stage": "run", "message": "KUI_TREE output is missing",
                           "output": proc.stdout}
        return record
    try:
        tree = json.loads(tree_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        record["error"] = {"stage": "tree", "message": str(exc)}
        return record
    nodes = flatten(tree)
    image = None
    if any(a["kind"] == "pixel" for a in spec["assertions"]):
        try:
            from PIL import Image

            with Image.open(screenshot) as opened:
                image = opened.convert("RGB")
        except Exception as exc:  # Pillow is optional; report, do not crash evidence.
            record["error"] = {"stage": "screenshot", "message": str(exc)}
    failures = 0
    for assertion in spec["assertions"]:
        kind = assertion["kind"]
        item = {
            "assertion": assertion,
            "expected": expected_of(assertion),
            "observed": None,
            "passed": False,
        }
        node = find_node(nodes, assertion["key"]) if "key" in assertion else None
        if "key" in assertion and node is None:
            item["error"] = f"node {assertion['key']!r} not found"
        elif kind == "text":
            observed = node.get("text")
            record["observed"]["text"][assertion["key"]] = observed
            item["observed"] = observed
            item["passed"] = observed == assertion["equals"]
        elif kind == "text_contains":
            observed = node.get("text")
            record["observed"]["text"][assertion["key"]] = observed
            item["observed"] = observed
            item["passed"] = isinstance(observed, str) and all(
                value in observed for value in assertion["values"]
            )
        elif kind == "width":
            observed = node.get("frame", [0, 0, 0, 0])[2]
            record["observed"]["width"][assertion["key"]] = observed
            item["observed"] = observed
            item["passed"] = compare_number(float(observed), assertion)
        elif kind == "visual_width":
            frame = node.get("visualFrame", node.get("frame", [0, 0, 0, 0]))
            observed = frame[2] if isinstance(frame, list) and len(frame) == 4 else 0.0
            record["observed"]["visual_width"][assertion["key"]] = observed
            item["observed"] = observed
            item["passed"] = compare_number(float(observed), assertion)
        elif kind == "visual_frame":
            observed = node.get("visualFrame", node.get("frame", [0, 0, 0, 0]))
            record["observed"]["visual_frame"][assertion["key"]] = observed
            tolerance = float(assertion.get("tolerance", 0.5))
            item["observed"] = observed
            item["passed"] = (isinstance(observed, list) and len(observed) == 4 and
                              all(abs(float(a) - float(b)) <= tolerance
                                  for a, b in zip(observed, assertion["equals"])))
        elif kind == "focused":
            observed = bool(node.get("focused", False))
            record["observed"]["focused"][assertion["key"]] = observed
            item["observed"] = observed
            item["passed"] = observed == assertion["equals"]
        elif kind == "pixel":
            coordinate = f"{assertion['x']},{assertion['y']}"
            if image is None:
                item["error"] = "screenshot is unavailable"
            elif not (0 <= assertion["x"] < image.width and 0 <= assertion["y"] < image.height):
                item["error"] = (
                    f"pixel {coordinate} falls outside {image.width}x{image.height}"
                )
            else:
                rgb = list(image.getpixel((assertion["x"], assertion["y"])))
                record["observed"]["pixels"][coordinate] = rgb
                item["observed"] = {
                    "rgb": rgb,
                    "value": rgb[CHANNELS[assertion["channel"]]],
                }
                item["passed"] = compare_pixel(rgb, assertion)
        if not item["passed"]:
            failures += 1
        record["assertions"].append(item)
    record["passed"] = failures == 0 and "error" not in record
    return record


def run_trace(path: Path, evidence_dir: Path, keep_temp: bool) -> dict:
    try:
        trace = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise TraceError(f"{display(path)}: cannot read trace: {exc}") from exc
    validate_trace(trace, path)
    name = trace["name"]
    evidence = {
        "name": name,
        "trace": display(path),
        "page": trace["page"],
        "viewport": {"width": trace["width"], "height": trace["height"]},
        "frame_ms": FRAME_MS,
        "generated_at": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "runs": [],
        "passed": False,
    }
    temp_holder = (
        tempfile.mkdtemp(prefix=f"kui-trace-{name}-")
        if keep_temp
        else tempfile.TemporaryDirectory(prefix=f"kui-trace-{name}-")
    )
    tmp = Path(temp_holder.name if hasattr(temp_holder, "name") else temp_holder)
    try:
        out = tmp / "out"
        converted = convert(trace["page"], out, trace["width"], trace["height"])
        if converted.returncode != 0:
            evidence["error"] = {
                "stage": "convert",
                "returncode": converted.returncode,
                "output": converted.stdout,
            }
            return evidence
        built = build(out)
        if built.returncode != 0:
            evidence["error"] = {
                "stage": "build",
                "returncode": built.returncode,
                "output": built.stdout,
            }
            return evidence
        for spec in trace["runs"]:
            evidence["runs"].append(evaluate_run(out / "app", spec, name, evidence_dir, tmp))
        evidence["passed"] = all(run_record["passed"] for run_record in evidence["runs"])
        return evidence
    finally:
        if isinstance(temp_holder, tempfile.TemporaryDirectory):
            temp_holder.cleanup()
        else:
            print(f"[trace] kept temporary build at {tmp}", file=sys.stderr)


def resolve_traces(values: list[str]) -> list[Path]:
    if not values:
        return sorted(TRACE_DIR.glob("*.json"))
    paths: list[Path] = []
    for value in values:
        candidate = Path(value)
        if not candidate.is_absolute():
            local = TRACE_DIR / (value if value.endswith(".json") else f"{value}.json")
            if local.exists():
                candidate = local
            elif (ROOT / value).exists():
                candidate = ROOT / value
        if not candidate.exists():
            raise TraceError(f"trace not found: {value}")
        paths.append(candidate)
    return paths


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trace", action="append", default=[], metavar="NAME",
                        help="trace name or path; repeatable (default: every trace)")
    parser.add_argument("--evidence", type=Path, default=EVIDENCE_DIR,
                        help="evidence directory (default: evidence/G18/traces)")
    parser.add_argument("--keep-temp", action="store_true",
                        help="keep converted builds and print their temp path")
    parser.add_argument("--list", action="store_true", help="list trace names and exit")
    args = parser.parse_args()
    try:
        paths = resolve_traces(args.trace)
    except TraceError as exc:
        print(f"trace_runner: {exc}", file=sys.stderr)
        return 2
    if args.list:
        for path in paths:
            print(path.stem)
        return 0
    if not paths:
        print(f"trace_runner: no traces in {display(TRACE_DIR)}", file=sys.stderr)
        return 2
    if not KESTREL.exists():
        print(f"trace_runner: kestrel compiler missing at {KESTREL}", file=sys.stderr)
        return 2
    args.evidence.mkdir(parents=True, exist_ok=True)
    summary: dict[str, dict] = {}
    failed = False
    for path in paths:
        try:
            evidence = run_trace(path, args.evidence, args.keep_temp)
        except TraceError as exc:
            print(f"trace_runner: {exc}", file=sys.stderr)
            return 2
        name = evidence["name"]
        evidence_path = args.evidence / f"{name}.json"
        evidence_path.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")
        summary[name] = {
            "passed": bool(evidence["passed"]),
            "evidence": display(evidence_path),
        }
        if not evidence["passed"]:
            failed = True
            print(f"[trace] {name}: FAIL ({display(evidence_path)})", file=sys.stderr)
            if "error" in evidence:
                print(f"[trace] {name}: {evidence['error']}", file=sys.stderr)
            for run_record in evidence["runs"]:
                for item in run_record["assertions"]:
                    if not item["passed"]:
                        print(
                            f"[trace] {name}/{run_record['name']}: "
                            f"{json.dumps(item['assertion'])} expected "
                            f"{json.dumps(item['expected'])} observed "
                            f"{json.dumps(item['observed'])}",
                            file=sys.stderr,
                        )
        else:
            print(f"[trace] {name}: ok", file=sys.stderr)
    print(json.dumps({"passed": not failed, "traces": summary}, indent=2))
    return 0 if not failed else 1


if __name__ == "__main__":
    raise SystemExit(main())
