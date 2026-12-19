#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
NDK=${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/28.2.13676358}
VCPKG=${VCPKG_ROOT:-$HOME/vcpkg}
cmake -S "$ROOT/platform/android/engine" -B "$ROOT/build/android-engine" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG/scripts/buildsystems/vcpkg.cmake" \
    -DVCPKG_CHAINLOAD_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DVCPKG_TARGET_TRIPLET=arm64-android -DVCPKG_HOST_TRIPLET=arm64-osx \
    -DVCPKG_ROOT="$VCPKG" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-31
cmake --build "$ROOT/build/android-engine"
