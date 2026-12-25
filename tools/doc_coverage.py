#!/usr/bin/env python3
"""Report the public Kestrel UI declarations whose source doc block is missing.

The compiler's `kestrel doc` output is the source of truth for what is public and
for the rendered prose. A section that only has the generated `| Parameter | Type |`
table has no source documentation. Class and record members are listed from the
signature block because `kestrel doc` only emits a member subsection after it
has a doc block.
"""
from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SECTION = re.compile(r"^(#{2,6}) `([^`]*)`\s*$")


def compiler() -> str:
    candidate = os.environ.get("KESTREL_BIN")
    if candidate:
        return candidate
    sibling = ROOT.parent / "kestrel" / "target" / "release" / "kestrel"
    return str(sibling) if sibling.exists() else "kestrel"


def render() -> dict[str, str]:
    with tempfile.TemporaryDirectory(prefix="kui-doc-coverage-") as temp:
        run = subprocess.run(
            [compiler(), "doc", "kui", "--out", temp, "--root", str(ROOT)],
            cwd=ROOT, capture_output=True, text=True,
        )
        if run.returncode != 0:
            sys.stderr.write(run.stderr)
            raise SystemExit(run.returncode)
        return {path.stem: path.read_text(encoding="utf-8")
                for path in sorted(Path(temp).glob("*.md"))}


def sections(text: str):
    """Yield (level, name, block, prose, body) for every section in one doc page."""
    lines = text.splitlines()
    heads = [(i, len(m.group(1)), m.group(2)) for i, line in enumerate(lines)
             if (m := SECTION.match(line))]
    for start, level, name in heads:
        end = len(lines)
        for i in range(start + 1, len(lines)):
            m = SECTION.match(lines[i])
            if m and len(m.group(1)) <= level:
                end = i
                break
        body = lines[start + 1:end]
        block = ""
        prose = ""
        if "```kestrel" in body:
            opening = body.index("```kestrel")
            closing = next((i for i in range(opening + 1, len(body)) if body[i].strip() == "```"), None)
            if closing is not None:
                block = "\n".join(body[opening + 1:closing])
                prose = "\n".join(body[closing + 1:]).strip()
        yield level, name, block, prose, "\n".join(body)


def meaningful(prose: str) -> bool:
    """Whether the prose says anything beyond the automatic parameter table."""
    lines = [line for line in prose.splitlines() if line.strip()]
    if lines and lines[0].strip() == "| Parameter | Type |":
        lines = lines[2:]
        while lines and lines[0].lstrip().startswith("|"):
            lines = lines[1:]
    return bool(lines)


def member_names(block: str, kind: str) -> list[str]:
    """Public fields, methods and constructors in a class or record block."""
    names: list[str] = []
    if kind == "record":
        header = block.splitlines()[0] if block else ""
        match = re.search(r"\((.*)\)\s*$", header)
        if match:
            # The comma in a field of type `(page : Int, pages : Int) -> Node` ends no field.
            fields, nested = match.group(1), 1
            while nested:
                fields, nested = re.subn(r"\([^()]*\)|\[[^\[\]]*\]", "", fields)
            for part in fields.split(","):
                part = part.strip()
                if part:
                    names.append(part.split(":", 1)[0].strip())
    for line in block.splitlines()[1:]:
        stripped = line.strip()
        if not stripped.startswith("public ") and not stripped.startswith("new("):
            continue
        m = re.search(r"\bfunction\s+([A-Za-z_][A-Za-z0-9_]*)", stripped)
        if m:
            names.append(m.group(1))
        elif stripped.startswith("new("):
            names.append("new")
        else:
            m = re.match(r"public\s+(?:var|final|const)\s+([A-Za-z_][A-Za-z0-9_]*)", stripped)
            if m:
                names.append(m.group(1))
    return names


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", action="store_true", help="print a JSON report")
    args = parser.parse_args()
    pages = render()
    missing: list[str] = []
    undocumented_params: list[str] = []
    member_gaps: list[str] = []
    total = 0
    documented = 0
    for module, text in pages.items():
        for level, name, block, prose, body in sections(text):
            if level != 2:
                continue
            total += 1
            if meaningful(prose):
                documented += 1
                if "| Parameter | Type |" in prose:
                    undocumented_params.append(f"{module}: {name}")
            else:
                missing.append(f"{module}: {name}")
            kind = "record" if re.search(r"\brecord\b", block.splitlines()[0] if block else "") else "class"
            if block and ("class " in block.splitlines()[0] or "record " in block.splitlines()[0]):
                children = {n for l, n, _, _, _ in sections(body) if l > level}
                for member in member_names(block, kind):
                    total += 1
                    heading = "new" if member == "new" else member
                    if heading in children or (member == "new" and "" in children):
                        documented += 1
                    else:
                        member_gaps.append(f"{module}: {name}.{member}")
    report = {
        "declarations": total,
        "documented": documented,
        "missing_abstract": missing,
        "missing_parameter_table": undocumented_params,
        "missing_member": member_gaps,
        "coverage": round(100.0 * documented / total, 1) if total else 100.0,
    }
    if args.json:
        import json
        print(json.dumps(report, indent=2))
    else:
        print(f"{documented}/{total} public declarations documented ({report['coverage']}%)")
        for title, rows in (("Missing abstract", missing),
                            ("Auto parameter table only", undocumented_params),
                            ("Missing member doc", member_gaps)):
            if rows:
                print(f"\n{title} ({len(rows)}):")
                for row in rows[:40]:
                    print("  " + row)
                if len(rows) > 40:
                    print(f"  ... and {len(rows) - 40} more")
    return 0 if documented == total and not undocumented_params and not member_gaps else 1


if __name__ == "__main__":
    raise SystemExit(main())
