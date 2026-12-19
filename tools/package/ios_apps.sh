#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$ROOT"
for spec in ${IOS_APPS:-"tempo:apps/tempo/tempo.kes"}; do
    name=${spec%%:*}
    source=${spec#*:}
    case "$name" in
        tempo) cap=Tempo ;; chat) cap=Chat ;; music) cap=Music ;;
        *) cap=$(printf '%s' "$name" | awk '{print toupper(substr($0,1,1)) substr($0,2)}') ;;
    esac
    IOS_ICON_SOURCE="${IOS_ICON_SOURCE:-assets/app/$name.png}" \
    IOS_NAME="Kestrel$cap" \
    IOS_BUNDLE="com.geronimocastano.kestrelui.$name" \
    IOS_SOURCE="$source" tools/package/ios_ipa.sh
done
