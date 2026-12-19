#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
export PATH=/opt/homebrew/bin:/Library/Frameworks/Python.kui/Versions/3.11/bin:$PATH
DEVICE=$(sh tools/ios_simulator.sh)
export KUI_IOS_DEVICE="$DEVICE"
IOS_OUT=build/native-ui-ios IOS_NAME=KestrelNativePicker \
IOS_BUNDLE=com.geronimocastano.kestrelui.nativepicker \
IOS_SOURCE=examples/native-controls/ios_picker.kes tools/package/ios_ipa.sh
xcrun simctl boot "$DEVICE" 2>/dev/null || true
xcrun simctl install "$DEVICE" build/native-ui-ios/KestrelNativePicker.app
xcrun simctl launch "$DEVICE" com.geronimocastano.kestrelui.nativepicker >/dev/null
sleep 2
xcrun simctl io "$DEVICE" screenshot evidence/G20/ios-native-picker.png >/dev/null
idb connect "$DEVICE" >/dev/null
idb ui describe-all --udid "$DEVICE" > evidence/G20/ios-native-picker.json 2>/dev/null || true
idb ui swipe 201 450 201 400 --duration 0.4 --udid "$DEVICE" >/dev/null 2>&1 || true
sleep 0.6
idb ui tap OK --match-key AXLabel --api ax --udid "$DEVICE" >/dev/null 2>&1 || true
sleep 1
xcrun simctl io "$DEVICE" screenshot evidence/G20/ios-native-picker-selected.png >/dev/null
idb ui describe-all --udid "$DEVICE" > evidence/G20/ios-native-picker-selected.json 2>/dev/null || true
echo "wrote iOS native picker evidence"
