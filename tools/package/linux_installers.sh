#!/usr/bin/env bash
# Build an AppImage and a .deb for each app from built Linux programs. Run it on Debian or Ubuntu as
# root, or in a container: BIN holds one program per app, named as in LINUX_APPS.
set -euo pipefail
ROOT=${ROOT:-/src}
OUT=${OUT:-/out}
BIN=${BIN:?folder of the built Linux programs}
VERSION=${VERSION:-1.0.0}
APPS=${LINUX_APPS:-"tempo:apps/tempo/tempo.kes chat:apps/chat/app.kes music:apps/kmusic/app.kes"}
DIST="$OUT/installers"
ARCH=${ARCH:-$(uname -m)}
case "$ARCH" in
    aarch64) DEB_ARCH=arm64 ;;
    x86_64) DEB_ARCH=amd64 ;;
    *) echo "unsupported ARCH: $ARCH" >&2; exit 1 ;;
esac
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$DIST"

export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq dpkg-dev squashfs-tools wget ca-certificates python3 >/dev/null

# APPIMAGE_RUNTIME names a runtime already on disk; otherwise it is fetched.
RUNTIME=${APPIMAGE_RUNTIME:-$STAGE/runtime}
[ -f "$RUNTIME" ] || wget -q -O "$RUNTIME" \
    "https://github.com/AppImage/AppImageKit/releases/download/continuous/runtime-$ARCH"

desktop_entry() { # title, program, icon
    printf '[Desktop Entry]\nType=Application\nName=%s\nExec=%s\nIcon=%s\nCategories=Utility;\n' "$1" "$2" "$3"
}

for spec in $APPS; do
    app=${spec%%:*}
    source=${spec#*:}
    title="Kestrel ${app^}"
    pkg="kestrel-$app"
    icon="$ROOT/assets/app/$app.png"
    [ -f "$icon" ] || icon="$ROOT/assets/images/checker.png"

    # The app looks for assets/ in its working directory. The package carries this app's only.
    share="$STAGE/$pkg-share"
    mkdir -p "$share"
    "$ROOT/tools/package/copy_assets.sh" "$source" "$share"
    cp "$icon" "$share/icon.png"

    appdir="$STAGE/$pkg.AppDir"
    mkdir -p "$appdir/usr/bin" "$appdir/usr/lib" "$appdir/usr/share"
    install -m755 "$BIN/$app" "$appdir/usr/bin/$app"
    cp -R "$share" "$appdir/usr/share/$pkg"
    cp "$icon" "$appdir/$pkg.png"
    # Text and database libraries that a desktop may lack or have in another version.
    ldd "$BIN/$app" | awk '/lib(freetype|harfbuzz|fribidi|unibreak|sqlite3|graphite2|png16|brotli[a-z]*|bz2)\.so/ {print $3}' |
        while read -r library; do cp -L "$library" "$appdir/usr/lib/"; done
    desktop_entry "$title" "$app" "$pkg" > "$appdir/$pkg.desktop"
    cat > "$appdir/AppRun" <<RUN
#!/bin/sh
HERE=\$(dirname "\$(readlink -f "\$0")")
export LD_LIBRARY_PATH="\$HERE/usr/lib\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}"
cd "\$HERE/usr/share/$pkg"
exec "\$HERE/usr/bin/$app" "\$@"
RUN
    chmod +x "$appdir/AppRun"
    mksquashfs "$appdir" "$STAGE/$pkg.squashfs" -root-owned -noappend -quiet >/dev/null
    cat "$RUNTIME" "$STAGE/$pkg.squashfs" > "$DIST/$pkg-$VERSION-$ARCH.AppImage"
    chmod +x "$DIST/$pkg-$VERSION-$ARCH.AppImage"

    debroot="$STAGE/$pkg-deb"
    mkdir -p "$debroot/DEBIAN" "$debroot/usr/bin" "$debroot/usr/lib/$pkg" "$debroot/usr/share/applications"
    install -m755 "$BIN/$app" "$debroot/usr/lib/$pkg/$app"
    cp -R "$share" "$debroot/usr/share/$pkg"
    printf '#!/bin/sh\ncd /usr/share/%s\nexec /usr/lib/%s/%s "$@"\n' "$pkg" "$pkg" "$app" > "$debroot/usr/bin/$pkg"
    chmod +x "$debroot/usr/bin/$pkg"
    desktop_entry "$title" "$pkg" "/usr/share/$pkg/icon.png" > "$debroot/usr/share/applications/$pkg.desktop"
    # dpkg-shlibdeps names the packages of the libraries the program links; it wants a debian/control.
    mkdir -p "$STAGE/debian"
    printf 'Source: %s\n\nPackage: %s\nArchitecture: any\n' "$pkg" "$pkg" > "$STAGE/debian/control"
    depends=$(cd "$STAGE" && dpkg-shlibdeps -O "$debroot/usr/lib/$pkg/$app" 2>/dev/null | sed -n 's/^shlibs:Depends=//p')
    cat > "$debroot/DEBIAN/control" <<CONTROL
Package: $pkg
Version: $VERSION
Section: utils
Priority: optional
Architecture: $DEB_ARCH
Depends: $depends
Maintainer: Kestrel UI <kestrel@example.com>
Description: $title, a native Kestrel UI application
CONTROL
    dpkg-deb --root-owner-group --build "$debroot" "$DIST/${pkg}_${VERSION}_${DEB_ARCH}.deb" >/dev/null
    echo "built $title"
done
cd "$DIST" && sha256sum -- *.AppImage *.deb > SHA256SUMS
ls -lh "$DIST"
