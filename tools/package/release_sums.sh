#!/bin/sh
# Write checksums for release files, skipping staging directories and the manifest itself.
set -eu
cd "${1:-build/release}"
set --
for file in *; do
    [ "$file" != SHA256SUMS ] && [ -f "$file" ] || continue
    set -- "$@" "$file"
done
[ "$#" -gt 0 ] || { echo "no files in $(pwd)" >&2; exit 1; }
tmp=$(mktemp .SHA256SUMS.XXXXXX)
trap 'rm -f "$tmp"' EXIT
shasum -a 256 -- "$@" > "$tmp"
chmod 644 "$tmp"
mv "$tmp" SHA256SUMS
echo "wrote $(pwd)/SHA256SUMS ($# files)"
