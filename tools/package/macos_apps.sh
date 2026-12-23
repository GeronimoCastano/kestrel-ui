#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${MACOS_APPS_OUT:-$ROOT/build/apps}"
cd "$ROOT"
mkdir -p "$OUT"
make -s app.chat app.kmusic
# Chat talks to WhatsApp through a small helper. Without Rust the app still builds and its demo works.
HELPER="$ROOT/build/chat-bridge/release/kestrel-chat-bridge"
if command -v cargo >/dev/null 2>&1; then
    make -s app.chat.bridge
elif [ ! -x "$HELPER" ]; then
    echo "cargo not found: Kestrel Chat is built with its demo only" >&2
fi

bundle() {
    local name="$1" exe="$2" id="$3" icon="${4:-}"
    local app="$OUT/$name.app"
    rm -rf "$app"
    mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources/assets"
    cp "$ROOT/build/$exe" "$app/Contents/MacOS/$exe"
    cp -R "$ROOT/assets/icons" "$app/Contents/Resources/assets/icons"
    cp -R "$ROOT/assets/fonts" "$app/Contents/Resources/assets/fonts"
    cp -R "$ROOT/assets/licenses" "$app/Contents/Resources/assets/licenses"
    if [ "$exe" = "chat" ] && [ -x "$HELPER" ]; then
        cp "$HELPER" "$app/Contents/MacOS/kestrel-chat-bridge"
        if command -v cargo >/dev/null 2>&1; then
            python3 tools/package/helper_notices.py > "$app/Contents/Resources/assets/licenses/chat-helper.txt"
        fi
    fi
    if [ "$exe" = "kmusic" ]; then
        cp -R "$ROOT/assets/kmusic" "$app/Contents/Resources/assets/kmusic"
    fi
    local icon_entry="" microphone_entry=""
    if [ "$exe" = "chat" ]; then
        microphone_entry="<key>NSMicrophoneUsageDescription</key><string>Kestrel Chat records the voice messages you send.</string>"
    fi
    if [ -n "$icon" ] && [ -f "$ROOT/assets/app/$icon.icns" ]; then
        cp "$ROOT/assets/app/$icon.icns" "$app/Contents/Resources/$icon.icns"
        icon_entry="<key>CFBundleIconFile</key><string>$icon</string>"
    fi
    cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>$exe</string>
<key>CFBundleIdentifier</key><string>$id</string>
<key>CFBundleName</key><string>$name</string>
<key>CFBundleDisplayName</key><string>$name</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>1.0.0</string>
<key>CFBundleVersion</key><string>1</string>
<key>LSMinimumSystemVersion</key><string>13.0</string>
$icon_entry
$microphone_entry
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST
    if command -v dylibbundler >/dev/null 2>&1; then
        dylibbundler -od -b -x "$app/Contents/MacOS/$exe" -d "$app/Contents/Frameworks" \
            -p "@executable_path/../Frameworks" >/dev/null
    fi
    codesign --force --deep --sign - "$app" >/dev/null 2>&1 || true
    echo "built $app"
}

bundle "Kestrel Chat" chat com.geronimocastano.kestrelui.chat chat
bundle "Kestrel Music" kmusic com.geronimocastano.kestrelui.music music
