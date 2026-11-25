#!/usr/bin/env bash
# Offline tests and microbenchmarks for device-free renderer policy code.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
SDK=${REXSDK_DIR:-$ROOT/tools/rexglue-sdk-android}
CXX=${CXX:-c++}
OUT="$ROOT/out/tests"
PROFILE=${PROFILE:-0}
SANITIZE=${SANITIZE:-}

if [ ! -f "$SDK/include/rex/graphics/vulkan/cache_file.h" ]; then
    echo "missing SDK policy headers: $SDK" >&2
    exit 2
fi

mkdir -p "$OUT"
FLAGS=(-std=c++20 -O2 -g -Wall -Wextra -Werror -I "$SDK/include")
if [ "$PROFILE" = 1 ]; then
    FLAGS+=(-pg)
fi
if [ -n "$SANITIZE" ]; then
    FLAGS+=(-fsanitize="$SANITIZE" -fno-omit-frame-pointer)
fi

"$CXX" "${FLAGS[@]}" "$ROOT/tests/perf_policy_tests.cpp" -o "$OUT/perf_policy_tests"
"$OUT/perf_policy_tests"
if [ "${1:-}" = "--benchmark" ]; then
    "$OUT/perf_policy_tests" --benchmark
fi
