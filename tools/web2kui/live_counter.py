#!/usr/bin/env python3
"""Convert the live counter, build it and verify JavaScript reaches native text."""

from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
KESTREL = Path(os.environ.get("KESTREL_BIN", ROOT.parent / "kestrel" / "target" / "release" / "kestrel"))
BUILD = ROOT / "build"


def run(command: list[str], env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(command, cwd=ROOT, env=env, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT)



def reference_state(page: Path) -> dict:
    """Run the same three clicks in Chromium and return its observable state."""
    import websocket
    port = 9444
    profile = tempfile.mkdtemp(prefix="kui-behavior-chrome-")
    process = subprocess.Popen([
        "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
        "--headless=new", "--disable-gpu", "--hide-scrollbars",
        f"--remote-debugging-port={port}", f"--user-data-dir={profile}",
        "--window-size=420,360", page.as_uri()],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        target = None
        for _ in range(50):
            try:
                pages = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json", timeout=1))
                target = next((item["webSocketDebuggerUrl"] for item in pages
                               if item.get("type") == "page" and item.get("url", "").endswith("index.html")), None)
                if target:
                    break
            except Exception:
                pass
            time.sleep(0.1)
        if target is None:
            raise RuntimeError("Chromium behavior page did not open")
        socket = websocket.create_connection(target, timeout=10)
        time.sleep(0.8)
        def evaluate(identifier: int, expression: str, await_promise: bool = False):
            socket.send(json.dumps({"id": identifier, "method": "Runtime.evaluate",
                                    "params": {"expression": expression, "returnByValue": True,
                                               "awaitPromise": await_promise}}))
            while True:
                response = json.loads(socket.recv())
                if response.get("id") == identifier:
                    return response["result"]["result"].get("value")

        center = json.loads(evaluate(10, """(() => {
          const rect = document.querySelector('#inc').getBoundingClientRect();
          return JSON.stringify([rect.x + rect.width / 2, rect.y + rect.height / 2]);
        })()"""))
        socket.send(json.dumps({"id": 11, "method": "Input.dispatchMouseEvent",
                                "params": {"type": "mouseMoved", "x": center[0], "y": center[1]}}))
        while json.loads(socket.recv()).get("id") != 11:
            pass
        time.sleep(0.1)
        hover_background = evaluate(12, "getComputedStyle(document.querySelector('#inc')).backgroundColor")
        expression = """(async () => {
          const button = document.querySelector('#inc');
          button.click(); button.click(); button.click();
          await new Promise(resolve => setTimeout(resolve, 300));
          const style = getComputedStyle(button);
          return JSON.stringify({
            label: button.textContent,
            status: document.querySelector('#status').textContent,
            inline: document.querySelector('#inline').textContent,
            className: button.className,
            width: button.getBoundingClientRect().width,
            height: button.getBoundingClientRect().height,
            fontSize: style.fontSize,
            borderRadius: style.borderRadius,
            background: style.backgroundColor
          });
        })()"""
        state = json.loads(evaluate(1, expression, True))
        socket.close()
        state["hoverBackground"] = hover_background
        return state
    finally:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()

def main() -> int:
    evidence = ROOT / "evidence" / "G18"
    evidence.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="kui-live-") as directory:
        out = Path(directory)
        converted = run([sys.executable, "tools/web2kui/web2kui.py",
                         "tests/web-live/counter", "-o", str(out),
                         "--width", "420", "--height", "360", "--live"])
        if converted.returncode != 0:
            print(converted.stdout)
            return 1
        library = f"{BUILD / 'engine'}:{BUILD / 'yoga'}:{BUILD / 'third_party' / 'quickjs'}:/opt/homebrew/lib"
        env = dict(os.environ, LIBRARY_PATH=library)
        built = run([str(KESTREL), "build", "--link", "kui", "--link", "yogacore",
                     "--link", "kui_quickjs", "--link", "c++", "--link", "SDL3",
                     "--link", "freetype", "--link", "harfbuzz", "--link", "unibreak",
                     "--link", "fribidi", "--link", "sqlite3", str(out / "app.kes"),
                     "-o", str(out / "app")], env=env)
        if built.returncode != 0:
            print(built.stdout)
            return 1
        hover_script = out / "hover.jsonl"
        hover_script.write_text('{"type":"pointer_move","x":100,"y":136}\n', encoding="utf-8")
        hover_run = run([str(out / "app")], env=dict(
            os.environ, KUI_HEADLESS="1", KUI_FRAMES="5",
            KUI_SCRIPT=str(hover_script),
            KUI_SNAPSHOT=str(evidence / "live-hover.png")))
        hover_pixel = [-1, -1]
        try:
            from PIL import Image
            with Image.open(evidence / "live-hover.png") as image:
                hover_pixel = list(image.convert("RGB").getpixel((60, 136)))[:2]
        except Exception:
            pass
        tree = evidence / "live-converter-tree.json"
        tree.unlink(missing_ok=True)
        script = out / "clicks.jsonl"
        script.write_text('{"type":"click","x":100,"y":136}\n' * 3 +
                          '{"type":"pointer_move","x":5,"y":5}\n', encoding="utf-8")
        run_env = dict(os.environ, KUI_HEADLESS="1", KUI_FRAMES="40",
                       KUI_SCRIPT=str(script), KUI_TREE=str(tree),
                       KUI_SNAPSHOT=str(evidence / "live-converter.png"))
        ran = run([str(out / "app")], env=run_env)
        if ran.returncode != 0 or not tree.exists():
            print(ran.stdout)
            return 1
        data = json.loads(tree.read_text(encoding="utf-8"))
        labels: dict[str, str] = {}
        width = 0.0
        def walk(node: dict) -> None:
            nonlocal width
            if node.get("key") in {"inc", "status", "inline"}:
                labels[node["key"]] = node.get("text", "")
            if node.get("key") == "inc":
                width = node.get("frame", [0, 0, 0, 0])[2]
            for child in node.get("children", []):
                walk(child)
        for node in data.get("elements", []):
            walk(node)
        mid_tree = evidence / "live-transition-tree.json"
        mid_tree.unlink(missing_ok=True)
        run([str(out / "app")], env=dict(
            os.environ, KUI_HEADLESS="1", KUI_FRAMES="5",
            KUI_SCRIPT=str(script), KUI_TREE=str(mid_tree)))
        mid_width = 0.0
        if mid_tree.exists():
            mid_data = json.loads(mid_tree.read_text(encoding="utf-8"))
            def mid_walk(node: dict) -> None:
                nonlocal mid_width
                if node.get("key") == "inc":
                    mid_width = node.get("frame", [0, 0, 0, 0])[2]
                for child in node.get("children", []):
                    mid_walk(child)
            for node in mid_data.get("elements", []):
                mid_walk(node)
        red = 0
        green = 0
        try:
            from PIL import Image
            with Image.open(evidence / "live-converter.png") as image:
                red, green, _blue = image.convert("RGB").getpixel((60, 136))
        except Exception:
            red = green = -1
        reference = reference_state(ROOT / "tests/web-live/counter/index.html")
        behavior_match = (
            reference.get("label") == labels.get("inc") and
            reference.get("status") == labels.get("status") and
            reference.get("inline") == labels.get("inline") and
            abs(float(reference.get("width", 0.0)) - 180.0) < 0.5 and
            str(reference.get("className", "")).find("hot") >= 0 and
            reference.get("hoverBackground", "").startswith("rgb(34, 197") and
            hover_pixel[0] < 100 and hover_pixel[1] > 150)
        passed = (behavior_match and
                  labels.get("inc") == "3" and labels.get("status") == "Clicked 3 times"
                  and labels.get("inline") == "inline fired"
                  and abs(width - 180.0) < 0.5 and red > 200 and green < 150
                  and hover_pixel[0] < 100 and hover_pixel[1] > 150
                  and 140.0 < mid_width < 180.0)
        (evidence / "live-converter.txt").write_text(
            f"inc: {labels.get('inc')!r}\nstatus: {labels.get('status')!r}\n"
            f"width: {width}\npixel: {red},{green}\n"
            f"hover: {hover_pixel[0]},{hover_pixel[1]}\n"
            f"mid width: {mid_width}\nreference: {json.dumps(reference)}\n"
            f"behavior match: {behavior_match}\npassed: {passed}\n",
            encoding="utf-8")
        print(json.dumps({"passed": passed, "labels": labels, "width": width,
                          "pixel": [red, green], "hover": hover_pixel,
                          "mid_width": mid_width, "reference": reference,
                          "behavior_match": behavior_match}))
        return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
