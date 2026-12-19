#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
DEVICE=${KUI_IOS_DEVICE:-booted}
IOS_OUT=build/native-ui-ios \
IOS_NAME=KestrelNativeUI \
IOS_BUNDLE=com.geronimocastano.kestrelui.nativeui \
IOS_SOURCE=examples/native-controls/mobile.kes \
    tools/package/ios_ipa.sh
xcrun simctl boot "$DEVICE" 2>/dev/null || true
xcrun simctl install "$DEVICE" build/native-ui-ios/KestrelNativeUI.app
xcrun simctl launch "$DEVICE" com.geronimocastano.kestrelui.nativeui >/dev/null
sleep 3
xcrun simctl io "$DEVICE" screenshot evidence/G20/ios-native-alert.png >/dev/null
echo "wrote evidence/G20/ios-native-alert.png"
