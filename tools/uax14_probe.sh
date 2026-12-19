#!/bin/sh
# UAX #14 probe. Prefer the engine-backed CTest binary; fall back to the
# library-only diagnostic when the build tree is absent.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
if [ -x "$ROOT/build/kui_uax14_conformance" ]; then
  exec "$ROOT/build/kui_uax14_conformance"
fi
echo "engine binary missing; building the library-only diagnostic" >&2
clang "$ROOT/tests/conformance/linebreak_probe.c" \
  -I/opt/homebrew/include -L/opt/homebrew/lib -lunibreak \
  -o /tmp/kui-uax14-probe
exec /tmp/kui-uax14-probe "$ROOT/tests/conformance/LineBreakTest.txt"
