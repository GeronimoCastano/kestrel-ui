#!/bin/bash
# Package one project. Platform-specific batch scripts remain usable directly.
set -euo pipefail
usage() {
    echo 'usage: app.sh macos|macos-store|windows|windows-store|linux|ios|ios-simulator|ios-store|android|android-store SOURCE NAME [BUNDLE_ID] [PROJECT_ROOT]' >&2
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
    macos|macos-store)
        if [[ $target == macos-store ]]; then export MACOS_STORE=1; fi
        tools/package/macos_app.sh "$name" "$bundle" ;;
    windows|windows-store)
        if [[ $target == windows-store ]]; then export WINDOWS_STORE=1; fi
        WINDOWS_APPS="$name:single" tools/package/windows_cross.sh ;;
    android|android-store)
        if [[ $target == android-store ]]; then export ANDROID_RELEASE=1; fi
        ANDROID_BUNDLE="$bundle" ANDROID_APPS="$name:single" tools/package/android_apps.sh ;;
    ios|ios-simulator|ios-store)
        export IOS_PLATFORM=device
        if [[ $target == ios-simulator ]]; then export IOS_PLATFORM=simulator; fi
        IOS_SOURCE="$source" IOS_NAME="$name" IOS_BUNDLE="$bundle" IOS_OUT="build/$target" tools/package/ios_ipa.sh
        if [[ $target == ios-store ]]; then tools/package/ios_store.sh "build/$target/$name.app"; fi ;;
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
