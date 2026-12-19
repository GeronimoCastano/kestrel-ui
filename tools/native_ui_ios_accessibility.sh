#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
DEVICE=$(sh tools/ios_simulator.sh)
export KUI_IOS_DEVICE="$DEVICE"
command -v idb >/dev/null 2>&1 || { echo "idb is required" >&2; exit 1; }
tools/native_ui_ios_demo.sh
idb connect "$DEVICE" >/dev/null
sleep 1
idb ui describe-all --udid "$DEVICE" > evidence/G20/ios-alert-accessibility.json
idb ui tap Continue --match-key AXLabel --udid "$DEVICE" >/dev/null
sleep 1
idb ui describe-all --udid "$DEVICE" > evidence/G20/ios-app-accessibility.json
idb ui tap "Open native alert" --match-key AXLabel --api ax --udid "$DEVICE" >/dev/null
sleep 2
xcrun simctl io "$DEVICE" screenshot evidence/G20/ios-native-alert-reopened.png >/dev/null
idb ui describe-all --udid "$DEVICE" > evidence/G20/ios-alert-reopened-accessibility.json
echo "wrote iOS accessibility and behaviour evidence"
