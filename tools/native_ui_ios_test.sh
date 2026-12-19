#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
DEVICE=$(sh tools/ios_simulator.sh)
export KUI_IOS_DEVICE="$DEVICE"
BUNDLE=com.geronimocastano.kestrelui.axtest
IOS_OUT=build/ios-ax-test IOS_NAME=KestrelAXTest IOS_BUNDLE="$BUNDLE" \
IOS_OBJC_SOURCE=engine/tests/test_accessibility_uikit.m sh tools/package/ios_ipa.sh
xcrun simctl bootstatus "$DEVICE" -b
xcrun simctl install "$DEVICE" build/ios-ax-test/KestrelAXTest.app
log=$(mktemp)
trap 'xcrun simctl terminate "$DEVICE" "$BUNDLE" >/dev/null 2>&1 || true; rm -f "$log"' EXIT
xcrun simctl launch --terminate-running-process --console "$DEVICE" "$BUNDLE" > "$log" 2>&1 &
for delay in 1 1 2 2 4 5; do
    if grep -q '^UIKit accessibility tests:' "$log"; then
        cat "$log"
        grep -q '^UIKit accessibility tests: 0 failures$' "$log" || exit 1
        cp "$log" evidence/G20/uikit-accessibility/runtime.log
        exit 0
    fi
    sleep "$delay"
done
cat "$log" >&2
exit 1
