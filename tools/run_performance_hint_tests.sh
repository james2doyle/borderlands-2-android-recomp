#!/usr/bin/env bash
# Offline host tests for the Android Performance Hint (ADPF) session state
# machine.  The production translation unit is compiled against a tiny fake
# <rex/cvar.h>/<rex/logging.h> so the test needs no ReXGlue SDK build, guest
# image, device, or libandroid.so.  A second syntax-only pass compiles the same
# file against the real SDK cvar/logging headers to catch integration drift.
#
# The tests intentionally fail (RED) while tools/rexglue-sdk-android/
# src/core/performance_hint_android.cpp is missing; that is the pre-implementation
# state.  Run with: bash tools/run_performance_hint_tests.sh

set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
CXX=${CXX:-c++}
SDK="$ROOT/tools/rexglue-sdk-android"
SRC="$SDK/src/core/performance_hint_android.cpp"
HDR="$SDK/include/rex/platform/performance_hint.h"
TEST="$ROOT/tests/performance_hint_tests.cpp"
SUPPORT="$ROOT/tests/performance_hint_test_support"
OUT="${TMPDIR:-/tmp/opencode}/performance_hint_tests"

mkdir -p "$OUT"

if [[ ! -f "$SRC" || ! -f "$HDR" ]]; then
  echo "RED: Android performance-hint implementation is not present."
  echo "  expected source: $SRC"
  echo "  expected header: $HDR"
  echo "The test suite is ready but there is nothing to link against yet."
  exit 1
fi

BIN="$OUT/performance_hint_tests"

echo "== building offline ADPF host tests =="
"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Werror \
  -DREX_PERFORMANCE_HINT_TESTS \
  -I "$SUPPORT" \
  -I "$SDK/include" \
  "$TEST" "$SRC" \
  -o "$BIN"

echo "== running offline ADPF host tests =="
set +e
"$BIN"
status=$?
set -e
if [[ $status -ne 0 ]]; then
  echo "RED: offline ADPF host tests failed ($status)."
  exit "$status"
fi

echo "== real-header syntax check (production cvar/logging integration) =="
"$CXX" -std=c++20 -fsyntax-only -Wall -Wextra -Werror \
  -DREX_PERFORMANCE_HINT_IMPLEMENTATION=1 \
  -I "$SDK/include" \
  -I "$SDK/thirdparty/cli11/include" \
  -I "$SDK/thirdparty/tomlplusplus/include" \
  -I "$SDK/thirdparty/spdlog/include" \
  -I "$SDK/thirdparty/fmt/include" \
  "$SRC"

echo "GREEN: offline ADPF host tests passed."