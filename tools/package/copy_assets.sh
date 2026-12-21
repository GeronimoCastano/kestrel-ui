#!/bin/sh
# Copies the assets one app needs (tools/package/assets.py) into DEST/assets, with the licence of
# every bundled font, and nothing else. DEST/assets is emptied first.
#
#   tools/package/copy_assets.sh apps/tempo/tempo.kes build/windows/dist/tempo
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
source=${1:?app source}
dest=${2:?destination}
rm -rf "$dest/assets"
mkdir -p "$dest/assets/licenses"
cd "$ROOT"
paths=$(python3 tools/package/assets.py "$source")
printf '%s\n' "$paths" | while IFS= read -r path; do
    mkdir -p "$dest/$(dirname "$path")"
    cp -R "$path" "$dest/$path"
done
for font in "$dest"/assets/fonts/*; do
    case $(basename "$font") in
        Inter*) cp assets/licenses/Inter-OFL.txt "$dest/assets/licenses/" ;;
        JetBrainsMono*) cp assets/licenses/JetBrainsMono-OFL.txt "$dest/assets/licenses/" ;;
        Lexend*) cp assets/licenses/Lexend-OFL.txt "$dest/assets/licenses/" ;;
        NotoSansCJK*) cp assets/licenses/NotoCJK-OFL.txt "$dest/assets/licenses/" ;;
        Noto*) cp assets/licenses/Noto-OFL.txt "$dest/assets/licenses/" ;;
    esac
done
if [ -n "${3:-}" ]; then
    python3 tools/package/resources.py "${KUI_PROJECT:-.}" "$3" "$dest"
fi
