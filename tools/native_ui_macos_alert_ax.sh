#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
export PATH=/opt/homebrew/bin:$PATH
LIBRARY_PATH="build/engine:build/yoga:build/third_party/quickjs:/opt/homebrew/lib" \
    ../kestrel/target/release/kestrel build --link kui --link yogacore --link c++ \
    --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
    --link sqlite3 examples/native-controls/app.kes -o build/native-ui-macos-alert >/dev/null
out="$ROOT/evidence/G20/macos-alert-accessibility.txt"
rm -f "$out"
KUI_MACOS_AX_DUMP="$out" ./build/native-ui-macos-alert >/dev/null 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT INT TERM
for _ in $(seq 1 40); do
    [ -s "$out" ] && break
    sleep 0.1
done
if [ ! -s "$out" ]; then
    echo "macOS alert accessibility dump was not written" >&2
    exit 1
fi
cat "$out"
