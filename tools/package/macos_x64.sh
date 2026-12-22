#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$ROOT"
KESTREL=${KESTREL:-../kestrel/target/release/kestrel}
V=${VCPKG_PREFIX:-$HOME/vcpkg/installed/x64-osx}
OUT=build/macos-x64
mkdir -p "$OUT"

cmake -S platform/macos -B "$OUT/engine" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_ARCHITECTURES=x86_64 \
        -DCMAKE_TOOLCHAIN_FILE="$HOME/vcpkg/scripts/buildsystems/vcpkg.cmake" \
        -DVCPKG_TARGET_TRIPLET=x64-osx -DVCPKG_HOST_TRIPLET=arm64-osx \
        -DVCPKG_ROOT="$HOME/vcpkg" -DVCPKG_TRIPLET=x64-osx
cmake --build "$OUT/engine"

for spec in tempo:apps/tempo/tempo.kes chat:apps/chat/app.kes music:apps/kmusic/app.kes; do
    name=${spec%%:*}
    source=${spec#*:}
    LIBRARY_PATH="$ROOT/build/engine:$ROOT/build/yoga:$ROOT/build/third_party/quickjs:/opt/homebrew/lib" \
        "$KESTREL" build --target macos-x86_64 --emit-c "$OUT/$name.c" --link kui --link yogacore --link c++ \
        --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
        --link sqlite3 "$source" >/dev/null
    xcrun clang -arch x86_64 -O2 -I"$V/include" -I"$V/include/freetype2" \
        -I"$V/include/harfbuzz" -I"$V/include/fribidi" -Iengine/include \
        "$OUT/$name.c" "$OUT/engine/libkui.a" "$OUT/engine/yoga/libyogacore.a" \
        "$OUT/engine/quickjs/libkui_quickjs.a" \
        "$V/lib/libSDL3.a" "$V/lib/libharfbuzz.a" "$V/lib/libfreetype.a" \
        "$V/lib/libfribidi.a" "$V/lib/libunibreak.a" "$V/lib/libsqlite3.a" \
        "$V/lib/libpng16.a" "$V/lib/libbz2.a" "$V/lib/libbrotlidec.a" \
        "$V/lib/libbrotlicommon.a" "$V/lib/libz.a" -lc++ \
        -framework CoreMedia -framework CoreVideo -framework Cocoa -framework IOKit \
        -framework ForceFeedback -framework Carbon -framework CoreAudio \
        -framework AudioToolbox -framework AVFoundation -framework Foundation \
        -framework GameController -framework Metal -framework QuartzCore \
        -weak_framework CoreHaptics -weak_framework UniformTypeIdentifiers \
        -framework CoreBluetooth -framework Security -lpthread -lm -o "$OUT/$name"
    echo "built $OUT/$name"
done
