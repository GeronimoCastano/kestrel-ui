#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
export PATH=/opt/homebrew/bin:/Library/Frameworks/Python.kui/Versions/3.11/bin:$PATH
DEVICE=$(sh tools/ios_simulator.sh)
export KUI_IOS_DEVICE="$DEVICE"
IOS_OUT=build/native-ui-ios IOS_NAME=KestrelNativeList \
IOS_BUNDLE=com.geronimocastano.kestrelui.nativelist \
IOS_SOURCE=examples/native-controls/ios_list.kes tools/package/ios_ipa.sh
xcrun simctl boot "$DEVICE" 2>/dev/null || true
xcrun simctl install "$DEVICE" build/native-ui-ios/KestrelNativeList.app
xcrun simctl launch "$DEVICE" com.geronimocastano.kestrelui.nativelist >/dev/null
sleep 4
xcrun simctl io "$DEVICE" screenshot evidence/G20/ios-native-list.png >/dev/null
idb connect "$DEVICE" >/dev/null
idb ui describe-all --udid "$DEVICE" > evidence/G20/ios-native-list.json 2>/dev/null || true
idb ui tap "All messages" --match-key AXLabel --api ax --udid "$DEVICE" >/dev/null 2>&1 || true
sleep 0.5
idb ui tap OK --match-key AXLabel --api ax --udid "$DEVICE" >/dev/null 2>&1 || true
sleep 1
xcrun simctl io "$DEVICE" screenshot evidence/G20/ios-native-list-selected.png >/dev/null
idb ui describe-all --udid "$DEVICE" > evidence/G20/ios-native-list-selected.json 2>/dev/null || true
echo "wrote iOS native list evidence"
