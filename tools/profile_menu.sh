#!/usr/bin/env bash
# Cold boot to MAIN MENU, capture a Perfetto/telemetry profile, and summarize it.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:?usage: ADB_SERIAL=<serial> tools/profile_menu.sh <fresh-out-dir> [duration-seconds]}
DURATION=${2:-30}

if [ -e "$OUT" ]; then
    if [ ! -d "$OUT" ]; then
        echo "output path is not a directory: $OUT" >&2
        exit 64
    fi
    shopt -s nullglob dotglob
    entries=("$OUT"/*)
    shopt -u nullglob dotglob
    if [ "${#entries[@]}" -ne 0 ]; then
        echo "output directory must be fresh/empty: $OUT" >&2
        exit 64
    fi
fi
mkdir -p "$OUT/boot"

ADB_SERIAL="${ADB_SERIAL:-}" bash "$ROOT/tools/reach_menu.sh" "$OUT/boot"

CAPTURE_ARGS=(--duration "$DURATION" --sample-interval 5 --out "$OUT/capture")
if [ -n "${ADB_SERIAL:-}" ]; then
    CAPTURE_ARGS+=(--serial "$ADB_SERIAL")
fi
python3 -B "$ROOT/tools/menu_profile.py" capture "${CAPTURE_ARGS[@]}"
python3 -B "$ROOT/tools/summarize_menu_profile.py" "$OUT/capture"
TRACE_PROCESSOR=${TRACE_PROCESSOR:-$(command -v trace_processor || true)}
if [ -n "$TRACE_PROCESSOR" ]; then
    python3 -B "$ROOT/tools/summarize_menu_trace.py" "$OUT/capture" \
        --trace-processor "$TRACE_PROCESSOR"
else
    echo "trace_processor not found; telemetry summary complete, trace SQL summary skipped"
fi

echo "profile evidence: $OUT/capture"
