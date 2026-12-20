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
    "$KESTREL" build --emit-c build/android/androidtoggle.c --link kui --link yogacore --link c++ \
    --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
    --link sqlite3 examples/native-controls/android_toggle.kes -o build/android/androidtoggle-host >/dev/null
python3 - <<'PY'
from pathlib import Path
Path('build/android/music.c').write_text('#include <SDL3/SDL_main.h>\n' +
    Path('build/android/androidtoggle.c').read_text())
PY
(cd platform/android && ./gradlew assembleDebug \
    -PkuiApplicationId=com.geronimocastano.kestrelui.androidtoggle \
    -PkuiAppName="Kestrel Android Toggle" >/dev/null)
mkdir -p build/native-ui-android
cp platform/android/app/build/outputs/apk/debug/app-debug.apk build/native-ui-android/androidtoggle.apk
"$ADB" install -r build/native-ui-android/androidtoggle.apk >/dev/null
"$ADB" shell am force-stop com.geronimocastano.kestrelui.androidtoggle
"$ADB" shell monkey -p com.geronimocastano.kestrelui.androidtoggle 1 >/dev/null 2>&1
sleep 3
"$ADB" exec-out screencap -p > evidence/G20/android-native-toggle.png
"$ADB" shell uiautomator dump /sdcard/toggle.xml >/dev/null 2>&1
"$ADB" pull /sdcard/toggle.xml evidence/G20/android-native-toggle.xml >/dev/null 2>&1
echo "wrote Android Material switch evidence"
