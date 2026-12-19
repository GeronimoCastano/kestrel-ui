#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/evidence/G16/demo"
mkdir -p "$OUT"
cd "$ROOT"
if [ "${KUI_SKIP_BUILD:-0}" != "1" ]; then
    make -s app.chat app.music app.harness app.meetings app.code g05-gallery >/dev/null
fi
run() {
    local name="$1" bin="$2"
    KUI_HEADLESS=1 KUI_FRAMES=1 \
    KUI_SNAPSHOT="$OUT/$name.png" KUI_TREE="$OUT/$name.json" \
    "$bin" >/dev/null
    echo "wrote $OUT/$name.png"
}
run chat build/chat
run music build/music
run harness build/harness
run meeting build/meetings-meeting
run calendar build/meetings-calendar
run editor build/editor
run widgets build/g05-gallery
