"""Run an app with a live terminal inspector, or compare memoized and full frames."""
import argparse
from collections import deque
import json
import os
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time


def elements(nodes, depth=0):
    for node in nodes:
        yield depth, node
        yield from elements(node.get("children", []), depth + 1)


def metrics(line):
    return {name: float(value) for name, value in
            re.findall(r"\b(view|draw|layout|allocations|builds|hits)=([0-9.e+-]+)", line)}


def graph(values):
    high = max(values, default=0) or 1
    return "".join("▁▂▃▄▅▆▇█"[int(v * 7 / high)] for v in values)


def clean(text):
    return "".join(c if c.isprintable() else " " for c in text)


def display(tree, history, events, components, match):
    width, height = shutil.get_terminal_size((110, 30))
    lines = [f"Frame {tree.get('frame', '?')}   {tree.get('size')}   renderer allocation counts are cumulative"]
    for field in ("view", "draw", "layout", "allocations"):
        values = [frame[field] for frame in history]
        lines.append(f"{field:12} {values[-1]:7.2f}  {graph(values)}")
    lines.append("Components (rebuilt / nodes)   " + components)
    lines.extend(events)
    lines.append("Role           Key                 x, y, width, height       Text")
    for depth, node in elements(tree.get("elements", [])):
        name = node.get("key", "")
        label = node.get("label", node.get("text", ""))
        if match and match not in f"{name} {label}".lower():
            continue
        if not match and not name:
            continue
        bounds = ", ".join(str(round(x)) for x in node["frame"])
        lines.append(f"{node.get('role', ''):14} {name:19} {bounds:25} {label}")
    print("\033[H\033[2J" + "\n".join(clean(row)[:width] for row in lines[:height - 1]), flush=True)


def inspect(args, path):
    env = dict(os.environ, KUI_PROFILE="1", KUI_TRACE_EVENTS="1", KUI_INSPECT_TREE=str(path))
    events, history = deque(maxlen=6), deque(maxlen=60)
    tree = {}
    last = 0
    with subprocess.Popen(args.command, env=env, stderr=subprocess.PIPE, text=True, errors="replace") as app:
        for line in app.stderr:
            if line.startswith("event "):
                events.append(line.strip())
            elif line.startswith("frame view="):
                history.append(metrics(line))
                components = line.partition(" jobs=")[2].partition(" ")[2].strip()
            else:
                sys.stderr.write(line)
                continue
            if history and (time.monotonic() - last > .05 or events):
                try:
                    tree = json.loads(path.read_text())
                except (OSError, ValueError):
                    pass
                display(tree, history, events, components, args.match.lower())
                last = time.monotonic()
    return app.returncode


def compare(args):
    env = dict(os.environ, KUI_PROFILE="1", KUI_HEADLESS="1", KUI_FRAMES=str(args.compare))
    env.pop("KUI_INSPECT_TREE", None)
    if args.compare < 10:
        raise SystemExit("Use at least ten frames")
    for mode in ("full", "memo"):
        if mode == "full":
            env["KUI_NO_MEMO"] = "1"
        else:
            env.pop("KUI_NO_MEMO", None)
        run = subprocess.run(args.command, env=env, text=True, stderr=subprocess.PIPE)
        if run.returncode:
            sys.stderr.write(run.stderr)
            return run.returncode
        data = [metrics(line) for line in run.stderr.splitlines() if line.startswith("frame view=")][5:]
        if not data:
            raise SystemExit("No profile data after five warm-up frames")
        print(f"{mode:4}  {len(data)} frames   " + "   ".join(
            f"{k} {statistics.median(d[k] for d in data):.3f} ms" for k in ("view", "draw", "layout"))
            + f"   hits {sum(int(d['hits']) for d in data)}")
    return 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--match", default="", help="show matching keys and text")
    parser.add_argument("--compare", type=int, metavar="FRAMES", help="compare two headless runs")
    parser.add_argument("command", nargs="+", help="executable and arguments")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        sys.exit(compare(options) if options.compare else inspect(options, Path(folder) / "tree.json"))
