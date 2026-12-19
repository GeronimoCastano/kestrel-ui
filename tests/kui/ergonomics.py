#!/usr/bin/env python3
"""Check the additive UI authoring API without opening a desktop window."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
COMPILER = os.environ.get("KESTREL_BIN", str(ROOT.parent / "kestrel/target/release/kestrel"))
LIBRARIES = ["kui", "yogacore", "kui_quickjs", os.environ.get("CXX_RUNTIME", "c++"),
             "SDL3", "freetype", "harfbuzz", "unibreak", "fribidi", "sqlite3"]
LINKS = [arg for lib in LIBRARIES for arg in ("--link", lib)]
ENV = dict(os.environ, SDL_VIDEODRIVER="dummy", KUI_HEADLESS="1", KUI_FRAMES="12")
ENV.setdefault("LIBRARY_PATH", os.pathsep.join(("/opt/homebrew/lib", str(ROOT / "build/engine"),
                                              str(ROOT / "build/yoga"), str(ROOT / "build/third_party/quickjs"))))


def run(*args, env=ENV):
    result = subprocess.run(args, cwd=ROOT, env=env, capture_output=True, text=True, timeout=45)
    if result.returncode:
        raise RuntimeError(f"{args}:\n{result.stdout}\n{result.stderr}")
    return result.stdout


def walk(node):
    yield node
    for child in node.get("children", []):
        yield from walk(child)


def main():
    for name in ("actions", "callbacks"):
        print(run(COMPILER, "run", f"tests/kui/{name}.kes", "--root", ".").strip())
    print(run(COMPILER, "run", *LINKS, "tests/kui/lifecycle.kes", "--root", ".").strip())
    with tempfile.TemporaryDirectory(prefix="kui-ergonomics-") as temp:
        directory = Path(temp)
        for name in ("typed_counter", "bound_input", "composed_styles"):
            run(COMPILER, "build", *LINKS, f"examples/pure/{name}.kes", "--root", ".", "-o", str(directory / name))

        def scene(name, events):
            script = directory / "events.jsonl"
            tree = directory / "tree.json"
            script.write_text("".join(json.dumps(event, ensure_ascii=False) + "\n" for event in events))
            tree.unlink(missing_ok=True)
            run(str(directory / name), env=dict(ENV, KUI_SCRIPT=str(script), KUI_TREE=str(tree)))
            return [node for root in json.loads(tree.read_text())["elements"] for node in walk(root)]

        def click(key):
            return [{"type": "click", "target": key}, {"type": "wait", "frames": 2}]

        nodes = scene("typed_counter", click("plus") + click("plus") + click("minus"))
        assert any(node.get("text") == "1" for node in nodes)
        entered = click("name") + [{"type": "text", "text": "Ana 🌿"}, {"type": "wait", "frames": 2}]
        for events, expected in ((entered, "Ana 🌿"), (entered + click("reset"), "Cleared")):
            nodes = scene("bound_input", events)
            keyed = {node.get("key"): node for node in nodes}
            assert keyed["name"]["text"] == expected
            assert keyed["preview"]["text"] == expected

        def by_key(events):
            return {node.get("key"): node for node in scene("composed_styles", events)}

        keyed = by_key([{"type": "wait", "frames": 2}])
        assert keyed["status"]["text"] == "base"
        assert keyed["toggle"]["frame"][2] == 120.0
        keyed = by_key(click("toggle"))
        assert keyed["status"]["text"] == "wide"
        assert keyed["toggle"]["frame"][2] == 200.0
        keyed = by_key(click("toggle") + click("toggle"))
        assert keyed["status"]["text"] == "base"
        assert keyed["toggle"]["frame"][2] == 120.0
    print("Native typed counter, Unicode text binding, composed styles and programmatic reset passed")


if __name__ == "__main__":
    main()
