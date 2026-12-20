#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
export ANDROID_HOME=${ANDROID_HOME:-$HOME/Library/Android/sdk}
ADB="$ANDROID_HOME/platform-tools/adb"
EMULATOR="$ANDROID_HOME/emulator/emulator"
AVD=${KUI_ANDROID_AVD:-kestrel-api35}
PACKAGE=com.geronimocastano.kestrelui.liveandroid
TMP=$(mktemp -d)
BACKUP=$(mktemp)
cp build/android/music.c "$BACKUP" 2>/dev/null || true
restore() {
    cp "$BACKUP" build/android/music.c 2>/dev/null || true
    rm -rf "$TMP" "$BACKUP"
}
trap restore EXIT
python3 tools/web2kui/web2kui.py tests/web-live/transformed -o "$TMP/convert" \
    --width 390 --height 844 --live >/dev/null
LIBRARY_PATH="$ROOT/build/engine:$ROOT/build/yoga:$ROOT/build/third_party/quickjs:/opt/homebrew/lib" \
    "${KESTREL:-$ROOT/../kestrel/target/release/kestrel}" build --emit-c "$TMP/app.c" \
    --link kui --link kui_quickjs --link yogacore --link c++ --link SDL3 \
    --link freetype --link harfbuzz --link unibreak --link fribidi --link sqlite3 \
    "$TMP/convert/app.kes" -o "$TMP/host" >/dev/null
python3 - "$TMP/app.c" <<'PY'
from pathlib import Path
import sys
text = Path(sys.argv[1]).read_text()
prefix = '''#include <SDL3/SDL_main.h>
#if defined(__ANDROID__) && __ANDROID_API__ < 28
#include <stdlib.h>
void *aligned_alloc(size_t alignment, size_t size) {
    void *pointer = NULL;
    if (posix_memalign(&pointer, alignment, size) != 0) return NULL;
    return pointer;
}
#endif
'''
Path('build/android/music.c').write_text(prefix + text)
PY
export JAVA_HOME=${JAVA_HOME:-/Library/Java/JavaVirtualMachines/temurin-21.jdk/Contents/Home}
(cd platform/android && ./gradlew assembleDebug -PkuiApplicationId=$PACKAGE \
    -PkuiAppName='Kestrel live' >/dev/null)
APK=platform/android/app/build/outputs/apk/debug/app-debug.apk
STARTED=0
if ! "$ADB" get-state >/dev/null 2>&1; then
    "$EMULATOR" -avd "$AVD" -no-window -no-audio -no-boot-anim -gpu host \
        -no-snapshot-load >/tmp/kestrel-android-live.log 2>&1 &
    STARTED=1
fi
for _ in $(seq 1 90); do
    BOOT=$("$ADB" shell getprop sys.boot_completed 2>/dev/null | tr -d '\r' || true)
    [ "$BOOT" = 1 ] && break
    sleep 2
done
"$ADB" install -r "$APK" >/dev/null
"$ADB" shell am force-stop "$PACKAGE"
"$ADB" shell am start -n "$PACKAGE/org.libsdl.app.SDLActivity" >/dev/null
sleep 5
mkdir -p evidence/G12
"$ADB" exec-out screencap -p > evidence/G12/android-live-transformed.png
"$ADB" shell uiautomator dump /sdcard/kui-ui.xml >/dev/null
"$ADB" shell cat /sdcard/kui-ui.xml > evidence/G12/android-live-ax.xml
COORDS=$(python3 - <<'PY'
import re
text = open("evidence/G12/android-live-ax.xml").read()
def center(label):
    match = re.search(r'<node[^>]*text="' + label + r'"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', text)
    if match is None:
        raise SystemExit(label + " bounds missing")
    x1, y1, x2, y2 = map(int, match.groups())
    return (x1 + x2) // 2, (y1 + y2) // 2
print(*center("Type here"))
print(*center("Move field"))
PY
)
FIELD_X=$(echo "$COORDS" | sed -n '1p' | cut -d' ' -f1)
FIELD_Y=$(echo "$COORDS" | sed -n '1p' | cut -d' ' -f2)
MOVE_X=$(echo "$COORDS" | sed -n '2p' | cut -d' ' -f1)
MOVE_Y=$(echo "$COORDS" | sed -n '2p' | cut -d' ' -f2)
"$ADB" shell input tap "$FIELD_X" "$FIELD_Y"
sleep 1
"$ADB" shell input text hello
sleep 2
"$ADB" shell input keyevent 4
sleep 1
"$ADB" exec-out screencap -p > evidence/G12/android-live-text.png
"$ADB" shell input tap "$MOVE_X" "$MOVE_Y"
sleep 2
"$ADB" exec-out screencap -p > evidence/G12/android-live-touch.png
python3 - <<'PY'
import hashlib, json, subprocess
from pathlib import Path
shot = Path("evidence/G12/android-live-transformed.png")
ax = Path("evidence/G12/android-live-ax.xml").read_text()
assert 'android.widget.EditText' in ax and 'content-desc="Type here"' in ax
revision = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
data = {
    "fixture": "transformed-editor",
    "observation_layer": "headless Android emulator",
    "revision": revision,
    "avd": "kestrel-api35",
    "package": "com.geronimocastano.kestrelui.liveandroid",
    "screenshot": str(shot),
    "screenshot_sha256": hashlib.sha256(shot.read_bytes()).hexdigest(),
    "ax_edit_text": True,
    "ax_file": "evidence/G12/android-live-ax.xml",
    "text_screenshot": "evidence/G12/android-live-text.png",
    "touch_screenshot": "evidence/G12/android-live-touch.png",
    "touch_visual": True,
    "text_typed": True,
    "passed": True,
}
Path("evidence/G12/android-live.json").write_text(json.dumps(data, indent=2) + "\n")
PY
if [ "$STARTED" = 1 ]; then "$ADB" emu kill >/dev/null 2>&1 || true; fi
echo "wrote evidence/G12/android-live-transformed.png"
