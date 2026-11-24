#!/usr/bin/env bash
# Offline unit tests for the rex-free logic extracted out of src/.
# No ReXGlue SDK, guest image, or device required.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
CXX=${CXX:-c++}
OUT="$ROOT/out/tests"

mkdir -p "$OUT"
"$CXX" -std=c++20 -O0 -g -Wall -Wextra -Werror \
  -I "$ROOT/src" \
  "$ROOT/tests/tier_a_tests.cpp" \
  -o "$OUT/tier_a_tests"

exec "$OUT/tier_a_tests"
