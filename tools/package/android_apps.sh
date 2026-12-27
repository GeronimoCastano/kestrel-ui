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
# ANDROID_RELEASE=1 makes the bundle that Google Play takes, and an APK of the same build to try. ANDROID_KEYSTORE,
# ANDROID_KEYSTORE_PASSWORD, ANDROID_KEY_ALIAS and ANDROID_KEY_PASSWORD name the upload key; without them the bundle
# is not signed.
release=${ANDROID_RELEASE:-0}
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
    # APP_ICON is a .icns or .ico when it is meant for a desktop.
    icon=assets/app/$name.png
    case "${APP_ICON:-}" in *.png) icon=$APP_ICON ;; esac
    if [ -f "$icon" ]; then
        cp "$icon" "build/android/res-$name/mipmap-xxxhdpi/ic_launcher.png"
    fi
    # Each APK carries its own app's assets only (tools/package/assets.py), staged outside the
    # source tree; Android supplies the script fallback faces.
    KUI_APK=1 tools/package/copy_assets.sh "$source" "build/android/assets-$name" "build/android/$name.json"
    tools/package/library_licenses.sh "${VCPKG_ROOT:-$HOME/vcpkg}/installed/arm64-android" "build/android/assets-$name/assets/licenses/libraries"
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
    label=${APP_TITLE:-$label}
    # The files beside the C headers that the app imports, and the libraries they name.
    python3 tools/package/native.py list .c "build/android/$name.json" > "build/android/$name-native.txt"
    printf '%s\n' "${APP_LIBRARIES:-}" > "build/android/$name-libraries.txt"
    java=$(python3 tools/package/native.py java "build/android/java-$name" "build/android/$name.json")
    # Google's billing library joins an app that sells something, and no other.
    billing=
    if grep -q 'kk_store_open(' "build/android/$name.c"; then billing=-PkuiStore; fi
    tasks=assembleDebug
    if [ "$release" = 1 ]; then tasks="bundleRelease assembleRelease"; fi
    (cd platform/android && ./gradlew $tasks $billing $push \
        -PkuiJava="$java" -PkuiLibraries="${APP_ANDROID_LIBRARIES:-}" \
        -PkuiAssets="$ROOT/build/android/assets-$name/assets" -PkuiRes="$ROOT/build/android/res-$name" -PkuiManifest="$ROOT/build/android/$name-manifest.xml" -PkuiApp="$name" -PkuiApplicationId="${ANDROID_BUNDLE:-com.geronimocastano.kestrelui.$name}" \
        -PkuiVersion="${APP_VERSION:-1.0.0}" -PkuiBuild="${APP_BUILD:-1}" -PkuiAppName="$label" >/dev/null)
    outputs=platform/android/app/build/outputs
    if [ "$release" = 1 ]; then
        rm -f "build/android/dist/$name.aab" "build/android/dist/$name.apk"
        cp "$outputs/bundle/release/app-release.aab" "build/android/dist/$name.aab"
        # Android installs no unsigned APK, so there is one only with a key.
        if [ -n "${ANDROID_KEYSTORE:-}" ]; then
            cp "$outputs/apk/release/app-release.apk" "build/android/dist/$name.apk"
        else
            echo "warning: $name.aab is not signed. Set ANDROID_KEYSTORE before you send it to Google Play." >&2
        fi
        python3 tools/package/android_check.py "build/android/dist/$name.aab"
        echo "built build/android/dist/$name.aab"
    else
        cp "$outputs/apk/debug/app-debug.apk" "build/android/dist/$name.apk"
        echo "built build/android/dist/$name.apk"
    fi
done
cd build/android/dist
# An incremental build can leave other apps here. Only sign off this invocation's outputs.
set --
for spec in $APPS; do
    for package in "${spec%%:*}.apk" "${spec%%:*}.aab"; do
        case "$release $package" in "0 "*.aab) continue ;; esac
        [ ! -f "$package" ] || set -- "$@" "$package"
    done
done
shasum -a 256 -- "$@" > SHA256SUMS
