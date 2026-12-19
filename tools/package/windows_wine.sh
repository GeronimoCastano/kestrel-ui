#!/usr/bin/env bash
# Smoke the MinGW Windows executables under Wine in an x86_64 container.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq wine64 xvfb mesa-vulkan-drivers >/dev/null
export WINEPREFIX=/tmp/wine KUI_HEADLESS=1 KUI_FRAMES=1
export WINEDEBUG=-all
mkdir -p /out/screens /out/logs
xvfb-run -a -s "-screen 0 1600x1200x24" wineboot -u >/tmp/wineboot.log 2>&1 || true
for app in tempo chat music; do
  cd "/src/build/windows/dist/$app"
  xvfb-run -a -s "-screen 0 1600x1200x24" wine "./$app.exe" \
    >"/out/logs/$app.log" 2>&1 || true
done
ls -lh /out/logs
