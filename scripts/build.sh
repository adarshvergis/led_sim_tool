#!/bin/sh
# Incremental build of ledsimtool (and the unit tests).
# Usage: scripts/build.sh [make targets...]   default: all test
set -e
cd "$(dirname "$0")/.."
MAKE_BIN=${MAKE_BIN:-mingw32-make}
command -v "$MAKE_BIN" >/dev/null 2>&1 || MAKE_BIN=make
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
if [ $# -eq 0 ]; then set -- all test; fi
"$MAKE_BIN" -j"$JOBS" "$@"
