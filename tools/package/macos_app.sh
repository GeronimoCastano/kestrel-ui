#!/bin/bash
# Package one app as a universal, self-contained macOS bundle and disk image.
#
# macos_app.kes builds for this Mac with its Homebrew libraries, which need this macOS or a later
# one. This script links static vcpkg libraries for MACOS_MINIMUM instead, so the app runs on Macs
# other than the one that built it. Install them once:
#   vcpkg install --overlay-triplets=tools/package/triplets \
#       {sdl3,freetype,harfbuzz,fribidi,libunibreak,sqlite3}:{kui-arm64-osx,kui-x64-osx}
#
# app.sh macos sets KUI_SOURCE and KUI_PROJECT and passes the name and bundle ID. APP_TITLE, APP_VERSION and
# APP_ICON (.icns) are optional. MACOS_ARCHS limits the build to one architecture.
set -euo pipefail
cd "$(dirname "$0")/../.."
name=$1 bundle=$2 source=${KUI_SOURCE:?} project=${KUI_PROJECT:?}
title=${APP_TITLE:-$name}
version=${APP_VERSION:-1.0.0}
minimum=${MACOS_MINIMUM:-13.0}
kestrel=${KESTREL:-../kestrel/target/release/kestrel}
vcpkg=${VCPKG_ROOT:-$HOME/vcpkg}
out=build/macos
work="$out/$name"
mkdir -p "$work" "$out/dist"

build() { # architecture, vcpkg triplet, Kestrel target
    local arch=$1 prefix="$vcpkg/installed/$2"
    cmake -S platform/macos -B "$out/engine-$arch" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_ARCHITECTURES="$arch" -DCMAKE_OSX_DEPLOYMENT_TARGET="$minimum" \
        -DCMAKE_TOOLCHAIN_FILE="$vcpkg/scripts/buildsystems/vcpkg.cmake" \
        -DVCPKG_OVERLAY_TRIPLETS="$PWD/tools/package/triplets" \
        -DVCPKG_TARGET_TRIPLET="$2" -DVCPKG_ROOT="$vcpkg" -DVCPKG_TRIPLET="$2" >/dev/null
    cmake --build "$out/engine-$arch"
    local host=()
    [[ $arch != "$(uname -m)" ]] || host=(-o "$work/host")
    KESTREL_CC="$PWD/$work/cc" "$kestrel" build --root "$project" --target "$3" --emit-c "$work/$arch.c" \
        --manifest "$work/resources.json" ${host[@]+"${host[@]}"} "$source"
    xcrun clang -arch "$arch" -mmacosx-version-min="$minimum" -O2 -Wl,-dead_strip -Iengine/include \
        "$work/$arch.c" "$out/engine-$arch/libkui.a" "$out/engine-$arch/yoga/libyogacore.a" \
        "$out/engine-$arch/quickjs/libkui_quickjs.a" \
        "$prefix"/lib/lib{SDL3,harfbuzz,freetype,fribidi,unibreak,sqlite3,png16,bz2,brotlidec,brotlicommon,z}.a -lc++ \
        -framework CoreMedia -framework CoreVideo -framework Cocoa -framework IOKit \
        -framework ForceFeedback -framework Carbon -framework CoreAudio \
        -framework AudioToolbox -framework AVFoundation -framework Foundation \
        -framework GameController -framework Metal -framework QuartzCore \
        -framework LocalAuthentication -framework ImageIO -framework CoreText \
        -weak_framework CoreHaptics -weak_framework UniformTypeIdentifiers -weak_framework UserNotifications \
        -framework CoreBluetooth -lpthread -lm -o "$work/$arch"
    strip -x "$work/$arch"
}

# The compiler links a program for its own architecture as well as writing its C. The link below
# replaces that one, for an older macOS, so its C compiler skips it.
cat > "$work/cc" <<'SHIM'
#!/bin/bash
if [[ " $* " == *" -lkui "* ]]; then
    while [[ $1 != -o ]]; do shift; done
    exec touch "$2"
fi
exec xcrun clang "$@"
SHIM
chmod +x "$work/cc"

programs=()
for arch in ${MACOS_ARCHS:-arm64 x86_64}; do
    case "$arch" in
        arm64) build arm64 kui-arm64-osx macos-aarch64 ;;
        x86_64) build x86_64 kui-x64-osx macos-x86_64 ;;
        *) echo "unknown architecture: $arch" >&2; exit 2 ;;
    esac
    programs+=("$work/$arch")
done
[[ $arch == arm64 ]] && triplet=kui-arm64-osx || triplet=kui-x64-osx

stage="$work/stage"
app="$stage/$title.app"
rm -rf "$stage"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
lipo -create "${programs[@]}" -output "$app/Contents/MacOS/$name"
tools/package/copy_assets.sh "$source" "$app/Contents/Resources"
# Programs find declared resources beside themselves, but codesign wants only code there.
python3 tools/package/resources.py "$project" "$work/resources.json" "$app/Contents/Resources/files"
for entry in "$app"/Contents/Resources/files/*; do
    [[ ! -e $entry ]] || ln -s "../Resources/files/$(basename "$entry")" "$app/Contents/MacOS/"
done
tools/package/library_licenses.sh "$vcpkg/installed/$triplet" "$app/Contents/Resources/licenses"
plist="$app/Contents/Info.plist"
set_key() { /usr/libexec/PlistBuddy -c "Add :$1 $2 $3" "$plist" >/dev/null; }
set_key CFBundleExecutable string "$name"
set_key CFBundleIdentifier string "$bundle"
set_key CFBundleName string "$title"
set_key CFBundleDisplayName string "$title"
set_key CFBundlePackageType string APPL
set_key CFBundleShortVersionString string "$version"
set_key CFBundleVersion string "${APP_BUILD:-1}"
set_key LSMinimumSystemVersion string "$minimum"
set_key NSHighResolutionCapable bool true
if [[ -n ${APP_ICON:-} ]]; then
    cp "$APP_ICON" "$app/Contents/Resources/AppIcon.icns"
    set_key CFBundleIconFile string AppIcon
fi
codesign --force --sign "${MACOS_IDENTITY:--}" "$app"
codesign --verify --strict "$app"

package="$out/dist/$name-$version-macos"
rm -f "$package.dmg" "$package.zip"
ditto -c -k --keepParent "$app" "$package.zip"
ln -s /Applications "$stage/Applications"
hdiutil create -quiet -volname "$title" -srcfolder "$stage" -format UDZO -ov "$package.dmg"
echo "built $package.dmg"
