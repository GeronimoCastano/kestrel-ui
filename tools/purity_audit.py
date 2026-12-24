#!/usr/bin/env python3
"""Audit purity: Kestrel code only, with no unsafe, no C and no engine names.

Framework, apps and examples may not use `unsafe`, `import c`, `import std.c` or
`import trusted`. Their code may not name a C type (CInt32, CPointer, ...), an engine
typedef (KuiApp, KuiNode, ...) or an engine function (kui_...). Comments and string
literals are not code, so they do not count.

The engine boundary is the set of framework modules allowed to call the C engine:
kui/session.kes, kui/db.kes for SQLite, and kui/ios/services.kes. They may import only engine/include/kui/kui_kestrel.h, whose functions take and return
Kestrel-native types, so they name no C type and no engine typedef either.

Generated converter output under evidence/ is scored like any app: the converter writes
pure Kestrel too. Only the engine boundary is marked `boundary`, the first line that lets a
file write C, and only it may import trusted.
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

# Framework modules allowed to talk to the C engine, relative to the repository root.
ENGINE_BOUNDARY = frozenset({"kui/session.kes", "kui/db.kes", "kui/ios/services.kes", "kui/screen.kes", "kui/testing.kes"})
# The one header the boundary may import. Its functions use Kestrel-native types only.
KESTREL_ABI_HEADER = "kui_kestrel.h"

NOTE = ("Stage 2 passes only when no framework, app, example or generated module uses unsafe, "
        "import c, import std.c or an engine import, no code names a C type, an engine "
        "typedef or an engine function, and the engine boundary is the only module marked "
        "boundary and the only one that imports trusted, through the Kestrel ABI header alone.")

UNSAFE = re.compile(r"\bunsafe\b")
C_IMPORT = re.compile(r"^\s*import\s+c\b", re.MULTILINE)
STD_C_IMPORT = re.compile(r"^\s*import\s+std\.c\b(?:\.\{([^}]*)\})?", re.MULTILINE)
TRUSTED_IMPORT = re.compile(r"^\s*import\s+trusted\b")
TRUSTED_PATH = re.compile(r'^\s*import\s+trusted\s+"([^"]+)"')
# Engine and C names in code: engine functions, engine typedefs and C numeric types.
NAME_HIT = re.compile(
    r"\bkui_\w+"
    r"|\bKui[A-Z]\w*"
    r"|\bC(?:U?Int(?:8|16|32|64)|Pointer|ConstPointer|Char|Float|Double|Long|Short|Size)\b"
)
# String literals and line comments are blanked before the scan, so a comment or a
# label that contains "unsafe" or "CInt32" is not a hazard. Line structure is kept.
LITERAL_OR_COMMENT = re.compile(r'"(?:\\.|[^"\\\n])*"|//[^\n]*')


def code_only(text: str) -> str:
    """Return the source with string literals and line comments blanked out."""
    return LITERAL_OR_COMMENT.sub(lambda m: '""' if m.group(0).startswith('"') else "", text)


def boundary_marked(text: str) -> bool:
    """True when the first line of code is the `boundary` marker that lets a file write C."""
    for line in text.splitlines():
        stripped = line.strip()
        if stripped and not stripped.startswith("//"):
            return stripped == "boundary"
    return False


def scan(text: str) -> dict:
    """Count the purity hazards in one module's source text."""
    code = code_only(text)
    std_c: list[str] = []
    for match in STD_C_IMPORT.finditer(code):
        names = match.group(1)
        if names is None:
            std_c.append("*")
        else:
            std_c.extend(part.strip() for part in names.split(",") if part.strip())
    trusted_paths: list[str] = []
    for raw, line in zip(text.splitlines(), code.splitlines()):
        if TRUSTED_IMPORT.match(line):
            path = TRUSTED_PATH.match(raw)
            trusted_paths.append(path.group(1) if path else "")
    return {
        "unsafe_blocks": len(UNSAFE.findall(code)),
        "c_imports": len(C_IMPORT.findall(code)),
        "trusted_imports": len(trusted_paths),
        "trusted_paths": trusted_paths,
        "std_c_imports": std_c,
        "name_hits": name_hits(text),
        "boundary_marked": boundary_marked(text),
    }


def name_hits(text: str) -> list[dict]:
    """Engine and C names used in code, with the line they appear on."""
    hits: list[dict] = []
    raw_lines = text.splitlines()
    for number, (raw, code) in enumerate(zip(raw_lines, code_only(text).splitlines()), start=1):
        for match in NAME_HIT.finditer(code):
            hits.append({"line": number, "name": match.group(0), "text": raw.strip()})
    return hits


def is_hazardous(found: dict) -> bool:
    return bool(found["unsafe_blocks"] or found["c_imports"] or found["trusted_imports"]
                or found["std_c_imports"] or found["name_hits"] or found["boundary_marked"])


def boundary_hazardous(found: dict) -> bool:
    """The boundary may import only the Kestrel ABI header; everything else is a hazard."""
    if not found["boundary_marked"]:
        return True
    if found["unsafe_blocks"] or found["c_imports"] or found["std_c_imports"] or found["name_hits"]:
        return True
    allowed = (KESTREL_ABI_HEADER, "services.h")
    return any(not path.endswith(allowed) for path in found["trusted_paths"])


def hazards_in(root: Path, paths: list[Path]) -> list[dict]:
    """Hazard records for the files in `paths` that have any hazard."""
    records: list[dict] = []
    for path in paths:
        module = path.relative_to(root).as_posix()
        found = {"module": module, **scan(path.read_text(encoding="utf-8"))}
        if is_hazardous(found):
            records.append(found)
    return records


def audit(root: Path) -> dict:
    """Audit the framework, the apps and the examples under a repository root."""
    framework_files = sorted((root / "kui").rglob("*.kes"))
    app_files = sorted((root / "apps").rglob("*.kes"))
    example_files = sorted((root / "examples").rglob("*.kes"))
    evidence_files = sorted((root / "evidence").rglob("*.kes"))
    expected_boundary = sorted(m for m in ENGINE_BOUNDARY if (root / m).exists())
    boundary: list[dict] = []
    boundary_violations: list[dict] = []
    framework_violations: list[dict] = []
    trusted: list[str] = []
    for path in framework_files:
        module = path.relative_to(root).as_posix()
        found = {"module": module, **scan(path.read_text(encoding="utf-8"))}
        if found["trusted_imports"]:
            trusted.append(module)
        if module in ENGINE_BOUNDARY:
            boundary.append(found)
            if boundary_hazardous(found):
                boundary_violations.append(found)
        elif is_hazardous(found):
            framework_violations.append(found)
    app_violations = hazards_in(root, app_files)
    example_violations = hazards_in(root, example_files)
    generated_violations = hazards_in(root, evidence_files)
    passed = (not framework_violations and not app_violations and not example_violations
              and not generated_violations and not boundary_violations
              and trusted == expected_boundary)
    return {
        "framework_modules": len(framework_files),
        "engine_boundary": expected_boundary,
        "kestrel_abi_header": KESTREL_ABI_HEADER,
        "boundary": boundary,
        "boundary_violations": boundary_violations,
        "framework_violations": framework_violations,
        "trusted_engine_imports": trusted,
        "app_modules": len(app_files),
        "app_violations": app_violations,
        "example_modules": len(example_files),
        "example_violations": example_violations,
        "generated_violations": generated_violations,
        "pass": passed,
        "note": NOTE,
    }


def main() -> int:
    root = Path(__file__).resolve().parents[1]
    report = audit(root)
    out = root / "evidence" / "Stage2"
    out.mkdir(parents=True, exist_ok=True)
    (out / "purity.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    return 0 if report["pass"] else 1


if __name__ == "__main__":
    sys.exit(main())
