#!/usr/bin/env python3
"""Generate the Kestrel-shaped engine ABI from the engine's C headers.

Writes engine/include/kui/kui_kestrel.h and, in engine/src, kestrel_abi_internal.h
(declarations shared by the sources), kestrel_abi.c (handles and the registry) and one
kestrel_abi_<source>.c per engine source file that defines an exposed function. Every
function in the ABI takes and returns only types that Kestrel code can use without
naming C: double for numbers and handles, bool, String (const char *), Array[double] for
a const double pointer with its int count, and void. A const pointer to a struct in
FLATTENED_STRUCTS crosses as one double per member. Kestrel
programs import the header and never name a C type, so the conversions from Kestrel
values to C integers and handles happen here, in one reviewed place.

Each wrapper sits in the file of the engine source that defines the function it calls.
A program therefore links exactly the engine objects it calls, as hand-written calls
would. Wrappers for QuickJS, SQLite or any other optional subsystem do not pull that
subsystem into programs that never call it. The shared registry never names a function
from another subsystem: the JS wrappers install a destroy hook instead.

Encodings, each exact in a double:
- KuiApp and KuiDb values are small whole numbers, so they pass through unchanged.
- KuiNode values are (generation << 32) | (index + 1). They travel as
  (generation << 16) | (index + 1). KUI_MAX_NODES is 8192, so the index always fits
  in 16 bits, and generations stay below 2^37, so every handle is below 2^53.
- DOM, DOM node and JS pointers travel as registry ids. An id names a slot and the
  generation that filled it, so a stale id is refused instead of dereferenced.

Run `python3 tools/kestrel_abi.py` to rewrite the files. `--check` exits 1 when the
committed files differ from what the headers produce, or when a generated file is
no longer produced.
"""
from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER_DIR = ROOT / "engine" / "include" / "kui"
SOURCE_DIR = ROOT / "engine" / "src"
SOURCE_HEADERS = ("kui.h", "kui_dom.h", "kui_js.h")
OUT_HEADER = HEADER_DIR / "kui_kestrel.h"
OUT_INTERNAL = SOURCE_DIR / "kestrel_abi_internal.h"
OUT_CORE = SOURCE_DIR / "kestrel_abi.c"

RAW_VALUE = "raw handle value; Kestrel code receives handles, not numbers"
SKIP_BY_NAME = {
    "kui_app_from_value": RAW_VALUE,
    "kui_db_from_value": RAW_VALUE,
    "kui_node_from_value": RAW_VALUE,
    "kui_node_value": RAW_VALUE,
}
REGISTRY = {"KuiDom *": "KKIMPL_DOM", "KuiDomNode *": "KKIMPL_DOM_NODE", "KuiJs *": "KKIMPL_JS"}
INTEGER_HELPER = {
    "int": "kkimpl_int_in",
    "uint32_t": "kkimpl_uint32_in",
    "unsigned int": "kkimpl_uint32_in",
}
# Structs passed by const pointer that cross the ABI one member at a time. Each member
# becomes one double, in declaration order, and the wrapper rebuilds the struct from them.
# Only structs whose members are all numbers qualify, so Kestrel code names no C type and
# the C function only reads the struct.
FLATTENED_STRUCTS = {"KuiTextSpan"}
# Destroy functions release their registry slot. DOM destruction also releases the
# nodes and JS objects that it owns.
LIFECYCLE = {"kui_dom_destroy", "kui_js_destroy"}

COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
PREPROCESSOR = re.compile(r"^[ \t]*#[^\n]*", re.M)
PROTOTYPE = re.compile(r"^(?P<ret>[^()]*?)\s*\b(?P<name>kui_\w+)\s*\((?P<params>[^;]*)\)$", re.S)
NAMED_PARAM = re.compile(r"^(?P<type>.*?[\s*])(?P<name>[A-Za-z_]\w*)$")
# A definition starts a line with its return type, so calls inside bodies never match.
DEFINITION = re.compile(r"^[A-Za-z_][\w \t*]*?\b(?P<name>kui_\w+)\s*\([^;{}]*\)\s*\{", re.M)

INTERNAL_HEADER = """\
/* Shared declarations for the generated ABI sources. Not part of the Kestrel ABI. */
#ifndef KESTREL_ABI_INTERNAL_H
#define KESTREL_ABI_INTERNAL_H

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kui/kui.h"
#include "kui/kui_dom.h"
#include "kui/kui_js.h"

enum { KKIMPL_FREE = 0, KKIMPL_DOM = 1, KKIMPL_DOM_NODE = 2, KKIMPL_JS = 3 };

double kkimpl_register(void *pointer, int kind, double owner);
void *kkimpl_lookup(double id, int kind);
void kkimpl_free(double id);
void kkimpl_release_owned(double owner);
void kkimpl_set_js_destroy(void (*destroy)(KuiJs *));
int64_t kkimpl_handle_in(double value);
double kkimpl_handle_out(int64_t value);
KuiNode kkimpl_node_in(double value);
double kkimpl_node_out(KuiNode node);
int kkimpl_int_in(double value);
uint32_t kkimpl_uint32_in(double value);

#endif /* KESTREL_ABI_INTERNAL_H */
"""

CORE_HELPERS = """\
#include <stdlib.h>
#include <string.h>

/* Handle encodings. kui_kestrel.h describes them; these helpers convert both ways. */

#define KKIMPL_SLOTS 65535u
#define KKIMPL_SLOT_BASE 65536u
#define KKIMPL_GENERATION_LIMIT (1ull << 36)
#define KKIMPL_DOUBLE_LIMIT 9007199254740992.0

typedef struct {
    void *pointer;
    double owner;
    uint64_t generation;
    int kind;
} kkimpl_slot;

/* Grown as handles are registered, up to KKIMPL_SLOTS (the handle encoding's limit). */
static kkimpl_slot *kkimpl_slots = NULL;
static uint32_t kkimpl_capacity = 0;
static uint64_t kkimpl_generation;

/* The JS wrappers install this hook. Destroying a DOM then destroys the JS objects it
 * owns, without the core code naming a JS function. */
static void (*kkimpl_js_destroy_hook)(KuiJs *) = NULL;

void kkimpl_set_js_destroy(void (*destroy)(KuiJs *)) {
    kkimpl_js_destroy_hook = destroy;
}

static int kkimpl_whole(double value, uint64_t *out) {
    if (!(value >= 0.0 && value < KKIMPL_DOUBLE_LIMIT)) {
        return 0;
    }
    if ((double)(uint64_t)value != value) {
        return 0;
    }
    *out = (uint64_t)value;
    return 1;
}

double kkimpl_register(void *pointer, int kind, double owner) {
    if (pointer == NULL || kkimpl_generation + 1u >= KKIMPL_GENERATION_LIMIT) {
        return 0.0;
    }
    uint32_t i = 0;
    while (i < kkimpl_capacity && kkimpl_slots[i].kind != KKIMPL_FREE) {
        i++;
    }
    if (i == kkimpl_capacity && kkimpl_capacity < KKIMPL_SLOTS) {
        uint32_t grown = kkimpl_capacity == 0u ? 64u : kkimpl_capacity * 2u;
        if (grown > KKIMPL_SLOTS) {
            grown = KKIMPL_SLOTS;
        }
        kkimpl_slot *slots = realloc(kkimpl_slots, (size_t)grown * sizeof(*slots));
        if (slots == NULL) {
            return 0.0;
        }
        memset(slots + kkimpl_capacity, 0, (size_t)(grown - kkimpl_capacity) * sizeof(*slots));
        kkimpl_slots = slots;
        kkimpl_capacity = grown;
    }
    {
        if (i < kkimpl_capacity) {
            kkimpl_generation++;
            kkimpl_slots[i].pointer = pointer;
            kkimpl_slots[i].owner = owner;
            kkimpl_slots[i].generation = kkimpl_generation;
            kkimpl_slots[i].kind = kind;
            return (double)(kkimpl_generation * KKIMPL_SLOT_BASE + (i + 1u));
        }
    }
    return 0.0;
}

void *kkimpl_lookup(double id, int kind) {
    uint64_t value = 0;
    if (!kkimpl_whole(id, &value)) {
        return NULL;
    }
    uint64_t slot = value % KKIMPL_SLOT_BASE;
    if (slot == 0u || slot > kkimpl_capacity) {
        return NULL;
    }
    kkimpl_slot *entry = &kkimpl_slots[slot - 1u];
    if (entry->kind != kind || entry->generation != value / KKIMPL_SLOT_BASE) {
        return NULL;
    }
    return entry->pointer;
}

void kkimpl_free(double id) {
    uint64_t value = 0;
    if (!kkimpl_whole(id, &value)) {
        return;
    }
    uint64_t slot = value % KKIMPL_SLOT_BASE;
    if (slot == 0u || slot > kkimpl_capacity) {
        return;
    }
    kkimpl_slot *entry = &kkimpl_slots[slot - 1u];
    if (entry->kind != KKIMPL_FREE && entry->generation == value / KKIMPL_SLOT_BASE) {
        entry->pointer = NULL;
        entry->owner = 0.0;
        entry->kind = KKIMPL_FREE;
    }
}

void kkimpl_release_owned(double owner) {
    for (uint32_t i = 0; i < kkimpl_capacity; i++) {
        kkimpl_slot *entry = &kkimpl_slots[i];
        if (entry->kind == KKIMPL_FREE || entry->owner != owner) {
            continue;
        }
        if (entry->kind == KKIMPL_JS && kkimpl_js_destroy_hook != NULL) {
            kkimpl_js_destroy_hook((KuiJs *)entry->pointer);
        }
        entry->pointer = NULL;
        entry->owner = 0.0;
        entry->kind = KKIMPL_FREE;
    }
}

int64_t kkimpl_handle_in(double value) {
    uint64_t whole = 0;
    return kkimpl_whole(value, &whole) ? (int64_t)whole : 0;
}

double kkimpl_handle_out(int64_t value) {
    if (value <= 0 || (double)value >= KKIMPL_DOUBLE_LIMIT) {
        return 0.0;
    }
    return (double)value;
}

KuiNode kkimpl_node_in(double value) {
    uint64_t packed = (uint64_t)kkimpl_handle_in(value);
    uint64_t index = packed % KKIMPL_SLOT_BASE;
    if (index == 0u) {
        return 0;
    }
    return (KuiNode)(((packed / KKIMPL_SLOT_BASE) << 32) | index);
}

double kkimpl_node_out(KuiNode node) {
    uint64_t value = (uint64_t)node;
    uint64_t generation = value >> 32;
    uint64_t index = value & 0xFFFFFFFFu;
    if (value == 0u) {
        return 0.0;
    }
    if (index == 0u || index > 0xFFFFu || generation >= (1ull << 37)) {
        return 0.0;
    }
    return (double)(generation * KKIMPL_SLOT_BASE + index);
}

/* Numbers from Kestrel are range-checked before they reach the ABI. Anything that
 * still falls outside the C range saturates instead of overflowing. */
int kkimpl_int_in(double value) {
    if (!(value > -2147483649.0)) {
        return INT_MIN;
    }
    if (value >= 2147483648.0) {
        return INT_MAX;
    }
    return (int)value;
}

uint32_t kkimpl_uint32_in(double value) {
    if (!(value > 0.0)) {
        return 0u;
    }
    if (value >= 4294967295.0) {
        return UINT32_MAX;
    }
    return (uint32_t)value;
}
"""

JS_PREAMBLE = """\
/* Destroys one JS object. The core registry calls this through the destroy hook when the
 * DOM that owns the object is destroyed. */
static void kkimpl_js_destroy_entry(KuiJs *js) {
    kui_js_destroy(js);
}
"""

# Extra text placed before the wrappers of a generated file, keyed by file name.
PREAMBLES = {"kestrel_abi_js.c": JS_PREAMBLE}


@dataclass(frozen=True)
class Param:
    name: str
    ctype: str
    kind: str
    # The element count of an "array" parameter. The C wrapper takes it; Kestrel code does not.
    count: str = ""
    # The scalar members of a "struct" parameter, in declaration order.
    members: tuple[Param, ...] = ()


@dataclass(frozen=True)
class Function:
    name: str
    ret_ctype: str
    ret_kind: str
    params: tuple[Param, ...]

    @property
    def abi_name(self) -> str:
        return "kk_" + self.name[len("kui_"):]


def group_file(path: str) -> str:
    """The generated file for the engine source at `path`, relative to engine/src."""
    stem = path.rsplit(".", 1)[0].replace("/", "_")
    return f"kestrel_abi_{stem}.c"


def normal_type(text: str) -> str:
    return " ".join(re.sub(r"\s*\*\s*", " *", text).split())


def classify_param(ctype: str) -> str | None:
    if ctype in ("KuiApp", "KuiDb"):
        return "handle"
    if ctype == "KuiNode":
        return "node"
    if ctype in REGISTRY:
        return "registry"
    if ctype in INTEGER_HELPER:
        return "integer"
    if ctype == "double":
        return "double"
    if ctype == "bool":
        return "bool"
    if ctype == "const char *":
        return "string"
    return None


def classify_return(ctype: str) -> str | None:
    if ctype == "void":
        return "void"
    if ctype in ("bool", "double"):
        return ctype
    if ctype in INTEGER_HELPER:
        return "integer"
    if ctype in ("int64_t", "uint64_t"):
        # A 64-bit integer returns as a double. The engine's only use is a date stamp, far
        # inside double's exact integer range.
        return "integer64"
    if ctype in ("KuiApp", "KuiDb"):
        return "handle"
    if ctype == "KuiNode":
        return "node"
    if ctype in REGISTRY:
        return "registry"
    return None


def statements(text: str):
    text = PREPROCESSOR.sub(" ", COMMENT.sub(" ", text))
    for chunk in re.split(r"[;{}]", text):
        stmt = " ".join(chunk.split())
        if stmt and "kui_" in stmt and not stmt.startswith("typedef"):
            yield stmt


STRUCT = re.compile(r"typedef\s+struct\s+\w*\s*\{(?P<body>[^{}]*)\}\s*(?P<name>\w+)\s*;")


def parse_structs(text: str, names: set[str]) -> dict[str, tuple[Param, ...]]:
    """The members of each struct in `names` that `text` defines, when every member is a number.

    A struct with another kind of member is left out, so the caller can report it.
    """
    structs: dict[str, tuple[Param, ...]] = {}
    text = PREPROCESSOR.sub(" ", COMMENT.sub(" ", text))
    for match in STRUCT.finditer(text):
        name = match.group("name")
        if name not in names:
            continue
        members: list[Param] = []
        for member in match.group("body").split(";"):
            if not member.strip():
                continue
            named = NAMED_PARAM.match(" ".join(member.split()))
            if named is None:
                break
            ctype = normal_type(named.group("type"))
            kind = classify_param(ctype)
            if kind not in ("integer", "double"):
                break
            members.append(Param(named.group("name"), ctype, kind))
        else:
            if members:
                structs[name] = tuple(members)
    return structs


def parse_header(text: str, skipped: dict[str, str], functions: dict[str, Function],
                 structs: dict[str, tuple[Param, ...]] | None = None) -> None:
    """Record every engine function in `text` as exposed or as skipped with a reason.

    A `const Struct *` parameter whose struct is in `structs` crosses as one double per member.
    """
    structs = structs or {}
    for stmt in statements(text):
        match = PROTOTYPE.match(stmt)
        if match is None:
            continue
        name = match.group("name")
        if name in functions or name in skipped:
            continue
        if name in SKIP_BY_NAME:
            skipped[name] = SKIP_BY_NAME[name]
            continue
        params_text = match.group("params").strip()
        if "(" in params_text:
            skipped[name] = "function pointer parameter"
            continue
        raw_params = [] if params_text in ("", "void") else [p.strip() for p in params_text.split(",")]
        params: list[Param] = []
        reason = None
        index = 0
        while index < len(raw_params):
            raw = raw_params[index]
            named = NAMED_PARAM.match(raw)
            if named:
                ctype, pname = normal_type(named.group("type")), named.group("name")
            else:
                ctype, pname = normal_type(raw), f"arg{index}"
            if ctype == "const double *" and index + 1 < len(raw_params):
                # A const double array and the int count after it cross as one Array[double].
                counted = NAMED_PARAM.match(raw_params[index + 1])
                if counted and normal_type(counted.group("type")) == "int":
                    params.append(Param(pname, ctype, "array", counted.group("name")))
                    index += 2
                    continue
            tag = ctype[len("const "):-len(" *")] if ctype.startswith("const ") and ctype.endswith(" *") else ""
            if tag in structs:
                params.append(Param(pname, ctype, "struct", members=structs[tag]))
                index += 1
                continue
            kind = classify_param(ctype)
            if kind is None:
                reason = f"unsupported parameter type {ctype}"
                break
            params.append(Param(pname, ctype, kind))
            index += 1
        if reason is not None:
            skipped[name] = reason
            continue
        ret = normal_type(match.group("ret"))
        ret_kind = classify_return(ret)
        if ret_kind is None:
            skipped[name] = f"unsupported return type {ret}"
            continue
        functions[name] = Function(name, ret, ret_kind, tuple(params))


def abi_param_type(kind: str) -> str:
    if kind == "string":
        return "const char *"
    if kind == "bool":
        return "bool"
    return "double"


def abi_return_type(kind: str) -> str:
    if kind == "void":
        return "void"
    if kind == "bool":
        return "bool"
    return "double"


def declaration(ctype: str, name: str) -> str:
    return f"{ctype}{name}" if ctype.endswith("*") else f"{ctype} {name}"


def declarations(param: Param) -> str:
    if param.kind == "array":
        return f"const double *{param.name}, int {param.count}"
    if param.kind == "struct":
        return ", ".join(declaration(abi_param_type(m.kind), m.name) for m in param.members)
    return declaration(abi_param_type(param.kind), param.name)


def signature(fn: Function) -> str:
    if not fn.params:
        args = "void"
    else:
        args = ", ".join(declarations(p) for p in fn.params)
    return f"{abi_return_type(fn.ret_kind)} {fn.abi_name}({args})"


def argument(param: Param) -> str:
    if param.kind == "array":
        return f"{param.name}, {param.count}"
    if param.kind == "struct":
        return f"&{param.name}"
    if param.kind in ("handle", "node", "registry", "integer"):
        return f"c_{param.name}"
    return param.name


def definition(fn: Function) -> str:
    lines = [f"{signature(fn)} {{"]
    if fn.name == "kui_js_create":
        lines.append("    kkimpl_set_js_destroy(kkimpl_js_destroy_entry);")
    if fn.ret_kind == "void":
        default = "return;"
    elif fn.ret_kind == "bool":
        default = "return false;"
    else:
        default = "return 0.0;"
    for p in fn.params:
        if p.kind == "handle":
            lines.append(f"    {p.ctype} c_{p.name} = ({p.ctype})kkimpl_handle_in({p.name});")
        elif p.kind == "node":
            lines.append(f"    KuiNode c_{p.name} = kkimpl_node_in({p.name});")
        elif p.kind == "registry":
            lines.append(f"    {declaration(p.ctype, 'c_' + p.name)} = "
                         f"kkimpl_lookup({p.name}, {REGISTRY[p.ctype]});")
        elif p.kind == "integer":
            lines.append(f"    {p.ctype} c_{p.name} = {INTEGER_HELPER[p.ctype]}({p.name});")
        elif p.kind == "struct":
            struct_name = p.ctype[len("const "):-len(" *")]
            lines.append(f"    {struct_name} {p.name} = {{")
            for member in p.members:
                value = f"{INTEGER_HELPER[member.ctype]}({member.name})" if member.kind == "integer" else member.name
                lines.append(f"        .{member.name} = {value},")
            lines.append("    };")
    registries = [p for p in fn.params if p.kind == "registry"]
    if registries:
        test = " || ".join(f"c_{p.name} == NULL" for p in registries)
        lines.append(f"    if ({test}) {{ {default} }}")
    call = f"{fn.name}({', '.join(argument(p) for p in fn.params)})"
    if fn.name in LIFECYCLE:
        owner = registries[0].name
        if fn.name == "kui_dom_destroy":
            lines.append(f"    kkimpl_release_owned({owner});")
        lines.append(f"    kkimpl_free({owner});")
        lines.append(f"    {call};")
    elif fn.ret_kind == "void":
        lines.append(f"    {call};")
    elif fn.ret_kind in ("bool", "double"):
        lines.append(f"    return {call};")
    elif fn.ret_kind in ("integer", "integer64"):
        lines.append(f"    return (double){call};")
    elif fn.ret_kind == "handle":
        lines.append(f"    return kkimpl_handle_out({call});")
    elif fn.ret_kind == "node":
        lines.append(f"    return kkimpl_node_out({call});")
    else:
        owner = next((p.name for p in fn.params if p.ctype == "KuiDom *"), "0.0")
        lines.append(f"    return kkimpl_register({call}, {REGISTRY[fn.ret_ctype]}, {owner});")
    lines.append("}")
    return "\n".join(lines)


def render_header(functions: list[Function], skipped: dict[str, str]) -> str:
    out = [
        "/*",
        " * Kestrel-shaped engine ABI. Generated by tools/kestrel_abi.py; do not edit.",
        " *",
        " * Every exposed function takes only double, bool, const char * (Kestrel String) and void.",
        " * It returns only double, bool or void. Numbers and handles are doubles, so Kestrel code",
        " * names no C type.",
        " *",
        " * Handles (kestrel_abi.c has the encodings):",
        " *   app and db handles are small whole numbers;",
        " *   node handles are (generation << 16) | (index + 1);",
        " *   DOM, DOM node and JS handles are registry ids. A stale id is refused.",
        " *",
        " * Numbers come back as whole doubles. Kestrel converts them with checkedToInt().",
        " *",
        f" * Exposed: {len(functions)} functions. Not exposed: {len(skipped)}.",
    ]
    for name in sorted(skipped):
        out.append(f" *   {name}: {skipped[name]}")
    out += [" */", "#ifndef KUI_KESTREL_H", "#define KUI_KESTREL_H", "", "#include <stdbool.h>", ""]
    out += [f"{signature(fn)};" for fn in functions]
    out += ["", "#endif /* KUI_KESTREL_H */", ""]
    return "\n".join(out)


def render_group(functions: list[Function], preamble: str = "") -> str:
    out = [
        "/* Generated by tools/kestrel_abi.py from the engine headers; do not edit. */",
        "",
        '#include "kestrel_abi_internal.h"',
        '#include "kui/kui_kestrel.h"',
        "",
    ]
    if preamble:
        out += [preamble.rstrip("\n"), ""]
    for fn in functions:
        out += [definition(fn), ""]
    return "\n".join(out).rstrip("\n") + "\n"


def render_sources(functions: list[Function], files: dict[str, str]) -> dict[str, str]:
    """Text for each generated file under engine/src, keyed by file name.

    `files` maps each exposed function to the file that holds its wrapper. The linker
    then pulls only the engine objects that a program's own calls need.
    """
    sources = {
        OUT_INTERNAL.name: INTERNAL_HEADER,
        OUT_CORE.name: render_group([], CORE_HELPERS),
    }
    groups: dict[str, list[Function]] = {}
    for fn in functions:
        groups.setdefault(files[fn.name], []).append(fn)
    for name, members in groups.items():
        sources[name] = render_group(members, PREAMBLES.get(name, ""))
    return sources


def defined_functions() -> dict[str, list[str]]:
    """Each engine function with a definition in engine/src, mapped to the sources that define it.

    A function usually has one definition. Platform variants (for example one per
    operating system) give it several, and each variant builds only on its own platform.
    """
    owners: dict[str, list[str]] = {}
    for pattern in ("*.c", "*.m"):
        for path in sorted(SOURCE_DIR.rglob(pattern)):
            relative = path.relative_to(SOURCE_DIR).as_posix()
            text = COMMENT.sub(" ", path.read_text(encoding="utf-8", errors="replace"))
            for match in DEFINITION.finditer(text):
                paths = owners.setdefault(match.group("name"), [])
                if relative not in paths:
                    paths.append(relative)
    return owners


def wrapper_files(owners: dict[str, list[str]]) -> dict[str, str]:
    """The generated file that holds each function's wrapper.

    A function with one definition shares a file with the other wrappers of its engine
    source. A function with platform variants gets a file of its own: a wrapper that
    shares a file with the other variants would make the linker fail on a platform that
    builds only one variant, even when the program never calls the function that is
    missing.
    """
    files: dict[str, str] = {}
    for name, paths in owners.items():
        if len(paths) == 1:
            files[name] = group_file(paths[0])
        else:
            files[name] = f"kestrel_abi_{name}.c"
    return files


def generate() -> tuple[str, dict[str, str]]:
    functions: dict[str, Function] = {}
    skipped: dict[str, str] = {}
    texts = {name: (HEADER_DIR / name).read_text(encoding="utf-8") for name in SOURCE_HEADERS}
    structs: dict[str, tuple[Param, ...]] = {}
    for text in texts.values():
        structs.update(parse_structs(text, FLATTENED_STRUCTS))
    unflattened = sorted(FLATTENED_STRUCTS - set(structs))
    if unflattened:
        raise RuntimeError(f"FLATTENED_STRUCTS lists structs whose members are not all numbers: {unflattened}")
    for name in SOURCE_HEADERS:
        parse_header(texts[name], skipped, functions, structs)
    owners = defined_functions()
    for name in sorted(functions):
        if name not in owners:
            skipped[name] = "declared in the header but not defined in engine/src"
            del functions[name]
    ordered = [functions[name] for name in sorted(functions)]
    return render_header(ordered, skipped), render_sources(ordered, wrapper_files(owners))


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--check", action="store_true",
                        help="fail when the committed files differ from the headers")
    args = parser.parse_args(argv)
    header, sources = generate()
    texts = {OUT_HEADER: header}
    texts.update({SOURCE_DIR / name: text for name, text in sources.items()})
    on_disk = sorted(SOURCE_DIR.glob("kestrel_abi*.[ch]"))
    extra = [path for path in on_disk if path not in texts]
    if args.check:
        stale = [path.relative_to(ROOT).as_posix() for path, text in texts.items()
                 if not path.exists() or path.read_text(encoding="utf-8") != text]
        stale += [path.relative_to(ROOT).as_posix() for path in extra]
        for path in stale:
            print(f"stale: {path} (run python3 tools/kestrel_abi.py)", file=sys.stderr)
        return 1 if stale else 0
    for path in extra:
        path.unlink()
    for path, text in texts.items():
        path.write_text(text, encoding="utf-8")
    print(f"wrote {len(texts)} files; removed {len(extra)} stale generated files")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
