#!/usr/bin/env bash
# Build the iOS simulator smoke app. Reuses a cached SDL3 source tree.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
VERSION="${SDL3_VERSION:-3.4.20}"
CACHE="$ROOT/third_party/cache"
SRC="$CACHE/SDL3-$VERSION"
BUILD="$CACHE/sdl3-ios-$VERSION"
OUT="$ROOT/build/ios/KestrelSmoke.app"

if [ ! -d "$SRC" ]; then
    mkdir -p "$CACHE"
    curl -L --fail --retry 3 -o "$CACHE/SDL3-$VERSION.tar.gz" \
        "https://github.com/libsdl-org/SDL/releases/download/release-$VERSION/SDL3-$VERSION.tar.gz"
    tar -xzf "$CACHE/SDL3-$VERSION.tar.gz" -C "$CACHE"
fi

if [ ! -f "$BUILD/libSDL3.a" ]; then
    cmake -S "$SRC" -B "$BUILD" -G Ninja \
        -DCMAKE_SYSTEM_NAME=iOS \
        -DCMAKE_OSX_SYSROOT=iphonesimulator \
        -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 \
        -DCMAKE_BUILD_TYPE=Release \
        -DSDL_SHARED=OFF -DSDL_STATIC=ON \
        -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_INSTALL=OFF
    cmake --build "$BUILD"
fi

mkdir -p "$OUT"
cp "$ROOT/tools/package/ios/Info.plist" "$OUT/Info.plist"
xcrun --sdk iphonesimulator clang \
    -arch arm64 -mios-simulator-version-min=16.0 -O2 \
    -I"$SRC/include" -I"$SRC/include/SDL3" \
    "$ROOT/engine/tests/mobile_smoke.c" "$BUILD/libSDL3.a" \
    -framework UIKit -framework Metal -framework QuartzCore \
    -framework CoreGraphics -framework Foundation -framework CoreAudio \
    -framework AVFoundation -framework GameController -framework CoreHaptics \
    -framework CoreMotion -framework OpenGLES -framework CoreVideo \
    -framework UniformTypeIdentifiers -framework CoreMedia \
    -framework AudioToolbox -framework CoreFoundation -framework CoreBluetooth \
    -o "$OUT/KestrelSmoke"

echo "built $OUT"
