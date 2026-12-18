#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

BIN="build/finroute"
if [ ! -x "$BIN" ] && [ ! -x "$BIN.exe" ]; then
  bash ./build.sh
fi

mkdir -p output
set +e
"$BIN" --rails data/rails.csv --instructions data/instructions.csv \
  --format text --output output/finroute-report.txt
status=$?
set -e
if [ "$status" -ne 0 ] && [ "$status" -ne 4 ]; then
  exit "$status"
fi

"$BIN" --rails data/rails.csv --instructions data/instructions.csv \
  --format json --output output/finroute-report.json --fail-on never
cat output/finroute-report.txt
echo "Reports written to output/finroute-report.txt and output/finroute-report.json."
if [ "$status" -eq 4 ]; then
  echo "Exit code 4 is expected: sample data contains rejected instructions (use --fail-on never to force 0)."
fi
exit "$status"
