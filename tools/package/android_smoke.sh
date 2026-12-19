#!/usr/bin/env bash
# Build the Android smoke APK against the cached SDL3 source.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
VERSION="${SDL3_VERSION:-3.4.20}"
SDK="${ANDROID_HOME:-$HOME/Library/Android/sdk}"
NDK_VERSION="${ANDROID_NDK_VERSION:-28.2.13676358}"
JAVA_HOME="${JAVA_HOME:-/Library/Java/JavaVirtualMachines/temurin-21.jdk/Contents/Home}"
export ANDROID_HOME="$SDK"
export ANDROID_SDK_ROOT="$SDK"
export ANDROID_NDK_HOME="$SDK/ndk/$NDK_VERSION"
export JAVA_HOME

CACHE="$ROOT/third_party/cache"
SRC="$CACHE/SDL3-$VERSION"
if [ ! -d "$SRC" ]; then
    mkdir -p "$CACHE"
    curl -L --fail --retry 3 -o "$CACHE/SDL3-$VERSION.tar.gz" \
        "https://github.com/libsdl-org/SDL/releases/download/release-$VERSION/SDL3-$VERSION.tar.gz"
    tar -xzf "$CACHE/SDL3-$VERSION.tar.gz" -C "$CACHE"
fi

ln -sfn "$SRC" "$ROOT/platform/android/app/jni/SDL"
printf 'sdk.dir=%s\n' "$SDK" > "$ROOT/platform/android/local.properties"

cd "$ROOT/platform/android"
./gradlew --no-daemon assembleDebug -PBUILD_WITH_CMAKE

echo "apk: $ROOT/platform/android/app/build/outputs/apk/debug/app-debug.apk"
