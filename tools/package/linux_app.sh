#!/bin/bash
# The Linux link step also accepts C emitted on another host for this architecture.
set -euo pipefail
cd "$(dirname "$0")/../.."
[[ $(uname -s) == Linux && $3 =~ ^[a-z][a-z0-9_]*$ ]] || exit 2
name=$3
out=build/linux-$(uname -m)
export CC=clang CXX=clang++
cmake -S . -B "$out/engine" -G Ninja -DCMAKE_BUILD_TYPE=Release -DKUI_APP_SOURCE="$(realpath "$1")"
cmake --build "$out/engine" --target kui_packaged_app
mkdir -p "$out/dist"
stage=$(mktemp -d "$out/stage.XXXXXXXX")
trap 'rm -rf "$stage"' EXIT
mkdir "$stage/$name"
tools/package/copy_assets.sh "$2" "$stage/$name" "${1%.c}.json"
install -m755 "$out/engine/kui_packaged_app" "$stage/$name/$name"
printf '%s\n' '#!/bin/sh' 'cd "$(dirname "$0")" || exit 1' "exec ./$name \"\$@\"" > "$stage/$name/AppRun"
chmod +x "$stage/$name/AppRun"
tar -czf "$out/dist/$name.tar.gz" -C "$stage" "$name"
echo "built $out/dist/$name.tar.gz"
