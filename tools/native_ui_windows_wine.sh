#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
export PATH=/opt/homebrew/bin:$PATH
WINE="/Applications/Wine Stable.app/Contents/Resources/wine/bin/wine"
if [ ! -x "$WINE" ]; then
    echo "Wine is not installed" >&2
    exit 1
fi
export WINEPREFIX="${WINEPREFIX:-$HOME/.wine-kestrel}"
export WINEDEBUG=-all
"$WINE" build/windows/native-demo/windows_alert.exe >/tmp/kestrel-windows-alert.log 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT INT TERM
sleep 8
wid=$(/Library/Frameworks/Python.kui/Versions/3.11/bin/python3 - <<'PY'
import Quartz
for window in Quartz.CGWindowListCopyWindowInfo(Quartz.kCGWindowListOptionAll,
                                                Quartz.kCGNullWindowID):
    title = window.get('kCGWindowName', '')
    owner = window.get('kCGWindowOwnerName', '')
    if 'Native Windows alert' in title:
        print(window.get('kCGWindowNumber'))
        break
PY
)
if [ -z "$wid" ]; then
    echo "Windows alert window not found" >&2
    exit 1
fi
screencapture -x -o -l "$wid" evidence/G20/windows-native-alert.png
echo "wrote evidence/G20/windows-native-alert.png"
