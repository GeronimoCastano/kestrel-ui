#!/bin/bash
# Package one project. Platform-specific batch scripts remain usable directly.
set -euo pipefail
usage() {
    echo 'usage: app.sh macos|windows|linux|ios|ios-simulator|android SOURCE NAME [BUNDLE_ID] [PROJECT_ROOT]' >&2
    exit 2
}
(( $# >= 3 && $# <= 5 )) || usage
target=$1
name=$3
[[ $name =~ ^[a-z][a-z0-9]*$ ]] || usage
bundle=${4:-org.example.$name}
[[ $bundle =~ ^[a-zA-Z][a-zA-Z0-9]*(\.[a-zA-Z][a-zA-Z0-9]*)+$ ]] || usage
[[ -f $2 && $2 == *.kes ]] || usage
source="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
project=$(cd "${5:-.}" && pwd)
cd "$(dirname "$0")/../.."
export KESTREL_LIBRARY_PATH="$PWD${KESTREL_LIBRARY_PATH:+:$KESTREL_LIBRARY_PATH}"
export KUI_PROJECT="$project" KUI_SOURCE="$source"
export APP_NAME="$name" APP_ID="$bundle"
export KESTREL=${KESTREL:-../kestrel/target/release/kestrel}
case "$target" in
    macos)
        tools/package/macos_app.sh "$name" "$bundle" ;;
    windows)
        WINDOWS_APPS="$name:single" tools/package/windows_cross.sh ;;
    android)
        ANDROID_BUNDLE="$bundle" ANDROID_APPS="$name:single" tools/package/android_apps.sh ;;
    ios|ios-simulator)
        export IOS_PLATFORM=device
        if [[ $target == ios-simulator ]]; then export IOS_PLATFORM=simulator; fi
        IOS_SOURCE="$source" IOS_NAME="$name" IOS_BUNDLE="$bundle" IOS_OUT="build/$target" tools/package/ios_ipa.sh ;;
    linux)
        [[ $(uname -s) == Linux ]] || { echo 'Run the Linux target on Linux.' >&2; exit 2; }
        arch=$(uname -m)
        out="build/linux-$arch"
        mkdir -p "$out"
        KESTREL_CC="$PWD/tools/package/emit_cc.sh" "$KESTREL" build --root "$project" --target "linux-$arch" \
            --emit-c "$out/$name.c" -o "$out/$name-host" --manifest "$out/$name.json" "$source"
        tools/package/linux_app.sh "$out/$name.c" "$source" "$name" ;;
    *) usage ;;
esac
