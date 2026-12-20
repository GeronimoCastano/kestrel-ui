#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$ROOT"
KESTREL=${KESTREL:-../kestrel/target/release/kestrel}
NDK=${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/28.2.13676358}
JAVA_HOME=${JAVA_HOME:-/Library/Java/JavaVirtualMachines/temurin-21.jdk/Contents/Home}
export JAVA_HOME
export ANDROID_HOME=${ANDROID_HOME:-$HOME/Library/Android/sdk}
export ANDROID_SDK_ROOT=$ANDROID_HOME ANDROID_NDK_HOME=$NDK
mkdir -p build/android/dist
tools/package/android_engine.sh

# ANDROID_APPS picks the apps, as name:source pairs; tempo is apps/tempo.
APPS=${ANDROID_APPS:-"tempo:apps/tempo/tempo.kes"}
for spec in $APPS; do
    name=${spec%%:*}
    source=${spec#*:}
    LIBRARY_PATH="$ROOT/build/engine:$ROOT/build/yoga:$ROOT/build/third_party/quickjs:/opt/homebrew/lib" \
        "$KESTREL" build --target android-aarch64 --emit-c "build/android/$name.c" --link kui --link yogacore --link c++ \
        --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
        --link sqlite3 "$source" >/dev/null
    python3 - "$name" <<'PY'
from pathlib import Path
import sys
name = sys.argv[1]
source = Path(f'build/android/{name}.c')
text = source.read_text()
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
Path(f'build/android/{name}.c').write_text(prefix + text)
PY
    mkdir -p "build/android/res-$name/mipmap-xxxhdpi"
    if [ -f "assets/app/$name.png" ]; then
        cp "assets/app/$name.png" "build/android/res-$name/mipmap-xxxhdpi/ic_launcher.png"
    fi
    # Each APK carries its own app's assets only (tools/package/assets.py), staged outside the
    # source tree; Android supplies the script fallback faces.
    tools/package/copy_assets.sh "$source" "build/android/assets-$name"
    (cd platform/android && ./gradlew assembleDebug \
        -PkuiAssets="$ROOT/build/android/assets-$name/assets" -PkuiRes="$ROOT/build/android/res-$name" -PkuiApp="$name" -PkuiApplicationId="com.geronimocastano.kestrelui.$name" \
        -PkuiAppName="Kestrel $name" >/dev/null)
    cp platform/android/app/build/outputs/apk/debug/app-debug.apk "build/android/dist/$name.apk"
    echo "built build/android/dist/$name.apk"
done
cd build/android/dist
# An incremental build can leave other apps here. Only sign off this invocation's outputs.
set --
for spec in $APPS; do set -- "$@" "${spec%%:*}.apk"; done
shasum -a 256 -- "$@" > SHA256SUMS
