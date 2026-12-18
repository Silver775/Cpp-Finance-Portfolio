#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

for tool in cmake c++ gcovr; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "error: $tool was not found on PATH; install CMake, a C++20 compiler with gcov, and gcovr." >&2
    exit 12
  fi
done

COV_DIR="${COVERAGE_BUILD_DIR:-build-coverage}"
generator_args=()
if [ -n "${CMAKE_GENERATOR:-}" ]; then
  generator_args=(-G "$CMAKE_GENERATOR")
fi

# Remove stale counters so coverage always reflects this run.
rm -f "$COV_DIR"/CMakeFiles/risklens_core.dir/src/*.gcda "$COV_DIR"/CMakeFiles/risklens_tests.dir/tests/*.gcda 2>/dev/null || true

cmake -S . -B "$COV_DIR" "${generator_args[@]}" \
  -DCMAKE_BUILD_TYPE=Debug -DRISKLENS_ENABLE_COVERAGE=ON -DBUILD_TESTING=ON
cmake --build "$COV_DIR" --parallel
ctest --test-dir "$COV_DIR" --output-on-failure

gcovr -r . "$COV_DIR" \
  --exclude 'third_party/' --exclude 'tests/' --exclude 'build/' --exclude 'build-coverage/' \
  --exclude 'src/main.cpp' \
  --exclude-unreachable-branches --exclude-throw-branches \
  --fail-under-line 90 --fail-under-branch 85 \
  --print-summary \
  --txt "$COV_DIR/coverage.txt" \
  --cobertura "$COV_DIR/coverage.xml" \
  --html-details "$COV_DIR/coverage.html"

echo "RISKLENS checks passed: doctest suite and gcovr coverage gates (line >= 90%, branch >= 85%)."
