#!/bin/sh
# Build apps/tempo for macOS, render it headless at 2x and compare it with the
# Chromium reference. Usage: tools/baseline_mac.sh OUT_DIR
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
OUT=${1:?out dir}
mkdir -p "$OUT"
LIBRARY_PATH="build/engine:build/yoga:build/third_party/quickjs:/opt/homebrew/lib" \
    ../kestrel/target/release/kestrel build --link kui --link yogacore --link c++ \
    --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
    --link sqlite3 apps/tempo/tempo.kes -o build/baseline >/dev/null
bench/electron/node_modules/.bin/electron bench/electron/capture.js --page apps/tempo/index.html \
    --out "$OUT/reference.png" --width 390 --height 844 --dpr 2 --full >/dev/null 2>&1
KUI_HEADLESS=1 KUI_FRAMES=4 KUI_SCALE=2 KUI_SNAPSHOT="$OUT/macos.png" ./build/baseline &
pid=$!
( sleep 30; kill "$pid" 2>/dev/null ) &
wait "$pid"
python3 tools/baseline_compare.py "$OUT/reference.png" "$OUT/macos.png" "$OUT" --label macos
