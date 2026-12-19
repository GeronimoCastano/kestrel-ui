#!/bin/sh
# Run only after the owner authorizes a physical iPhone. Never use Continuity Camera.
set -eu
if [ -z "${IOS_DEVICE_UDID:-}" ]; then
    echo "Set IOS_DEVICE_UDID to the device identifier from: xcrun devicectl list devices" >&2
    exit 2
fi
for name in Chat Music Harness Meetings Editor; do
    app="build/ios/Kestrel${name}.app"
    bundle="com.geronimocastano.kestrelui.$(printf '%s' "$name" | tr '[:upper:]' '[:lower:]')"
    if [ ! -d "$app" ]; then
        echo "missing $app" >&2
        exit 1
    fi
    xcrun devicectl device install app --device "$IOS_DEVICE_UDID" "$app"
    xcrun devicectl device process launch --device "$IOS_DEVICE_UDID" "$bundle"
done
