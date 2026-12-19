#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
DEVICE=$(sh tools/ios_simulator.sh)
export KUI_IOS_DEVICE="$DEVICE"
IOS_OUT=build/native-glass-cluster-ios
IOS_NAME=KestrelGlassCluster
IOS_BUNDLE=com.geronimocastano.kestrelui.nativeglasscluster
IOS_SOURCE=examples/native-controls/ios_glass_cluster.kes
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
       grep -q 'Approve' "$stage/ax.json" && grep -q 'Later' "$stage/ax.json"; then
        break
    fi
    sleep "$delay"
done
xcrun simctl io "$DEVICE" screenshot "$stage/ios-native-glass-cluster.png" >/dev/null
idb ui tap Approve --match-key AXLabel --api axbridge --udid "$DEVICE" >/dev/null
sleep 1
idb ui describe-all --udid "$DEVICE" > "$stage/ax-selected.json"
xcrun simctl io "$DEVICE" screenshot "$stage/ios-native-glass-cluster-selection.png" >/dev/null
grep -q 'Selected: Approve' "$stage/ax-selected.json"
! grep -q 'kestrel.native.glass.cluster.first' "$stage/ax-selected.json"
xcrun simctl launch --terminate-running-process "$DEVICE" "$IOS_BUNDLE" >/dev/null
for delay in 1 1 2 3 5; do
    if idb ui describe-all --udid "$DEVICE" > "$stage/ax-again.json" &&
       grep -q 'Approve' "$stage/ax-again.json" && grep -q 'Later' "$stage/ax-again.json"; then
        break
    fi
    sleep "$delay"
done
idb ui tap 20 780 --udid "$DEVICE" >/dev/null
sleep 1
idb ui describe-all --udid "$DEVICE" > "$stage/ax-dismissed.json"
xcrun simctl io "$DEVICE" screenshot "$stage/ios-native-glass-cluster-dismissed.png" >/dev/null
! grep -q 'Approve' "$stage/ax-dismissed.json"
! grep -q 'Later' "$stage/ax-dismissed.json"
cp "$stage/ax.json" evidence/G20/ios-native-glass-cluster-accessibility.json
cp "$stage/ax-selected.json" evidence/G20/ios-native-glass-cluster-selection-accessibility.json
cp "$stage/ax-dismissed.json" evidence/G20/ios-native-glass-cluster-dismissed-accessibility.json
cp "$stage/ios-native-glass-cluster.png" evidence/G20/ios-native-glass-cluster.png
cp "$stage/ios-native-glass-cluster-selection.png" evidence/G20/ios-native-glass-cluster-selection.png
cp "$stage/ios-native-glass-cluster-dismissed.png" evidence/G20/ios-native-glass-cluster-dismissed.png
echo "captured iOS native glass cluster evidence"
