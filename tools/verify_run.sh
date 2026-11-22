#!/usr/bin/env bash
# Deterministic post-run verification for Android Borderlands 2 test_gameplay_entry.sh.
#
# Usage: tools/verify_run.sh <outdir> [0xADDR ...]
#
# Verifies:
#   1. Device cleanup (app not running, borderlands.toml == bak-20261121-d78).
#   2. Screenshot presence, sizes, and md5s (detects frozen/identical frames).
#   3. Pulled log presence and key markers ([a29d08], [d78], MISSING_FUNC,
#      FATAL, VK_ERROR_DEVICE_LOST, Unhandled guest).
#   4. Optional DEFINE_REX_FUNC(sub_XXXXXXXX) presence in generated/default/.
#   5. Dry-run tools/register_closure.py --log ... --disasm if MISSING_FUNC > 0.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:?Usage: tools/verify_run.sh <outdir> [0xADDR ...]}
shift

PKG=com.borderlands.recomp
HOME_DIR="/sdcard/Android/data/${PKG}/files/home"
TOML="${HOME_DIR}/borderlands.toml"
BAK="${HOME_DIR}/borderlands.toml.bak-20261121-d78"

echo "=== 1. Device cleanup ==="
PID=$(adb shell "pidof $PKG" || true)
echo "pidof=${PID:-NOT_RUNNING}"
adb shell "cmp -s '$TOML' '$BAK' && echo config=IDENTICAL_TO_BAK || echo config=DIFFERS"

echo "=== 2. Screenshots ($OUT) ==="
GP_IMGS=$(cd "$OUT" 2>/dev/null && ls gp_*s.png 2>/dev/null | sort -V || true)
for img in ng_before_start.png ng_before_a.png ng_after_a.png ng_intro.png confirm_char.png ${GP_IMGS:-gp_3s.png gp_8s.png gp_15s.png}; do
    p="$OUT/$img"
    if [ -f "$p" ]; then
        printf "%-18s %8d B  %s\n" "$img" "$(stat -c%s "$p")" "$(md5sum "$p" | awk '{print $1}')"
    else
        printf "%-18s MISSING\n" "$img"
    fi
done

echo "=== 3. Pulled logs ($OUT/logs) ==="
LOGS=$(ls "$OUT"/logs/borderlands_*.log 2>/dev/null || true)
if [ -z "$LOGS" ]; then
    echo "ERROR: no logs found under $OUT/logs/" >&2
    exit 1
fi
for l in $LOGS; do
    echo "log: $l ($(wc -l < "$l") lines)"
done
grep -nE '\[a29d08\]|\[d78\]|MISSING_FUNC|FATAL|unregistered function|VK_ERROR_DEVICE_LOST|Unhandled guest|binkwake|WATCHDOGSLEEP' $LOGS | tail -25 || true
echo "--- unique MISSING_FUNC ---"
MISSING=$(grep -hoE 'MISSING_FUNC 0x[0-9A-Fa-f]+ lr=0x[0-9A-Fa-f]+' $LOGS | awk '!seen[$0]++' || true)
if [ -n "$MISSING" ]; then
    echo "$MISSING"
else
    echo "(none)"
fi

if [ "$#" -gt 0 ]; then
    echo "=== 4. Generated DEFINE_REX_FUNC checks ==="
    for addr in "$@"; do
        hex=${addr#0x}
        hex=${hex^^}
        grep -rn "DEFINE_REX_FUNC(sub_${hex})" "$ROOT/generated/default"/borderlands_recomp*.cpp || echo "MISSING_GEN: sub_${hex}"
    done
fi

if [ -n "$MISSING" ]; then
    echo "=== 5. Closure preview (dry-run) ==="
    PRIMARY_LOG=$(grep -l 'MISSING_FUNC' $LOGS | head -1)
    python3 -B "$ROOT/tools/register_closure.py" --log "$PRIMARY_LOG" --disasm || true
fi
