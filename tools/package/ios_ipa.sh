#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$ROOT"
KESTREL=${KESTREL:-../kestrel/target/release/kestrel}
IOS_PLATFORM=${IOS_PLATFORM:-simulator}
case "$IOS_PLATFORM" in
    simulator)
        DEFAULT_VCPKG="${VCPKG_ROOT:-$HOME/vcpkg}/installed/arm64-ios-simulator"
        IOS_SDK=iphonesimulator
        IOS_VERSION_FLAG="-mios-simulator-version-min=16.0"
        ;;
    device)
        DEFAULT_VCPKG="${VCPKG_ROOT:-$HOME/vcpkg}/installed/arm64-ios"
        IOS_SDK=iphoneos
        IOS_VERSION_FLAG="-miphoneos-version-min=16.0"
        ;;
    *) echo "unsupported IOS_PLATFORM=$IOS_PLATFORM (use simulator or device)" >&2; exit 2 ;;
esac
IOS_ENGINE_BUILD=${IOS_ENGINE_BUILD:-build/ios-engine-$IOS_SDK}
V=${VCPKG_PREFIX:-$DEFAULT_VCPKG}
SDL=${SDL_PREFIX:-$V/lib}
SOURCE=${IOS_SOURCE:-apps/tempo/tempo.kes}
NAME=${IOS_NAME:-KestrelMusic}
BUNDLE=${IOS_BUNDLE:-com.geronimocastano.kestrelui.music}
ICON_SOURCE=${IOS_ICON_SOURCE:-}
OUT=${IOS_OUT:-build/ios}
APP="$OUT/$NAME.app"
mkdir -p "$OUT"
IOS_ENGINE_BUILD="$IOS_ENGINE_BUILD" tools/package/ios_engine.sh

if [ -n "${IOS_OBJC_SOURCE:-}" ]; then
    COMPILE_SOURCE="$OUT/$NAME-ios.m"
    cp "$IOS_OBJC_SOURCE" "$COMPILE_SOURCE"
    OBJC_FLAGS=-fobjc-arc
else
LIBRARY_PATH="$ROOT/build/engine:$ROOT/build/yoga:$ROOT/build/third_party/quickjs:/opt/homebrew/lib" \
    "$KESTREL" build --root "${KUI_PROJECT:-.}" --manifest "$OUT/$NAME.json" --target ios --emit-c "$OUT/$NAME.c" --link kui --link kui_quickjs --link yogacore --link c++ \
    --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
    --link sqlite3 "$SOURCE" >/dev/null
{ printf '#include <SDL3/SDL_main.h>\n'; cat "$OUT/$NAME.c"; } > "$OUT/$NAME-ios.c"

    COMPILE_SOURCE="$OUT/$NAME-ios.c"
    OBJC_FLAGS=
fi

rm -rf "$APP"
# Only the assets this app loads (tools/package/assets.py); iOS supplies the script fallback faces.
if [ -n "${IOS_OBJC_SOURCE:-}" ]; then
    tools/package/copy_assets.sh "$SOURCE" "$APP"
else
    tools/package/copy_assets.sh "$SOURCE" "$APP" "$OUT/$NAME.json"
fi
ICON_PLIST=""
if [ -n "$ICON_SOURCE" ] && [ -f "$ICON_SOURCE" ]; then
    for spec in 120:Icon-60@2x 152:Icon-76@2x 167:Icon-83.5@2x 180:Icon-60@3x 1024:Icon-1024; do
        size=${spec%%:*}; name=${spec#*:}
        sips -z "$size" "$size" "$ICON_SOURCE" --out "$APP/$name.png" >/dev/null 2>&1
    done
    ICON_PLIST='<key>CFBundleIconFiles</key><array><string>Icon-60</string><string>Icon-76</string><string>Icon-83.5</string><string>Icon-1024</string></array>'
fi
cat > "$APP/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>$NAME</string>
<key>CFBundleIdentifier</key><string>$BUNDLE</string>
<key>CFBundleName</key><string>$NAME</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>1.0.0</string>
<key>CFBundleVersion</key><string>1</string>
<key>MinimumOSVersion</key><string>16.0</string>
$ICON_PLIST
<key>NSAppTransportSecurity</key><dict><key>NSAllowsLocalNetworking</key><true/></dict>
<key>UIApplicationSupportsIndirectInputEvents</key><true/>
<key>UIViewControllerBasedStatusBarAppearance</key><false/>
<key>CADisableMinimumFrameDurationOnPhone</key><true/>
<key>UILaunchScreen</key><dict/>
<key>UIDeviceFamily</key><array><integer>1</integer><integer>2</integer></array>
<key>UIRequiresFullScreen</key><true/>
<key>UISupportedInterfaceOrientations</key><array><string>UIInterfaceOrientationPortrait</string></array>
<key>UISupportedInterfaceOrientations~ipad</key><array><string>UIInterfaceOrientationPortrait</string></array>
</dict></plist>
PLIST
# An app that shows its sound on the lock screen plays on behind other apps.
if grep -q 'kk_player_show(' "$COMPILE_SOURCE"; then APP_PLAYS_ON=1; export APP_PLAYS_ON; fi
# iOS ends an app that asks for a face without a reason.
if grep -q 'kk_unlock(\|kk_biometry_request(' "$COMPILE_SOURCE"; then
    APP_UNLOCK=${APP_UNLOCK:-Checks that it is you}; export APP_UNLOCK
fi
if grep -q 'kk_camera_open(\|kk_camera_start(' "$COMPILE_SOURCE"; then
    APP_CAMERA=${APP_CAMERA:-Shows what your camera sees}; export APP_CAMERA
fi
python3 tools/package/associations.py ios-plist "$APP/Info.plist"

# The Keychain needs to know which app asks. A device build learns it from its signature
# (ios_sign_device.sh); the simulator reads it from the program, where Xcode puts it too.
ENTITLEMENTS=
if [ "${IOS_PLATFORM:-device}" = simulator ]; then
    RIGHTS=
    if grep -q 'kk_push_open(' "$COMPILE_SOURCE"; then RIGHTS='<key>aps-environment</key><string>development</string>'; fi
    printf '<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict><key>application-identifier</key><string>SIMULATOR0.%s</string>%s</dict></plist>\n' "$BUNDLE" "$RIGHTS" > "$OUT/$NAME.entitlements"
    ENTITLEMENTS="-Wl,-sectcreate,__TEXT,__entitlements,$OUT/$NAME.entitlements"
fi

# kui.store is written in Swift, whose libraries are part of iOS.
STORE_FLAGS=
if grep -q 'kk_store_open(' "$COMPILE_SOURCE"; then
    STORE_FLAGS="-L$(xcrun --sdk "$IOS_SDK" --show-sdk-path)/usr/lib/swift -framework StoreKit"
fi

# The files beside the C headers that the app imports.
NATIVE=
if [ -z "${IOS_OBJC_SOURCE:-}" ]; then
    case "$IOS_SDK" in iphonesimulator) SUFFIX=-simulator ;; *) SUFFIX= ;; esac
    NATIVE=$(python3 tools/package/native.py apple "$OUT/$NAME-native" "$OUT/$NAME.json" "$IOS_SDK" "arm64-apple-ios16.0$SUFFIX")
fi

xcrun --sdk "$IOS_SDK" clang -arch arm64 "$IOS_VERSION_FLAG" -O2 \
    -Ithird_party/cache/SDL3-3.4.20/include -I"$V/include" -I"$V/include/freetype2" \
    -I"$V/include/harfbuzz" -I"$V/include/fribidi" -Iengine/include \
    $OBJC_FLAGS -Iengine/src "$COMPILE_SOURCE" $NATIVE "$IOS_ENGINE_BUILD/libkui.a" \
    "$IOS_ENGINE_BUILD/quickjs/libkui_quickjs.a" \
    "$IOS_ENGINE_BUILD/yoga/libyogacore.a" "$SDL/libSDL3.a" \
    "$V/lib/libharfbuzz.a" "$V/lib/libfreetype.a" "$V/lib/libfribidi.a" \
    "$V/lib/libunibreak.a" "$V/lib/libsqlite3.a" "$V/lib/libpng16.a" \
    "$V/lib/libbz2.a" "$V/lib/libbrotlidec.a" "$V/lib/libbrotlicommon.a" \
    "$V/lib/libz.a" -lc++ -framework UIKit -framework UserNotifications -framework Metal -framework QuartzCore \
    -framework CoreGraphics -framework CoreText -framework Foundation -framework CoreAudio -framework AVFoundation -framework Security \
    -framework GameController -framework CoreHaptics -framework CoreMotion -framework OpenGLES \
    -framework CoreVideo -framework UniformTypeIdentifiers -framework CoreMedia \
    -framework AudioToolbox -framework CoreFoundation -framework CoreBluetooth \
    $STORE_FLAGS $ENTITLEMENTS -o "$APP/$NAME"

rm -rf "$OUT/Payload" "$OUT/$NAME.ipa"
mkdir -p "$OUT/Payload"
cp -R "$APP" "$OUT/Payload/"
(cd "$OUT" && zip -qry "$NAME.ipa" Payload)
(cd "$OUT" && shasum -a 256 "$NAME.ipa" > "$NAME.ipa.sha256")
echo "built $OUT/$NAME.ipa"
