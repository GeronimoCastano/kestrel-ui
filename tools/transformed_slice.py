#!/usr/bin/env python3
"""Run the transformed-editor vertical slice on the live DOM bridge."""

from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
KESTREL = Path(os.environ.get("KESTREL_BIN", ROOT.parent / "kestrel" / "target" / "release" / "kestrel"))
FIXTURE = ROOT / "tests" / "web-live" / "transformed"
OUT = ROOT / "evidence" / "G18" / "transformed-slice.json"
IDENTITY = OUT.with_name("transformed-run-identity.json")
SCRIPT = """{"type":"scroll","dy":20}
{"type":"wait","frames":2}
{"type":"click","target":"rotate-target"}
{"type":"click","target":"field"}
{"type":"text","text":"hello"}
{"type":"ime_preedit","text":"にほん","caret":9}
{"type":"ime_commit","text":"日本"}
{"type":"wait","frames":1}
{"type":"click","target":"move"}
{"type":"click","target":"add"}
{"type":"click","target":"add-subtree"}
{"type":"wait","frames":1}
{"type":"click","target":"remove-subtree"}
{"type":"click","target":"add-subtree"}
{"type":"wait","frames":1}
{"type":"click","target":"remove-subtree"}
{"type":"click","target":"add-subtree"}
{"type":"wait","frames":1}
{"type":"click","target":"remove-subtree"}
{"type":"click","target":"add-subtree"}
{"type":"wait","frames":1}
{"type":"text","text":"typed"}
{"type":"click","target":"remove-card"}
{"type":"click","target":"add-doomed"}
{"type":"wait","frames":1}
{"type":"click","target":"doomed-field"}
{"type":"wait","frames":1}
{"type":"key","key":9}
{"type":"wait","frames":2}
"""


def run(argv: list[str], **kwargs) -> subprocess.CompletedProcess:
    return subprocess.run(argv, cwd=ROOT, capture_output=True, text=True, **kwargs)


def find(nodes: list[dict], key: str) -> dict | None:
    for node in nodes:
        if node.get("key") == key:
            return node
        found = find(node.get("children", []), key)
        if found:
            return found
    return None


def main() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        temp = Path(tmp)
        converted = run([sys.executable, "tools/web2kui/web2kui.py", str(FIXTURE),
                         "-o", str(temp / "build"), "--width", "480", "--height", "580", "--live"])
        if converted.returncode != 0:
            print(converted.stdout + converted.stderr)
            return 1
        library = ":".join(str(path) for path in (
            Path("/opt/homebrew/lib"), BUILD / "engine", BUILD / "yoga",
            BUILD / "third_party" / "quickjs"))
        built = run([str(KESTREL), "build", "--link", "kui", "--link", "yogacore",
                     "--link", "kui_quickjs", "--link", "c++", "--link", "SDL3",
                     "--link", "freetype", "--link", "harfbuzz", "--link", "unibreak",
                     "--link", "fribidi", "--link", "sqlite3",
                     str(temp / "build" / "app.kes"), "-o", str(temp / "build" / "app")],
                    env=dict(os.environ, LIBRARY_PATH=library))
        if built.returncode != 0:
            print(built.stdout + built.stderr)
            return 1
        script = temp / "script.jsonl"
        script.write_text(SCRIPT)
        tree = temp / "tree.json"
        storage = temp / "storage.txt"
        ran = run([str(temp / "build" / "app")],
                  env=dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="12",
                           KUI_SCRIPT=str(script), KUI_TREE=str(tree), KUI_SCALE="1",
                           KUI_FRAME_METRICS="1", KUI_STORAGE_PATH=str(storage)))
        if ran.returncode != 0 or not tree.exists():
            print(ran.stdout + ran.stderr)
            return 1
        data = json.loads(tree.read_text())
        restored_tree = temp / "restored.json"
        restored_run = run([str(temp / "build" / "app")],
                           env=dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="3",
                                    KUI_TREE=str(restored_tree), KUI_SCALE="1",
                                    KUI_STORAGE_PATH=str(storage)))
        restored = json.loads(restored_tree.read_text()) if restored_tree.exists() else {}
        restored_out = find(restored.get("elements", []), "out") or {}
        backends = {json.loads(line)["gpu_backend"] for line in ran.stdout.splitlines()
                    if line.startswith('{"app_frame_ms"')}
        if len(backends) != 1:
            print(f"Expected one renderer backend, got {backends}", file=sys.stderr)
            return 1
        backend = backends.pop()
        identity = run([sys.executable, "tools/run_identity.py", "--out", str(IDENTITY),
                        "--label", "G18 transformed editor via headless input",
                        "--backend", "SDL software" if backend == "none" else backend,
                        "--scale", "1", "--color-pipeline", "no pixel comparison",
                        "--refresh", "synthetic headless frames", "--accessibility", "engine tree",
                        "--binary", str(temp / "build" / "app"), "--binary", str(KESTREL),
                        "--fixture", str(script),
                        *[flag for path in sorted(FIXTURE.iterdir()) if path.is_file()
                          for flag in ("--fixture", str(path))]])
        if identity.returncode != 0:
            print(identity.stdout + identity.stderr)
            return 1
        (ROOT / "evidence" / "G18" / "transformed-tree.json").write_text(json.dumps(data, indent=2) + "\n")
        roots = data.get("elements", [])
        def focused_key(nodes: list[dict]) -> str | None:
            for item in nodes:
                if item.get("focused"):
                    return item.get("key")
                found = focused_key(item.get("children", []))
                if found:
                    return found
            return None
        scroller = find(roots, "scroller") or {}
        out = find(roots, "out") or {}
        field = find(roots, "field") or {}
        fresh = find(roots, "fresh-field")
        fresh_card = find(roots, "fresh-card")
        fresh_label = find(roots, "fresh-label")
        card = find(roots, "card")
        remove_card = find(roots, "remove-card")
        doomed = find(roots, "doomed-field")
        focus_key = focused_key(roots)
        result = {
            "fixture": "transformed-editor",
            "observation_layer": "headless live DOM bridge",
            "revision": json.loads(IDENTITY.read_text())["git"]["revision"],
            "run_identity": IDENTITY.name,
            "out_text": out.get("text"),
            "removal_trace": (find(roots, "removal-trace") or {}).get("text"),
            "field_text": field.get("text"),
            "ime_committed": field.get("text") == "hello日本",
            "scroller_scroll": scroller.get("scroll") if isinstance(scroller, dict) else None,
            "field_frame": field.get("frame"),
            "fresh_field_frame": fresh.get("frame") if fresh else None,
            "fresh_field_created": fresh is not None,
            "fresh_subtree_created": fresh_card is not None and fresh_label is not None,
            "fresh_label_text": fresh_label.get("text") if fresh_label else None,
            "fresh_label_aria": fresh_label.get("label") if fresh_label else None,
            "fresh_card_aria": fresh_card.get("label") if fresh_card else None,
            "fresh_field_role": fresh.get("role") if fresh else None,
            "fresh_field_enabled": (not fresh.get("disabled", False)) if fresh else None,
            "fresh_field_focused": bool(fresh.get("focused")) if fresh else None,
            "remove_card_focused": bool(remove_card.get("focused")) if remove_card else None,
            "focus_after_script": focus_key,
            "tab_moved_focus": focus_key is not None and focus_key != "remove-card",
            "fresh_field_value": fresh.get("value") if fresh else None,
            "removed_card_hidden": (card is None or card.get("hidden") is True or
                                    (card.get("frame") or [0, 0, 1, 1])[2] == 0),
            "doomed_field_removed": (doomed is None or doomed.get("hidden") is True or
                                      (doomed.get("frame") or [0, 0, 1, 1])[2] == 0),
            "native_sibling_order": (field.get("frame") == [17.0, 216.0, 190.0, 28.0] and
                                     fresh is not None and
                                     fresh.get("frame") == [17.0, 188.0, 200.0, 28.0]),
            "typed_value_preserved": (field.get("text") or "").startswith("hello"),
            "native_reparent_visible": any(child.get("key") == "field" for child in
                                           (find(roots, "host2") or {}).get("children", [])),
        }
        result["out_text_expected"] = "removed-doomed"
        result["removal_trace_expected"] = (
            "remove:fresh-card,remove:fresh-card,remove:fresh-card,remove:doomed-field,click:doomed-field"
        )
        result["restored_out"] = restored_out.get("text")
        result["persisted_draft"] = result["restored_out"] == "saved:hello日本"
        result["js_semantics_passed"] = bool(result["out_text"] == result["out_text_expected"] and
                                               result["scroller_scroll"] == [0.0, 20.0] and
                                               result["removal_trace"] == result["removal_trace_expected"] and
                                               result["native_sibling_order"] and
                                               result["ime_committed"] and
                                               result["typed_value_preserved"] and
                                               result["fresh_field_created"] and
                                               result["fresh_subtree_created"] and
                                               result["fresh_label_aria"] == "Fresh label" and
                                               result["fresh_card_aria"] == "Fresh card" and
                                               result["fresh_field_enabled"] is True and
                                               result["fresh_field_value"] == "typed" and
                                               result["tab_moved_focus"] and
                                               result["removed_card_hidden"] and
                                               result["doomed_field_removed"] and
                                               result["persisted_draft"])
        result["passed"] = bool(result["js_semantics_passed"] and result["native_reparent_visible"])
        OUT.parent.mkdir(parents=True, exist_ok=True)
        OUT.write_text(json.dumps(result, indent=2) + "\n")
        print(json.dumps(result, indent=2))
        if not result["passed"]:
            print(ran.stderr, file=sys.stderr, end="")
        return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
