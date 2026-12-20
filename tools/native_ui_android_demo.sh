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
    "$KESTREL" build --emit-c build/android/nativeui.c --link kui --link yogacore --link c++ \
    --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
    --link sqlite3 examples/native-controls/mobile.kes -o build/android/nativeui-host >/dev/null
python3 - <<'PY'
from pathlib import Path
text = Path('build/android/nativeui.c').read_text()
prefix = '#include <SDL3/SDL_main.h>\n'
Path('build/android/music.c').write_text(prefix + text)
PY
(cd platform/android && ./gradlew assembleDebug \
    -PkuiApplicationId=com.geronimocastano.kestrelui.nativeui \
    -PkuiAppName="Kestrel Native UI" >/dev/null)
mkdir -p build/native-ui-android
cp platform/android/app/build/outputs/apk/debug/app-debug.apk build/native-ui-android/nativeui.apk
"$ADB" install -r build/native-ui-android/nativeui.apk >/dev/null
"$ADB" shell am force-stop com.geronimocastano.kestrelui.nativeui
"$ADB" shell monkey -p com.geronimocastano.kestrelui.nativeui 1 >/dev/null 2>&1
sleep 3
"$ADB" exec-out screencap -p > evidence/G20/android-native-alert.png
"$ADB" shell uiautomator dump /sdcard/window.xml >/dev/null 2>&1
"$ADB" pull /sdcard/window.xml evidence/G20/android-native-alert.xml >/dev/null 2>&1
"$ADB" shell input tap 822 1326
sleep 1
"$ADB" exec-out screencap -p > evidence/G20/android-native-alert-dismissed.png
"$ADB" shell uiautomator dump /sdcard/window2.xml >/dev/null 2>&1
"$ADB" pull /sdcard/window2.xml evidence/G20/android-native-alert-dismissed.xml >/dev/null 2>&1
echo "wrote Android native alert evidence"
