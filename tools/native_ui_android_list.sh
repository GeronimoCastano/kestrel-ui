#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
ADB=${ADB:-$HOME/Library/Android/sdk/platform-tools/adb}
KESTREL=${KESTREL:-../kestrel/target/release/kestrel}
export JAVA_HOME=${JAVA_HOME:-/Library/Java/JavaVirtualMachines/temurin-21.jdk/Contents/Home}
export ANDROID_HOME=${ANDROID_HOME:-$HOME/Library/Android/sdk}
export ANDROID_SDK_ROOT=$ANDROID_HOME
export ANDROID_NDK_HOME=${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/28.2.13676358}
LIBRARY_PATH="$ROOT/build/engine:$ROOT/build/yoga:$ROOT/build/third_party/quickjs:/opt/homebrew/lib" \
    "$KESTREL" build --emit-c build/android/androidlist.c --link kui --link yogacore --link c++ \
    --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
    --link sqlite3 examples/native-controls/android_list.kes -o build/android/androidlist-host >/dev/null
python3 - <<'PY'
from pathlib import Path
Path('build/android/music.c').write_text('#include <SDL3/SDL_main.h>\n' +
    Path('build/android/androidlist.c').read_text())
PY
(cd platform/android && ./gradlew assembleDebug \
    -PkuiApplicationId=com.geronimocastano.kestrelui.androidlist \
    -PkuiAppName="Kestrel Android List" >/dev/null)
mkdir -p build/native-ui-android
cp platform/android/app/build/outputs/apk/debug/app-debug.apk build/native-ui-android/androidlist.apk
"$ADB" install -r build/native-ui-android/androidlist.apk >/dev/null
"$ADB" shell am force-stop com.geronimocastano.kestrelui.androidlist
"$ADB" shell monkey -p com.geronimocastano.kestrelui.androidlist 1 >/dev/null 2>&1
sleep 3
"$ADB" shell cmd statusbar collapse >/dev/null 2>&1 || true
"$ADB" exec-out screencap -p > evidence/G20/android-native-list.png
"$ADB" shell uiautomator dump /sdcard/list.xml >/dev/null 2>&1
"$ADB" pull /sdcard/list.xml evidence/G20/android-native-list.xml >/dev/null 2>&1
echo "wrote Android native list evidence"
