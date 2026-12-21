#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$ROOT"
KESTREL=${KESTREL:-../kestrel/target/release/kestrel}
V=${VCPKG_PREFIX:-$HOME/vcpkg/installed/x64-mingw-static}
OUT=build/windows
mkdir -p "$OUT"

cmake -S platform/windows -B "$OUT/engine" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_SYSTEM_NAME=Windows \
        -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
        -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ \
        -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres \
        -DCMAKE_TOOLCHAIN_FILE="$HOME/vcpkg/scripts/buildsystems/vcpkg.cmake" \
        -DVCPKG_TARGET_TRIPLET=x64-mingw-static -DVCPKG_HOST_TRIPLET=arm64-osx \
        -DVCPKG_ROOT="$HOME/vcpkg" -DVCPKG_TRIPLET=x64-mingw-static
cmake --build "$OUT/engine"

# WINDOWS_APPS picks the apps, as name:source pairs; tempo is apps/tempo.
APPS=${WINDOWS_APPS:-"tempo:apps/tempo/tempo.kes chat:apps/chat/app.kes music:apps/kmusic/app.kes"}
for spec in $APPS; do
    name=${spec%%:*}
    source=${KUI_SOURCE:-${spec#*:}}
    LIBRARY_PATH="$ROOT/build/engine:$ROOT/build/yoga:$ROOT/build/third_party/quickjs:/opt/homebrew/lib" \
        "$KESTREL" build --root "${KUI_PROJECT:-.}" --manifest "$OUT/$name.json" --target windows-x86_64 --emit-c "$OUT/$name.c" --link kui --link yogacore --link c++ \
        --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
        --link sqlite3 "$source" >/dev/null
    { printf '#include <SDL3/SDL_main.h>\n'; cat "$OUT/$name.c"; } > "$OUT/$name-win.c"
    x86_64-w64-mingw32-gcc -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -I"$V/include" -I"$V/include/freetype2" \
        -I"$V/include/harfbuzz" -I"$V/include/fribidi" -Iengine/include \
        "$OUT/$name-win.c" "$OUT/engine/libkui.a" "$OUT/engine/yoga/libyogacore.a" \
        "$V/lib/libSDL3.a" "$V/lib/libharfbuzz.a" "$V/lib/libfreetype.a" \
        "$V/lib/libfribidi.a" "$V/lib/libunibreak.a" "$V/lib/libsqlite3.a" \
        "$V/lib/libpng16.a" "$V/lib/libbz2.a" "$V/lib/libbrotlidec.a" \
        "$V/lib/libbrotlicommon.a" "$V/lib/libzs.a" \
        -Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic -mwindows -lm \
        -lkernel32 -luser32 -lgdi32 -ldwmapi -lcomdlg32 -lwinmm -limm32 -lole32 -loleaut32 -lversion \
        -luuid -ladvapi32 -lsetupapi -lshell32 -ldinput8 -lws2_32 -lbcrypt -o "$OUT/$name.exe"
    rm -rf "$OUT/dist/$name"
    mkdir -p "$OUT/dist/$name"
    # The package carries this app's assets only, and an exe without symbols.
    x86_64-w64-mingw32-strip -o "$OUT/dist/$name/$name.exe" "$OUT/$name.exe"
    tools/package/copy_assets.sh "$source" "$OUT/dist/$name" "$OUT/$name.json"
    echo "built $OUT/dist/$name/$name.exe"
done

cd "$OUT/dist"
for spec in $APPS; do
    name=${spec%%:*}
    rm -f "$name-windows-x64.zip"
    zip -qr "$name-windows-x64.zip" "$name"
done
# An incremental build can leave other apps here. Only sign off this invocation's outputs.
set --
for spec in $APPS; do set -- "$@" "${spec%%:*}-windows-x64.zip"; done
shasum -a 256 -- "$@" > SHA256SUMS
