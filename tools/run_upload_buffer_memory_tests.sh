#!/usr/bin/env bash
# Offline behavioral tests for the Vulkan upload buffer expanded-allocation
# memory-type fix.
#
# Compiles the production pool implementation with a fake VulkanDevice/function
# table; no Vulkan device, ReXGlue SDK build, or attached device is required.
# The SDK headers inline fmt logging helpers, so link the system libfmt.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
CXX=${CXX:-c++}
SDK="$ROOT/tools/rexglue-sdk-android"
VULKAN_HEADERS="$SDK/thirdparty/vulkan-headers/include"
OUT="$ROOT/out/tests"

mkdir -p "$OUT"

"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Wno-unused-parameter \
  -I "$ROOT/tests/upload_buffer_memory_shim" \
  -I "$SDK/include" \
  -I "$VULKAN_HEADERS" \
  "$ROOT/tests/upload_buffer_memory_tests.cpp" \
  -lfmt \
  -o "$OUT/upload_buffer_memory_tests"

exec "$OUT/upload_buffer_memory_tests"