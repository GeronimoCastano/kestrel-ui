#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
DEVICE=$(sh tools/ios_simulator.sh)
export KUI_IOS_DEVICE="$DEVICE"
IOS_OUT=build/native-ui-ios IOS_NAME=KestrelNativeTabBar \
IOS_BUNDLE=com.geronimocastano.kestrelui.nativetabs \
IOS_SOURCE=examples/native-controls/tabbar.kes tools/package/ios_ipa.sh
xcrun simctl boot "$DEVICE" 2>/dev/null || true
xcrun simctl install "$DEVICE" build/native-ui-ios/KestrelNativeTabBar.app
xcrun simctl launch --terminate-running-process "$DEVICE" com.geronimocastano.kestrelui.nativetabs >/dev/null
idb connect "$DEVICE" >/dev/null
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
capture() {
    state=$1
    base=$2
    for delay in 1 1 2 3 5; do
        if idb ui describe-all --api axbridge --udid "$DEVICE" > "$stage/$base.json" &&
           python3 tools/ios_tab_evidence.py "$stage/$base.json" "$state"; then
            return 0
        fi
        sleep "$delay"
    done
    return 1
}
capture Home ios-native-tabbar-accessibility
xcrun simctl io "$DEVICE" screenshot "$stage/ios-native-tabbar.png" >/dev/null
idb ui tap Search --match-key AXLabel --api axbridge --udid "$DEVICE" >/dev/null
capture Search ios-native-tabbar-selected
xcrun simctl io "$DEVICE" screenshot "$stage/ios-native-tabbar-selected.png" >/dev/null
cp "$stage"/* evidence/G20/
