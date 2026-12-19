#!/bin/sh
# Resolve a concrete UDID for both simctl and idb.
set -eu
if [ -n "${KUI_IOS_DEVICE:-}" ] && [ "$KUI_IOS_DEVICE" != booted ]; then
    printf '%s\n' "$KUI_IOS_DEVICE"
    exit 0
fi
xcrun simctl list devices available -j | python3 -c '
import json, sys
devices = [d for runtime, entries in json.load(sys.stdin)["devices"].items()
           if ".iOS-" in runtime for d in entries if d["state"] == "Booted"]
if len(devices) != 1:
    sys.exit("Boot one iOS simulator or set KUI_IOS_DEVICE to a simulator UDID.")
print(devices[0]["udid"])
'
