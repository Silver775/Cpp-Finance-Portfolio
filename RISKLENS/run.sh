#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

BIN="build/risklens"
if [ ! -x "$BIN" ] && [ ! -x "$BIN.exe" ]; then
  bash ./build.sh
fi

exec "$BIN" demo
