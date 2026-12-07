#!/usr/bin/env bash
# Android BL2 CONTINUE (load-save) A/B harness for tools/ab_test.py.
#
# Drives one run of a recorded load-save replay through tools/replay_continue_save.py
# and writes the run_result.json / config evidence / run-log manifest that
# tools/run_log_verify.py and tools/ab_test.py require. The NEW GAME harness
# (tools/test_gameplay_entry.sh) is unchanged; this is the load-save equivalent.
#
# Usage (ab_test.py invokes this as `bash tools/test_continue_replay.sh <outdir>`):
#   BL_TEST_CVAR=bl_name BL_TEST_VALUE=true  # treatment; omit both for control
#   CONTINUE_REPLAY_LOG=<recorded session log>   # required
#   ADB_SERIAL=<serial>                         # optional
#   SETTLE_SECONDS=90                           # budget to reach hud_ready
#   POST_HUD_SECONDS=25                         # observation window after hud_ready
#
# Like the NEW GAME harness, this applies the same common CVARs to every arm so
# the only difference between control and treatment is BL_TEST_CVAR. It refuses
# to start while the app is running unless ALLOW_RUNNING=1, force-stops the app
# on every exit path, and restores the real pre-run TOML byte-for-byte.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:?usage: test_continue_replay.sh <fresh-outdir>}
PKG=${PKG:-com.borderlands.recomp}
ADB_SERIAL=${ADB_SERIAL:-}
HOME_DIR=/sdcard/Android/data/${PKG}/files/home
TOML=${HOME_DIR}/borderlands.toml
REPLAY_LOG=${CONTINUE_REPLAY_LOG:-}
SETTLE_SECONDS=${SETTLE_SECONDS:-90}
POST_HUD_SECONDS=${POST_HUD_SECONDS:-25}
TAP_MS=${TAP_MS:-20}
TITLE_TIMEOUT=${TITLE_TIMEOUT:-120}
BL_TEST_CVAR=${BL_TEST_CVAR:-}
BL_TEST_VALUE=${BL_TEST_VALUE:-}
ALLOW_RUNNING=${ALLOW_RUNNING:-0}

ADB_BIN=${ADB:-adb}
ADB_ARGS=()
SERIAL_ARGS=()
[ -n "$ADB_SERIAL" ] && ADB_ARGS=(-s "$ADB_SERIAL") && SERIAL_ARGS=(--serial "$ADB_SERIAL")
adb() { command "$ADB_BIN" "$@"; }
query_pid() {
    local output rc
    : > "$OUT/pidof.stderr"
    output=$(adb "${ADB_ARGS[@]}" shell pidof "$PKG" 2>"$OUT/pidof.stderr")
    rc=$?
    if [ "$rc" -gt 1 ] || [ -s "$OUT/pidof.stderr" ]; then
        return 1
    fi
    printf '%s' "$output"
}
stop_app() {
    adb "${ADB_ARGS[@]}" shell am force-stop "$PKG" >/dev/null 2>&1 || return 1
    local pid
    pid=$(query_pid) || return 1
    [ -z "$pid" ]
}

if [ -e "$OUT" ] && [ ! -d "$OUT" ]; then
    echo "output path is not a directory: $OUT" >&2
    exit 64
fi
if [ -d "$OUT" ]; then
    shopt -s nullglob dotglob
    existing=("$OUT"/*)
    shopt -u nullglob dotglob
    for path in "${existing[@]}"; do
        [ "${path##*/}" = "harness.log" ] && continue
        echo "output directory must be fresh/empty: $OUT (found $path)" >&2
        exit 64
    done
fi
mkdir -p "$OUT/logs" "$OUT/shots"

if [ -z "$REPLAY_LOG" ] || [ ! -f "$REPLAY_LOG" ]; then
    echo "CONTINUE_REPLAY_LOG must point at a recorded session log (got '${REPLAY_LOG}')" >&2
    exit 2
fi

BACKUP_CAPTURED=0
CLEANUP_DONE=0
CLEANUP_OK=1
CONFIG_RESTORE_OK=0
APP_STOPPED=0
LOG_COLLECTION_OK=0
REPLAY_STATUS="harness_error"
REPLAY_MESSAGE=""
REPLAY_PID=""
CONFIG_BEFORE_SHA=""
CONFIG_RESTORED_SHA=""
CONFIG_SHA=""

cleanup() {
    [ "$CLEANUP_DONE" -eq 1 ] && return
    if stop_app; then
        APP_STOPPED=1
    else
        APP_STOPPED=0
        CLEANUP_OK=0
        echo "[cleanup] WARNING: $PKG is still running or ADB failed" >&2
    fi
    if [ "$BACKUP_CAPTURED" -eq 1 ]; then
        if adb "${ADB_ARGS[@]}" push "$OUT/config.before.toml" "$TOML" >/dev/null 2>&1 \
            && adb "${ADB_ARGS[@]}" pull "$TOML" "$OUT/config.restored.toml" >/dev/null 2>&1 \
            && cmp -s "$OUT/config.before.toml" "$OUT/config.restored.toml"; then
            CONFIG_RESTORE_OK=1
            CONFIG_RESTORED_SHA=$(sha256sum "$OUT/config.restored.toml" | cut -d' ' -f1)
            echo "[cleanup] restored pre-run borderlands.toml"
        else
            CONFIG_RESTORE_OK=0
            CLEANUP_OK=0
            echo "[cleanup] WARNING: failed to restore pre-run borderlands.toml" >&2
        fi
    fi
    CLEANUP_DONE=1
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP

adb "${ADB_ARGS[@]}" get-state >/dev/null || exit 2
if [ "$ALLOW_RUNNING" != "1" ]; then
    if existing_pid=$(query_pid) && [ -n "$existing_pid" ]; then
        echo "refusing to run: $PKG is already running (pid $existing_pid)." >&2
        echo "This harness force-stops the app when it runs; set ALLOW_RUNNING=1 only if you intend to restart it." >&2
        exit 3
    fi
fi
stop_app || { echo "could not stop $PKG before capturing config" >&2; exit 2; }
adb "${ADB_ARGS[@]}" pull "$TOML" "$OUT/config.before.toml" >/dev/null || exit 2
BACKUP_CAPTURED=1
CONFIG_BEFORE_SHA=$(sha256sum "$OUT/config.before.toml" | cut -d' ' -f1)

# Snapshot before the run so collect only pulls this run's rotations.
python3 -B "$ROOT/tools/run_log.py" snapshot --out "$OUT" --package "$PKG" --adb "$ADB_BIN" \
    "${SERIAL_ARGS[@]}" || exit 2

# Common settings identical in both arms; the treatment adds exactly one key.
ASSIGN=(--assign bl_touch_input_log=true --assign mnk_mode=true)
if [ -n "$BL_TEST_CVAR" ] || [ -n "$BL_TEST_VALUE" ]; then
    if [ -z "$BL_TEST_CVAR" ] || [ -z "$BL_TEST_VALUE" ]; then
        echo "BL_TEST_CVAR and BL_TEST_VALUE must be supplied together" >&2
        exit 2
    fi
    [[ "$BL_TEST_CVAR" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]] || { echo "invalid BL_TEST_CVAR" >&2; exit 2; }
    ASSIGN+=(--assign "$BL_TEST_CVAR=$BL_TEST_VALUE")
fi
python3 -B "$ROOT/tools/android_cvar.py" --input "$OUT/config.before.toml" \
    --output "$OUT/config.effective.toml" "${ASSIGN[@]}" || exit 2
CONFIG_SHA=$(sha256sum "$OUT/config.effective.toml" | cut -d' ' -f1)
adb "${ADB_ARGS[@]}" push "$OUT/config.effective.toml" "$TOML" >/dev/null || exit 2
adb "${ADB_ARGS[@]}" pull "$TOML" "$OUT/config.device.toml" >/dev/null || exit 2
cmp -s "$OUT/config.effective.toml" "$OUT/config.device.toml" || {
    echo "on-device borderlands.toml differs from the effective run config" >&2
    exit 2
}

# The harness owns the config: it pushed the effective bytes and restores the
# pre-run bytes, so replay_continue_save.py runs embedded and never writes the
# device TOML. POST_HUD_SECONDS keeps the run alive after hud_ready long enough
# for the verdict layer (1 warmup + 2 FPS windows of 5 s).
python3 -B "$ROOT/tools/replay_continue_save.py" \
    --log "$REPLAY_LOG" --out "$OUT/replay" --serial "$ADB_SERIAL" \
    --toml "$TOML" --tap-ms "$TAP_MS" --title-timeout "$TITLE_TIMEOUT" \
    --settle-seconds "$SETTLE_SECONDS" --post-hud-seconds "$POST_HUD_SECONDS" \
    --effective-config "$OUT/config.effective.toml" > "$OUT/replay.log" 2>&1
REPLAY_EXIT=$?
if [ -f "$OUT/replay/replay_result.json" ]; then
    REPLAY_STATUS=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["status"])' "$OUT/replay/replay_result.json")
    REPLAY_MESSAGE=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["message"])' "$OUT/replay/replay_result.json")
    REPLAY_PID=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1])).get("pid") or "")' "$OUT/replay/replay_result.json")
    cp "$OUT/replay/shots/end_screen.png" "$OUT/gameplay_hud.png" 2>/dev/null || true
    # Required cross-arm image for --target continue-hud: the title card the
    # replay started from. The HUD frame is diagnostic only.
    title_shot=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1])).get("title_shot") or "")' "$OUT/replay/replay_result.json")
    if [ -n "$title_shot" ] && [ -f "$title_shot" ]; then
        cp "$title_shot" "$OUT/title_card.png"
    fi
    cp "$OUT/replay/replay_result.json" "$OUT/final_result.json" 2>/dev/null || true
else
    REPLAY_STATUS="harness_error"
    REPLAY_MESSAGE="replay_continue_save.py produced no replay_result.json (exit $REPLAY_EXIT)"
fi
# Freeze guest writes and restore the pre-run config BEFORE collecting evidence
# and building run_result.json, so the recorded flags describe the final state.
cleanup
trap - EXIT INT TERM HUP
python3 -B "$ROOT/tools/run_log.py" collect --snapshot "$OUT/log_snapshot.json" --out "$OUT/logs" \
    --adb "$ADB_BIN" "${SERIAL_ARGS[@]}" > "$OUT/collect.log" 2>&1 && LOG_COLLECTION_OK=1

export RESULT_REPLAY_STATUS="$REPLAY_STATUS"
export RESULT_REPLAY_MESSAGE="$REPLAY_MESSAGE"
export RESULT_REPLAY_PID="$REPLAY_PID"
export RESULT_CONFIG_BEFORE_SHA="$CONFIG_BEFORE_SHA"
export RESULT_CONFIG_RESTORED_SHA="$CONFIG_RESTORED_SHA"
export RESULT_CONFIG_RESTORE_OK="$CONFIG_RESTORE_OK"
export RESULT_APP_STOPPED="$APP_STOPPED"
export RESULT_CLEANUP_OK="$CLEANUP_OK"
export RESULT_LOG_COLLECTION_OK="$LOG_COLLECTION_OK"
export RESULT_CONFIG_SHA="$CONFIG_SHA"
export RESULT_BL_TEST_CVAR="$BL_TEST_CVAR"
export RESULT_BL_TEST_VALUE="$BL_TEST_VALUE"
export RESULT_SETTLE_SECONDS="$SETTLE_SECONDS"
python3 - "$OUT" <<'PY'
import json
import os
from pathlib import Path
import sys

out = Path(sys.argv[1])
status = os.environ["RESULT_REPLAY_STATUS"]
reached = status == "passed"
milestones = ["gameplay_hud"] if reached else []
result = {
    "schema_version": 1,
    "status": status,
    "milestones": milestones,
    "required_milestones": ["gameplay_hud"],
    "pid": os.environ["RESULT_REPLAY_PID"] or None,
    "config_sha256": os.environ["RESULT_CONFIG_SHA"],
    "config_before_sha256": os.environ["RESULT_CONFIG_BEFORE_SHA"],
    "config_restored_sha256": os.environ["RESULT_CONFIG_RESTORED_SHA"],
    "config_restore_ok": os.environ["RESULT_CONFIG_RESTORE_OK"] == "1",
    "app_stopped": os.environ["RESULT_APP_STOPPED"] == "1",
    "log_collection_ok": os.environ["RESULT_LOG_COLLECTION_OK"] == "1",
    "log_dir": "logs",
    "details": {
        "message": os.environ["RESULT_REPLAY_MESSAGE"],
        "target": "CONTINUE load-save replay reaching [borderlands][state] hud_ready",
        "settle_seconds": float(os.environ["RESULT_SETTLE_SECONDS"]),
        "treatment": {
            "name": os.environ["RESULT_BL_TEST_CVAR"] or None,
            "value": os.environ["RESULT_BL_TEST_VALUE"] or None,
        },
        "cleaned_up": os.environ["RESULT_CLEANUP_OK"] == "1",
    },
}
(out / "run_result.json").write_text(json.dumps(result, indent=2, sort_keys=True) + "\n",
                                    encoding="utf-8")
print(json.dumps({key: result[key] for key in (
    "status", "milestones", "required_milestones", "pid", "config_restore_ok",
    "app_stopped", "log_collection_ok")}, sort_keys=True))
PY
BUILD_STATUS=$?
[ "$BUILD_STATUS" -eq 0 ] || exit "$BUILD_STATUS"

REQUIRED_MILESTONES=gameplay_hud REQUIRED_SCREENSHOTS="title_card.png gameplay_hud.png" \
    REQUIRED_GP_TIMES="" bash "$ROOT/tools/verify_run.sh" "$OUT" > "$OUT/verify.log" 2>&1
VERIFY_STATUS=$?
echo "verify exit=$VERIFY_STATUS (see $OUT/verify.log)"
[ "$CLEANUP_OK" -eq 1 ] && [ "$LOG_COLLECTION_OK" -eq 1 ] || exit 1
exit "$VERIFY_STATUS"
