#!/bin/sh
# Copy the licences of the libraries an app links statically from a vcpkg prefix into DEST.
#
#   tools/package/library_licenses.sh ~/vcpkg/installed/x64-mingw-static build/windows/dist/tempo/licenses
set -eu
prefix=${1:?vcpkg prefix}
dest=${2:?destination}
rm -rf "$dest"
mkdir -p "$dest"
cp "$(dirname "$0")/../../LICENSE" "$dest/kestrel-ui.txt"
for port in sdl3 freetype harfbuzz fribidi libunibreak sqlite3 libpng bzip2 brotli zlib; do
    cp "$prefix/share/$port/copyright" "$dest/$port.txt"
done
# APP_LICENSES is a folder with the app's own licence and those of its fonts and data.
[ -z "${APP_LICENSES:-}" ] || cp -R "$APP_LICENSES/." "$dest/"
