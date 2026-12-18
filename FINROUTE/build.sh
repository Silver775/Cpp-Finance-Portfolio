#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

for tool in cmake c++; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "error: $tool was not found on PATH; install CMake 3.20+ and a C++20 compiler." >&2
    exit 12
  fi
done

BUILD_DIR="${BUILD_DIR:-build}"
BUILD_TYPE="${BUILD_TYPE:-Release}"
generator_args=()
if [ -n "${CMAKE_GENERATOR:-}" ]; then
  generator_args=(-G "$CMAKE_GENERATOR")
fi

cmake -S . -B "$BUILD_DIR" "${generator_args[@]}" -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -DBUILD_TESTING=ON
cmake --build "$BUILD_DIR" --parallel
echo "FINROUTE build completed: $BUILD_DIR/finroute (finroute.exe on Windows)"
