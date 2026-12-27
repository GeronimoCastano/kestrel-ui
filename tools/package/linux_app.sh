#!/bin/bash
# Link one app and package it as a tar archive, plus an AppImage and a .deb when the tools exist.
# The Linux link step also accepts C emitted on another host for this architecture.
set -euo pipefail
cd "$(dirname "$0")/../.."
[[ $(uname -s) == Linux && $3 =~ ^[a-z][a-z0-9_]*$ ]] || exit 2
name=$3
arch=$(uname -m)
title=${APP_TITLE:-$name}
version=${APP_VERSION:-1.0.0}
summary=${APP_SUMMARY:-$title, a native Kestrel UI application}
out=build/linux-$arch
export CC=clang CXX=clang++
cmake -S . -B "$out/engine" -G Ninja -DCMAKE_BUILD_TYPE=Release -DKUI_APP_SOURCE="$(realpath "$1")" \
    -DKUI_APP_NATIVE="$(python3 tools/package/native.py list .c "${1%.c}.json")" -DKUI_APP_LIBRARIES="${APP_LIBRARIES:-}" \
    ${SDL_PREFIX:+-DCMAKE_PREFIX_PATH="$SDL_PREFIX"}
cmake --build "$out/engine" --target kui_packaged_app
mkdir -p "$out/dist"
stage=$(mktemp -d "$out/stage.XXXXXXXX")
trap 'rm -rf "$stage"' EXIT
app="$stage/$name"
mkdir -p "$app/lib" "$app/licenses"
APP_NAME=${APP_NAME:-$name} tools/package/copy_assets.sh "$2" "$app" "${1%.c}.json"
install -m755 -s "$out/engine/kui_packaged_app" "$app/$name"
cp LICENSE "$app/licenses/kestrel-ui.txt"
[[ -z ${APP_LICENSES:-} ]] || cp -R "$APP_LICENSES/." "$app/licenses/"

# Text and database libraries differ between distributions, so the app carries its own. The C
# library, graphics, sound and libcurl stay the system's, which keeps them patched. So does GLib: the
# system's GIO, which notifications and the tray icon use, refuses to load beside an older one.
ldd "$app/$name" | awk '/lib(freetype|harfbuzz|fribidi|unibreak|sqlite3|graphite2|png16|brotli[a-z]*|bz2|webp|sharpyuv)[-.0-9]*\.so/ {print $3}' |
    while read -r library; do
        cp -L "$library" "$app/lib/"
        package=$(dpkg -S "$(realpath "$library")" 2>/dev/null | cut -d: -f1 || true)
        if [[ -n $package && -f /usr/share/doc/$package/copyright ]]; then
            cp -L "/usr/share/doc/$package/copyright" "$app/licenses/$package.txt"
        fi
    done

# Screen readers read the app through this library, which it loads at run time.
cp "$out/engine/accesskit/libaccesskit.so" "$app/lib/"
cp "$out/engine/accesskit/accesskit-license.txt" "$app/licenses/accesskit.txt"

icon=${APP_ICON:-assets/images/checker.png}
cp "$icon" "$app/$name.png"
desktop() {
    printf '[Desktop Entry]\nType=Application\nName=%s\nComment=%s\nExec=%s\nIcon=%s\nCategories=%s\nTerminal=false\n' \
        "$title" "$summary" "$1" "$2" "${APP_CATEGORIES:-Utility;}"
    printf '%s' "$opens"
}
# The desktop passes links and files as words of the command line.
opens=$(python3 tools/package/associations.py desktop)
open_words=
if [[ -n $opens ]]; then opens+=$'\n' open_words=' %U'; fi
desktop "$name$open_words" "$name" > "$app/$name.desktop"
printf '%s\n' '#!/bin/sh' "exec \"\$(dirname \"\$(readlink -f \"\$0\")\")/$name\" \"\$@\"" > "$app/AppRun"
chmod +x "$app/AppRun"
# App stores show this description, and an AppImage carries it at the same place.
metainfo="usr/share/metainfo/${APP_ID:-org.example.$name}.metainfo.xml"
mkdir -p "$app/usr/share/metainfo"
APP_NAME=${APP_NAME:-$name} python3 tools/package/linux_metainfo.py > "$app/$metainfo"

package="$out/dist/$name-$version-linux-$arch"
rm -f "$package".*
tar -czf "$package.tar.gz" --owner=0 --group=0 -C "$stage" "$name"
echo "built $package.tar.gz"

# APPIMAGE_RUNTIME is the static runtime from AppImage/type2-runtime for this architecture.
if [[ -n ${APPIMAGE_RUNTIME:-} ]]; then
    mksquashfs "$app" "$stage/app.squashfs" -root-owned -noappend -quiet >/dev/null
    cat "$APPIMAGE_RUNTIME" "$stage/app.squashfs" > "$package.AppImage"
    chmod +x "$package.AppImage"
    echo "built $package.AppImage"
fi

if command -v dpkg-deb >/dev/null; then
    case "$arch" in aarch64) deb=arm64 ;; x86_64) deb=amd64 ;; *) deb=$arch ;; esac
    root="$stage/deb"
    mkdir -p "$root/DEBIAN" "$root/usr/bin" "$root/usr/lib" "$root/usr/share/applications" "$root/usr/share/pixmaps"
    cp -R "$app" "$root/usr/lib/$name"
    rm "$root/usr/lib/$name/AppRun" "$root/usr/lib/$name/$name.desktop"
    mv "$root/usr/lib/$name/usr/share/metainfo" "$root/usr/share/metainfo"
    rm -r "$root/usr/lib/$name/usr"
    # The app shows the picture beside it as its tray icon.
    cp "$root/usr/lib/$name/$name.png" "$root/usr/share/pixmaps/$name.png"
    ln -s "../lib/$name/$name" "$root/usr/bin/$name"
    desktop "$name$open_words" "$name" > "$root/usr/share/applications/$name.desktop"
    types=$(python3 tools/package/associations.py mime)
    if [[ -n $types ]]; then
        mkdir -p "$root/usr/share/mime/packages"
        printf '%s\n' "$types" > "$root/usr/share/mime/packages/$name.xml"
    fi
    depends="libc6 (>= $(getconf GNU_LIBC_VERSION | cut -d' ' -f2)), libstdc++6"
    if [[ $(ldd "$app/$name") == *libcurl.so.4* ]]; then depends="$depends, libcurl4t64 | libcurl4"; fi
    if [[ $(ldd "$app/$name") == *libglib-2.0.so.0* ]]; then depends="$depends, libglib2.0-0t64 | libglib2.0-0"; fi
    # kui.player opens GStreamer and kui.web opens WebKitGTK at run time, so ldd does not show them.
    recommends=
    if grep -q 'kk_player_open(' "$1"; then
        recommends=', gstreamer1.0-plugins-base, gstreamer1.0-plugins-good, gstreamer1.0-libav'
    fi
    if grep -q 'kk_web_open(' "$1"; then recommends="$recommends, libwebkit2gtk-4.1-0"; fi
    if [[ -n $recommends ]]; then recommends="Recommends: ${recommends#, }\n"; fi
    printf "Package: %s\nVersion: %s\nSection: utils\nPriority: optional\nArchitecture: %s\nDepends: %s\n${recommends}Maintainer: %s\nDescription: %s\n" \
        "$name" "$version" "$deb" "$depends" "${APP_MAINTAINER:-$title <noreply@example.com>}" "$summary" > "$root/DEBIAN/control"
    dpkg-deb --root-owner-group --build "$root" "$package.deb" >/dev/null
    echo "built $package.deb"
fi
