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
if [ ! -f platform/android/app/jni/SDL/CMakeLists.txt ]; then
    echo "Link the SDL source tree at platform/android/app/jni/SDL first" >&2
    exit 1
fi
tools/package/android_engine.sh

# ANDROID_APPS picks the apps, as name:source pairs; tempo is apps/tempo.
APPS=${ANDROID_APPS:-"tempo:apps/tempo/tempo.kes"}
for spec in $APPS; do
    name=${spec%%:*}
    source=${KUI_SOURCE:-${spec#*:}}
    LIBRARY_PATH="$ROOT/build/engine:$ROOT/build/yoga:$ROOT/build/third_party/quickjs:/opt/homebrew/lib" \
        "$KESTREL" build --root "${KUI_PROJECT:-.}" --manifest "build/android/$name.json" --target android-aarch64 --emit-c "build/android/$name.c" --link kui --link yogacore --link c++ \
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
    rm -rf "build/android/assets-$name" "build/android/res-$name"
    mkdir -p "build/android/res-$name/mipmap-xxxhdpi"
    if [ -f "assets/app/$name.png" ]; then
        cp "assets/app/$name.png" "build/android/res-$name/mipmap-xxxhdpi/ic_launcher.png"
    fi
    # Each APK carries its own app's assets only (tools/package/assets.py), staged outside the
    # source tree; Android supplies the script fallback faces.
    KUI_APK=1 tools/package/copy_assets.sh "$source" "build/android/assets-$name" "build/android/$name.json"
    # An app that shows its sound on the lock screen plays on behind other apps.
    plays=0
    if grep -q 'kk_player_show(' "build/android/$name.c"; then plays=1; fi
    unlock=${APP_UNLOCK:-}
    if [ -z "$unlock" ] && grep -q 'kk_unlock(\|kk_biometry_request(' "build/android/$name.c"; then unlock="Checks that it is you"; fi
    camera=${APP_CAMERA:-}
    if [ -z "$camera" ] && grep -q 'kk_camera_open(\|kk_camera_start(' "build/android/$name.c"; then camera="Shows what your camera sees"; fi
    # Firebase's library joins an app that gets push messages, with what its project file says about the app.
    push=
    if grep -q 'kk_push_open(' "build/android/$name.c"; then
        push=-PkuiPush
        if [ -n "${APP_FIREBASE:-}" ]; then
            mkdir -p "build/android/res-$name/values"
            python3 tools/package/associations.py firebase "$APP_FIREBASE" "${ANDROID_BUNDLE:-com.geronimocastano.kestrelui.$name}" > "build/android/res-$name/values/firebase.xml"
        else
            echo "$name uses kui.push: set APP_FIREBASE to the file google-services.json of its Firebase project" >&2
        fi
    fi
    APP_PUSH=$push APP_CAMERA=$camera APP_UNLOCK=$unlock APP_PLAYS_ON=$plays APP_NAME=$name python3 tools/package/associations.py android > "build/android/$name-manifest.xml"
    label="Kestrel $name"
    if [ -n "${KUI_SOURCE:-}" ]; then label=$name; fi
    # The files beside the C headers that the app imports, and the libraries they name.
    python3 tools/package/native.py list .c "build/android/$name.json" > "build/android/$name-native.txt"
    printf '%s\n' "${APP_LIBRARIES:-}" > "build/android/$name-libraries.txt"
    java=$(python3 tools/package/native.py java "build/android/java-$name" "build/android/$name.json")
    # Google's billing library joins an app that sells something, and no other.
    billing=
    if grep -q 'kk_store_open(' "build/android/$name.c"; then billing=-PkuiStore; fi
    (cd platform/android && ./gradlew assembleDebug $billing $push \
        -PkuiJava="$java" -PkuiLibraries="${APP_ANDROID_LIBRARIES:-}" \
        -PkuiAssets="$ROOT/build/android/assets-$name/assets" -PkuiRes="$ROOT/build/android/res-$name" -PkuiManifest="$ROOT/build/android/$name-manifest.xml" -PkuiApp="$name" -PkuiApplicationId="${ANDROID_BUNDLE:-com.geronimocastano.kestrelui.$name}" \
        -PkuiAppName="$label" >/dev/null)
    cp platform/android/app/build/outputs/apk/debug/app-debug.apk "build/android/dist/$name.apk"
    echo "built build/android/dist/$name.apk"
done
cd build/android/dist
# An incremental build can leave other apps here. Only sign off this invocation's outputs.
set --
for spec in $APPS; do set -- "$@" "${spec%%:*}.apk"; done
shasum -a 256 -- "$@" > SHA256SUMS
