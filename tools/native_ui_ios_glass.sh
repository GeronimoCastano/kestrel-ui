#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
DEVICE=$(sh tools/ios_simulator.sh)
export KUI_IOS_DEVICE="$DEVICE"
IOS_OUT=build/native-glass-ios
IOS_NAME=KestrelGlass
IOS_BUNDLE=com.geronimocastano.kestrelui.nativeglass
IOS_SOURCE=examples/native-controls/ios_glass.kes
export IOS_OUT IOS_NAME IOS_BUNDLE IOS_SOURCE
tools/package/ios_ipa.sh
xcrun simctl boot "$DEVICE" 2>/dev/null || true
xcrun simctl install "$DEVICE" "$IOS_OUT/$IOS_NAME.app"
xcrun simctl launch --terminate-running-process "$DEVICE" "$IOS_BUNDLE" >/dev/null
idb connect "$DEVICE" >/dev/null
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
for delay in 1 1 2 3 5; do
    if idb ui describe-all --udid "$DEVICE" > "$stage/ax.json" &&
       grep -q 'Liquid Glass' "$stage/ax.json" && grep -q 'Dismiss' "$stage/ax.json"; then
        break
    fi
    sleep "$delay"
done
xcrun simctl io "$DEVICE" screenshot "$stage/ios-native-glass.png" >/dev/null
idb ui tap Dismiss --match-key AXLabel --api axbridge --udid "$DEVICE" >/dev/null
sleep 1
idb ui describe-all --udid "$DEVICE" > "$stage/ax-dismissed.json"
xcrun simctl io "$DEVICE" screenshot "$stage/ios-native-glass-dismissed.png" >/dev/null
! grep -q 'Liquid Glass' "$stage/ax-dismissed.json"
cp "$stage/ax.json" evidence/G20/ios-native-glass-accessibility.json
cp "$stage/ax-dismissed.json" evidence/G20/ios-native-glass-dismissed-accessibility.json
cp "$stage/ios-native-glass.png" evidence/G20/ios-native-glass.png
cp "$stage/ios-native-glass-dismissed.png" evidence/G20/ios-native-glass-dismissed.png
echo "captured iOS native glass evidence"
