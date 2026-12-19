#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
DEVICE=$(sh tools/ios_simulator.sh)
export KUI_IOS_DEVICE="$DEVICE"
IOS_OUT=build/native-ui-ios IOS_NAME=KestrelNativeToggle \
IOS_BUNDLE=com.geronimocastano.kestrelui.nativetoggle \
IOS_SOURCE=examples/native-controls/ios_toggle.kes tools/package/ios_ipa.sh
xcrun simctl boot "$DEVICE" 2>/dev/null || true
xcrun simctl install "$DEVICE" build/native-ui-ios/KestrelNativeToggle.app
xcrun simctl launch "$DEVICE" com.geronimocastano.kestrelui.nativetoggle >/dev/null
sleep 2
xcrun simctl io "$DEVICE" screenshot evidence/G20/ios-native-toggle.png >/dev/null
idb connect "$DEVICE" >/dev/null
idb ui describe-all --udid "$DEVICE" > evidence/G20/ios-native-toggle.json 2>/dev/null || true
idb ui tap AXCheckBox --match-key role --api ax --udid "$DEVICE" >/dev/null 2>&1 || true
sleep 0.4
idb ui tap OK --match-key AXLabel --api ax --udid "$DEVICE" >/dev/null 2>&1 || true
sleep 1
xcrun simctl io "$DEVICE" screenshot evidence/G20/ios-native-toggle-off.png >/dev/null
idb ui describe-all --udid "$DEVICE" > evidence/G20/ios-native-toggle-off.json 2>/dev/null || true
echo "wrote iOS native switch evidence"
