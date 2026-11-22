#!/usr/bin/env bash
# Deterministic Android Borderlands 2 double-A gameplay-entry test harness.
#
# Usage: tools/test_gameplay_entry.sh [outdir]
#
# Steps:
#   1. Verifies adb device and baseline borderlands.toml.bak-20261121-d78.
#   2. Temporarily appends bl_a29d08_full = true (and ensures bl_intro_frameskip = true).
#   3. Runs tools/start_new_game.sh <outdir> (honor BOOT_WAIT, e.g. 30) to reach CLASS SELECT.
#   4. Sends double-A (Select Class -> Confirm Character -> Gameplay) and
#      captures confirm_char.png plus gp_<t>s.png for GP_TIMES (default: "3 8 15").
#   5. Pulls newest device log(s) to <outdir>/logs/ and summarizes key markers.
#   6. On EXIT (always), force-stops the app and restores borderlands.toml from
#      borderlands.toml.bak-20261121-d78 (verified with cmp -s).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-/tmp/opencode/gameplay_entry}
PKG=com.borderlands.recomp
HOME_DIR="/sdcard/Android/data/${PKG}/files/home"
TOML="${HOME_DIR}/borderlands.toml"
BAK="${HOME_DIR}/borderlands.toml.bak-20261121-d78"
LOG_DIR="${HOME_DIR}/borderlands/logs"
A_X=${A_X:-654}
A_Y=${A_Y:-1239}
A_HOLD_MS=${A_HOLD_MS:-110}

mkdir -p "$OUT/logs"

cleanup() {
    set +e
    adb shell am force-stop "$PKG" >/dev/null 2>&1 || true
    if adb shell "test -f '$BAK'" >/dev/null 2>&1; then
        adb shell "cp '$BAK' '$TOML' && cmp -s '$TOML' '$BAK'" >/dev/null 2>&1 \
            && echo "[cleanup] restored borderlands.toml == bak" \
            || echo "[cleanup] WARNING: failed to restore borderlands.toml" >&2
    fi
}
trap cleanup EXIT

adb get-state >/dev/null
adb shell "test -f '$BAK'" || { echo "missing baseline backup: $BAK" >&2; exit 1; }

adb shell "
    if ! grep -q '^bl_intro_frameskip *= *true' '$TOML'; then
        printf '\nbl_intro_frameskip = true\n' >> '$TOML'
    fi
    if ! grep -q '^bl_a29d08_full *= *true' '$TOML'; then
        printf 'bl_a29d08_full = true\n' >> '$TOML'
    fi
"

echo "== step 1: cold boot -> CLASS SELECT =="
bash "$ROOT/tools/start_new_game.sh" "$OUT"

PID=$(adb shell "pidof $PKG" || true)
echo "pid_after_start=${PID:-NOT_RUNNING}"
if [ -z "$PID" ]; then
    echo "app died before Confirm Character; skipping A taps"
else
    echo "== step 2: A1 -> Confirm Character =="
    adb shell input swipe "$A_X" "$A_Y" "$A_X" "$A_Y" "$A_HOLD_MS"
    sleep 2
    adb exec-out screencap -p > "$OUT/confirm_char.png"

    echo "== step 3: A2 -> Gameplay entry =="
    adb shell input swipe "$A_X" "$A_Y" "$A_X" "$A_Y" "$A_HOLD_MS"
    PREV_T=0
    for t in ${GP_TIMES:-3 8 15}; do
        DT=$((t - PREV_T))
        [ "$DT" -gt 0 ] && sleep "$DT"
        PREV_T=$t
        adb exec-out screencap -p > "$OUT/gp_${t}s.png"
        P=$(adb shell "pidof $PKG" || true)
        echo "gp_${t}s pid=${P:-NOT_RUNNING}"
        [ -z "$P" ] && break
    done
fi

echo "== step 4: pull newest log(s) =="
NEWEST=$(adb shell "ls -t '$LOG_DIR'/borderlands_*.log | head -1" | tr -d '\r')
if [ -n "$NEWEST" ]; then
    BASE=$(basename "$NEWEST" .log)
    for f in $(adb shell "ls '$LOG_DIR'/${BASE}*.log 2>/dev/null" | tr -d '\r'); do
        adb pull "$f" "$OUT/logs/" >/dev/null
    done
    echo "pulled logs -> $OUT/logs/ (primary: $BASE)"
    grep -nE '\[a29d08\]|\[d78\]|MISSING_FUNC|FATAL|unregistered function|VK_ERROR_DEVICE_LOST|Unhandled guest' \
        "$OUT/logs/${BASE}"*.log | head -40 || true
    echo "--- unique MISSING_FUNC ---"
    grep -hoE 'MISSING_FUNC 0x[0-9A-Fa-f]+ lr=0x[0-9A-Fa-f]+' "$OUT/logs/${BASE}"*.log \
        | awk '!seen[$0]++' || true
fi
