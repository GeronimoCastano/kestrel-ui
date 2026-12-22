#!/usr/bin/env python3
"""Check the layout tree that a headless run of tests/kui/chart_layout.kes writes.

The empty chart must say "No data". In the short and low charts, each y label box must end above the
next label's top, so the labels never overlap.
"""
from __future__ import annotations

import json
import sys


def walk(nodes):
    for node in nodes:
        yield node
        yield from walk(node.get("children", []))


def check(path: str) -> list[str]:
    with open(path, encoding="utf-8") as handle:
        tree = json.load(handle)
    nodes = list(walk(tree["elements"]))
    failures = []
    if not any(n.get("key") == "empty/nodata" and n.get("text") == "No data" for n in nodes):
        failures.append("empty chart: no 'No data' message")
    for key in ("short", "low"):
        labels = sorted((n for n in nodes if n.get("key", "").startswith(f"{key}/y/")), key=lambda n: n["frame"][1])
        if len(labels) < 2:
            failures.append(f"{key} chart: fewer than two y labels")
            continue
        for upper, lower in zip(labels, labels[1:]):
            gap = lower["frame"][1] - upper["frame"][1]
            height = upper["frame"][3]
            if gap < height:
                failures.append(
                    f"{key} chart: y labels {upper['text']} and {lower['text']} overlap "
                    f"({gap:.1f} < {height:.1f} points)")
    return failures


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print("usage: check_chart_layout.py TREE.json", file=sys.stderr)
        return 2
    failures = check(argv[1])
    for line in failures:
        print(line)
    if failures:
        return 1
    print("chart layout passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
