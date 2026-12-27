#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$ROOT"
KESTREL=${KESTREL:-../kestrel/target/release/kestrel}
VCPKG_ROOT=${VCPKG_ROOT:-$HOME/vcpkg}
V=${VCPKG_PREFIX:-$VCPKG_ROOT/installed/x64-mingw-static}
case "$(uname -s)-$(uname -m)" in
    Darwin-arm64) HOST=arm64-osx ;;
    Darwin-*) HOST=x64-osx ;;
    *-aarch64) HOST=arm64-linux ;;
    *) HOST=x64-linux ;;
esac
OUT=build/windows
# WINDOWS_SIGN is a command that signs the file named last, for example osslsigncode or signtool with your
# certificate. It gets each program, the uninstaller and the installer.
sign() { [ -z "${WINDOWS_SIGN:-}" ] || sh -c "$WINDOWS_SIGN \"\$1\"" sign "$1"; }
mkdir -p "$OUT"

cmake -S platform/windows -B "$OUT/engine" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_SYSTEM_NAME=Windows \
        -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
        -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ \
        -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres \
        -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
        -DVCPKG_TARGET_TRIPLET=x64-mingw-static -DVCPKG_HOST_TRIPLET="$HOST" \
        -DVCPKG_ROOT="$VCPKG_ROOT" -DVCPKG_TRIPLET=x64-mingw-static
cmake --build "$OUT/engine"

# WINDOWS_APPS picks the apps, as name:source pairs; tempo is apps/tempo.
APPS=${WINDOWS_APPS:-"tempo:apps/tempo/tempo.kes chat:apps/chat/app.kes music:apps/kmusic/app.kes"}
for spec in $APPS; do
    name=${spec%%:*}
    source=${KUI_SOURCE:-${spec#*:}}
    LIBRARY_PATH="$ROOT/build/engine:$ROOT/build/yoga:$ROOT/build/third_party/quickjs:/opt/homebrew/lib" \
        "$KESTREL" build --root "${KUI_PROJECT:-.}" --manifest "$OUT/$name.json" --target windows-x86_64 --emit-c "$OUT/$name.c" --link kui --link yogacore --link c++ \
        --link SDL3 --link freetype --link harfbuzz --link unibreak --link fribidi \
        --link sqlite3 "$source" >/dev/null
    { printf '#include <SDL3/SDL_main.h>\n'; cat "$OUT/$name.c"; } > "$OUT/$name-win.c"
    # APP_ICON.ico and the version show in Explorer and the taskbar.
    version=${APP_VERSION:-1.0.0}
    title=${APP_TITLE:-$name}
    numbers=$(printf '%s.0.0.0' "${version%%-*}" | cut -d. -f1-4 | tr . ,)
    # Sharp on every display, and the control library that native dialogs need: without it Windows loads
    # one from 2001, which has no task dialogs.
    cat > "$OUT/$name.manifest" <<'XML'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <dependency><dependentAssembly>
    <assemblyIdentity type="win32" name="Microsoft.Windows.Common-Controls" version="6.0.0.0" processorArchitecture="*" publicKeyToken="6595b64144ccf1df" language="*"/>
  </dependentAssembly></dependency>
  <compatibility xmlns="urn:schemas-microsoft-com:compatibility.v1"><application>
    <supportedOS Id="{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}"/>
  </application></compatibility>
  <application xmlns="urn:schemas-microsoft-com:asm.v3"><windowsSettings>
    <dpiAware xmlns="http://schemas.microsoft.com/SMI/2005/WindowsSettings">true/pm</dpiAware>
    <dpiAwareness xmlns="http://schemas.microsoft.com/SMI/2016/WindowsSettings">PerMonitorV2, PerMonitor</dpiAwareness>
    <longPathAware xmlns="http://schemas.microsoft.com/SMI/2016/WindowsSettings">true</longPathAware>
  </windowsSettings></application>
  <trustInfo xmlns="urn:schemas-microsoft-com:asm.v3"><security><requestedPrivileges>
    <requestedExecutionLevel level="asInvoker" uiAccess="false"/>
  </requestedPrivileges></security></trustInfo>
</assembly>
XML
    {
        [ -z "${APP_ICON:-}" ] || printf '1 ICON "%s"\n' "$APP_ICON"
        printf '1 24 "%s"\n' "$OUT/$name.manifest"
        printf '1 VERSIONINFO\nFILEVERSION %s\nPRODUCTVERSION %s\nBEGIN\nBLOCK "StringFileInfo"\nBEGIN\nBLOCK "040904b0"\nBEGIN\n' "$numbers" "$numbers"
        printf 'VALUE "ProductName", "%s"\nVALUE "FileDescription", "%s"\nVALUE "ProductVersion", "%s"\n' "$title" "$title" "$version"
        printf 'END\nEND\nBLOCK "VarFileInfo"\nBEGIN\nVALUE "Translation", 0x409, 1200\nEND\nEND\n'
    } > "$OUT/$name.rc"
    x86_64-w64-mingw32-windres "$OUT/$name.rc" -o "$OUT/$name-rc.o"
    # The files beside the C headers that the app imports, and the system libraries they name.
    native=$(python3 tools/package/native.py objects "$OUT/$name-native" "$OUT/$name.json" x86_64-w64-mingw32-gcc -O2 -std=gnu11 -ffunction-sections -fdata-sections)
    libraries=
    for library in ${APP_LIBRARIES:-}; do libraries="$libraries -l$library"; done
    x86_64-w64-mingw32-gcc -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -I"$V/include" -I"$V/include/freetype2" \
        -I"$V/include/harfbuzz" -I"$V/include/fribidi" -Iengine/include \
        "$OUT/$name-win.c" $native "$OUT/$name-rc.o" "$OUT/engine/libkui.a" "$OUT/engine/yoga/libyogacore.a" \
        "$V/lib/libSDL3.a" "$V/lib/libharfbuzz.a" "$V/lib/libfreetype.a" \
        "$V/lib/libfribidi.a" "$V/lib/libunibreak.a" "$V/lib/libsqlite3.a" \
        "$V/lib/libpng16.a" "$V/lib/libbz2.a" "$V/lib/libbrotlidec.a" \
        "$V/lib/libbrotlicommon.a" "$V/lib/libzs.a" \
        -static -lstdc++ -lwinpthread -mwindows -lm \
        -lkernel32 -luser32 -lgdi32 -ldwmapi -ldwrite -lcomdlg32 -lwinmm -limm32 -lole32 -loleaut32 -lversion \
        -luuid -ladvapi32 -lsetupapi -lshell32 -ldinput8 -lws2_32 -lbcrypt -lwinhttp -lcrypt32 -lmfuuid -lwindowscodecs $libraries -o "$OUT/$name.exe"
    rm -rf "$OUT/dist/$name"
    mkdir -p "$OUT/dist/$name"
    # The package carries this app's assets only, and an exe without symbols.
    x86_64-w64-mingw32-strip -o "$OUT/dist/$name/$name.exe" "$OUT/$name.exe"
    tools/package/copy_assets.sh "$source" "$OUT/dist/$name" "$OUT/$name.json"
    # Screen readers read the app through this library.
    cp "$OUT/engine/accesskit/accesskit.dll" "$OUT/dist/$name/"
    # Notifications show this file.
    [ -z "${APP_ICON:-}" ] || cp "$APP_ICON" "$OUT/dist/$name/app.ico"
    tools/package/library_licenses.sh "$V" "$OUT/dist/$name/licenses"
    cp "$OUT/engine/accesskit/accesskit-license.txt" "$OUT/dist/$name/licenses/accesskit.txt"
    # kui.web finds the web view of Windows through this library.
    if grep -q 'kk_web_open(' "$OUT/$name.c"; then
        cp "$OUT/engine/webview2/WebView2Loader.dll" "$OUT/dist/$name/"
        cp "$OUT/engine/webview2/webview2-license.txt" "$OUT/dist/$name/licenses/webview2.txt"
    fi
    for program in "$OUT/dist/$name"/*.exe "$OUT/dist/$name"/*.dll; do
        [ ! -f "$program" ] || sign "$program"
    done
    echo "built $OUT/dist/$name/$name.exe"
done

cd "$OUT/dist"
for spec in $APPS; do
    name=${spec%%:*}
    rm -f "$name-windows-x64.zip"
    zip -qr "$name-windows-x64.zip" "$name"
done
# One app gets an installer too, where NSIS is installed. It needs no administrator.
if [ -n "${KUI_SOURCE:-}" ] && command -v makensis >/dev/null 2>&1; then
    python3 "$ROOT/tools/package/associations.py" nsis > "../$name.nsh"
    makensis -V2 -NOCD -DNAME="$name" -DTITLE="$title" -DVERSION="$version" -DASSOCIATIONS="$ROOT/$OUT/$name.nsh" ${APP_ICON:+-DICON="$APP_ICON"} \
        ${WINDOWS_SIGN:+-DSIGN="$WINDOWS_SIGN"} "$ROOT/tools/package/windows_installer.nsi"
fi
# Microsoft Store takes an app as MSIX and signs it.
if [ "${WINDOWS_STORE:-}" = 1 ]; then
    python3 "$ROOT/tools/package/windows_msix.py" "$name" "$name" "$name-windows-x64.msix"
fi
# An incremental build can leave other apps here. Only sign off this invocation's outputs.
set --
for spec in $APPS; do set -- "$@" "${spec%%:*}-windows-x64.zip"; done
shasum -a 256 -- "$@" > SHA256SUMS
