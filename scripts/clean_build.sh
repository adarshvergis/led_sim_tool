#!/bin/sh
# Clean build: remove build/ and rebuild everything.
set -e
cd "$(dirname "$0")/.."
MAKE_BIN=${MAKE_BIN:-mingw32-make}
command -v "$MAKE_BIN" >/dev/null 2>&1 || MAKE_BIN=make
"$MAKE_BIN" clean
exec "$(dirname "$0")/build.sh" "$@"
