#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
DEVICE=$(sh tools/ios_simulator.sh)
export KUI_IOS_DEVICE="$DEVICE"
IOS_OUT=build/native-ui-ios IOS_NAME=KestrelNativeNotify \
IOS_BUNDLE=com.geronimocastano.kestrelui.nativenotify \
IOS_SOURCE=examples/native-controls/ios_notify.kes tools/package/ios_ipa.sh
xcrun simctl boot "$DEVICE" 2>/dev/null || true
xcrun simctl install "$DEVICE" build/native-ui-ios/KestrelNativeNotify.app
xcrun simctl launch "$DEVICE" com.geronimocastano.kestrelui.nativenotify >/dev/null
sleep 2
idb connect "$DEVICE" >/dev/null
if idb ui describe-all --udid "$DEVICE" 2>/dev/null | grep -q "Would Like to Send You Notifications"; then
    idb ui tap Allow --match-key AXLabel --api ax --udid "$DEVICE" >/dev/null || true
    sleep 1
fi
idb ui tap "Post notification" --match-key AXLabel --api ax --udid "$DEVICE" >/dev/null
sleep 1
idb ui button HOME --udid "$DEVICE" >/dev/null
sleep 1
xcrun simctl io "$DEVICE" screenshot evidence/G20/ios-native-notification.png >/dev/null
echo "wrote iOS notification evidence"
