#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
DEVICE=${KUI_IOS_DEVICE:-booted}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
python3 tools/web2kui/web2kui.py tests/web-live/transformed -o "$TMP/build" \
    --width 390 --height 844 --live >/dev/null
IOS_OUT=build/native-ui-ios \
IOS_NAME=KestrelIOSLive \
IOS_BUNDLE=com.geronimocastano.kestrelui.ioslive \
IOS_SOURCE="$TMP/build/app.kes" \
    tools/package/ios_ipa.sh >/dev/null
xcrun simctl boot "$DEVICE" 2>/dev/null || true
xcrun simctl terminate "$DEVICE" com.geronimocastano.kestrelui.ioslive 2>/dev/null || true
xcrun simctl install "$DEVICE" build/native-ui-ios/KestrelIOSLive.app
xcrun simctl launch "$DEVICE" com.geronimocastano.kestrelui.ioslive >/dev/null
sleep 3
mkdir -p evidence/G12
xcrun simctl io "$DEVICE" screenshot evidence/G12/ios-live-transformed.png >/dev/null
DATA=$(xcrun simctl get_app_container "$DEVICE" com.geronimocastano.kestrelui.ioslive data)
cat > "$DATA/ime-script.jsonl" <<'SCRIPT'
{"type":"click","target":"field"}
{"type":"wait","frames":2}
{"type":"text","text":"hello"}
{"type":"ime_preedit","text":"にほん","caret":9}
{"type":"ime_commit","text":"日本"}
{"type":"wait","frames":3}
SCRIPT
rm -f "$DATA/ime-tree.json"
xcrun simctl terminate "$DEVICE" com.geronimocastano.kestrelui.ioslive 2>/dev/null || true
SIMCTL_CHILD_KUI_HEADLESS=1 SIMCTL_CHILD_KUI_FRAMES=40 \
SIMCTL_CHILD_KUI_SCRIPT="$DATA/ime-script.jsonl" \
SIMCTL_CHILD_KUI_TREE="$DATA/ime-tree.json" \
    xcrun simctl launch "$DEVICE" com.geronimocastano.kestrelui.ioslive >/dev/null
for _ in 1 2 3 4 5 6 7 8 9 10; do
    [ -f "$DATA/ime-tree.json" ] && break
    sleep 0.5
done
cp "$DATA/ime-tree.json" evidence/G12/ios-live-ime-tree.json
python3 - <<'PY'
import hashlib, json, subprocess
from pathlib import Path
shot = Path("evidence/G12/ios-live-transformed.png")
tree = json.loads(Path("evidence/G12/ios-live-ime-tree.json").read_text())
def find(nodes, key):
    for node in nodes:
        if node.get("key") == key:
            return node
        found = find(node.get("children", []), key)
        if found:
            return found
    return None
field = find(tree.get("elements", []), "field") or {}
out = find(tree.get("elements", []), "out") or {}
assert field.get("text") == "hello日本" and field.get("focused") is True, field
assert out.get("text") == "value:hello日本", out
revision = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
data = {
    "fixture": "transformed-editor",
    "observation_layer": "headless iOS simulator",
    "revision": revision,
    "device": "iPhone 17 Pro (iOS 27)",
    "bundle": "com.geronimocastano.kestrelui.ioslive",
    "screenshot": str(shot),
    "screenshot_sha256": hashlib.sha256(shot.read_bytes()).hexdigest(),
    "ime_value": field.get("text"),
    "ime_focused": field.get("focused"),
    "ime_out": out.get("text"),
    "ime_tree": "evidence/G12/ios-live-ime-tree.json",
    "passed": True,
}
Path("evidence/G12/ios-live.json").write_text(json.dumps(data, indent=2) + "\n")
PY
echo "wrote evidence/G12/ios-live-transformed.png"
