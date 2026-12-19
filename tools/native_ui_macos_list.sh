#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
export PATH=/opt/homebrew/bin:$PATH
LIBRARY_PATH="build/engine:build/yoga:build/third_party/quickjs:/opt/homebrew/lib" \
    ../kestrel/target/release/kestrel build --link kui --link yogacore --link c++ \
    --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
    --link sqlite3 examples/native-controls/macos_list.kes -o build/native-ui-macos-list >/dev/null
./build/native-ui-macos-list >/dev/null 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT INT TERM
sleep 2
wid=$(/Library/Frameworks/Python.kui/Versions/3.11/bin/python3 - <<'PY'
import Quartz
for window in Quartz.CGWindowListCopyWindowInfo(Quartz.kCGWindowListOptionAll,
                                                Quartz.kCGNullWindowID):
    bounds = window.get('kCGWindowBounds', {})
    if (window.get('kCGWindowOwnerName') == 'native-ui-macos-list'
            and bounds.get('Width') == 332 and bounds.get('Height') == 372):
        print(window.get('kCGWindowNumber'))
        break
PY
)
if [ -z "$wid" ]; then
    echo "macOS list alert window not found" >&2
    exit 1
fi
screencapture -x -o -l "$wid" evidence/G20/macos-native-list.png
echo "wrote evidence/G20/macos-native-list.png"
