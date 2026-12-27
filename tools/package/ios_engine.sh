#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
case "${IOS_PLATFORM:-simulator}" in
    simulator) sdk=iphonesimulator; triplet=${IOS_TRIPLET:-arm64-ios-simulator} ;;
    device) sdk=iphoneos; triplet=${IOS_TRIPLET:-arm64-ios} ;;
    *) echo "Use simulator or device" >&2; exit 2 ;;
esac
out=${IOS_ENGINE_BUILD:-build/ios-engine-$sdk}
cmake -S platform/ios -B "$out" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH \
    -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$sdk" -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 -DVCPKG_ROOT="${VCPKG_ROOT:-$HOME/vcpkg}" \
    -DVCPKG_TRIPLET="$triplet"
cmake --build "$out"
