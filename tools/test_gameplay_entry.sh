#!/usr/bin/env bash
# Android BL2 state-driven NEW GAME -> CLASS SELECT -> CONFIRM -> blue intro.
# TARGET=post-confirm (default) stops at the verified blue intro; TARGET=gameplay-hud
# additionally requires the engine's [borderlands][state] hud_ready marker.
# Refuses to start if $PKG is already running; set ALLOW_RUNNING=1 to
# intentionally replace a running instance (the harness force-stops it when it runs).
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-/tmp/gameplay_entry}
PKG=${PKG:-com.borderlands.recomp}
ADB_SERIAL=${ADB_SERIAL:-}
HOME_DIR=/sdcard/Android/data/${PKG}/files/home
TOML=${HOME_DIR}/borderlands.toml
GP_TIMES=${GP_TIMES:-3 8 15}
TARGET=${TARGET:-post-confirm}
NAV_MAX_SECONDS=${NAV_MAX_SECONDS:-180}
TITLE_TIMEOUT=${TITLE_TIMEOUT:-90}
RETRY_AFTER=${RETRY_AFTER:-6}
A_HOLD_MS=${A_HOLD_MS:-110}
HOLD_FORWARD_SECONDS=${HOLD_FORWARD_SECONDS:-0}
EXERCISE_GAMEPLAY=${EXERCISE_GAMEPLAY:-0}
BL_TEST_CVAR=${BL_TEST_CVAR:-}
BL_TEST_VALUE=${BL_TEST_VALUE:-}
VERIFY_RUN=${VERIFY_RUN:-1}
ALLOW_RUNNING=${ALLOW_RUNNING:-0}
BACKUP_CAPTURED=0
PREFLIGHT_REFUSED=0
CLEANUP_DONE=0
CLEANUP_OK=1
CONFIG_RESTORE_OK=0
APP_STOPPED=0
LOG_COLLECTION_OK=1
CONFIG_BEFORE_SHA=""
CONFIG_RESTORED_SHA=""
CLASS_STATUS=1
NAV_STATUS=1
CAP_STAGE2=""
CAP_STAGE2_EVENTS=""
ADB_BIN=${ADB:-adb}
ADB_ARGS=()
[ -n "$ADB_SERIAL" ] && ADB_ARGS=(-s "$ADB_SERIAL")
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
SERIAL_ARGS=()
[ -n "$ADB_SERIAL" ] && SERIAL_ARGS=(--serial "$ADB_SERIAL")
HOLD_FORWARD_ARGS=()
# Skip the optional forward-hold flag for the default zero (0, 0.0, .00, ...);
# gameplay_watch.py validates the value whenever it is passed.
if [ -n "${HOLD_FORWARD_SECONDS//[0.]/}" ]; then
    HOLD_FORWARD_ARGS=(--hold-forward-seconds "$HOLD_FORWARD_SECONDS")
fi
EXERCISE_ARGS=()
EXERCISE_FLAG=0
INPUT_PROBE_ARGS=()
case "${PHASE0_INPUT_PROBE:-0}" in
    1|[Tt][Rr][Uu][Ee]) INPUT_PROBE_ARGS=(--input-probe) ;;
esac
# EXERCISE_GAMEPLAY=1 (or true) opts into the post-hud_ready movement, aim
# and action exercise. The default leaves existing runs unchanged.
case "$EXERCISE_GAMEPLAY" in
    1|[Tt][Rr][Uu][Ee])
        EXERCISE_ARGS=(--exercise-gameplay)
        EXERCISE_FLAG=1
        ;;
esac
export PKG ADB_SERIAL NAV_MAX_SECONDS TITLE_TIMEOUT RETRY_AFTER A_HOLD_MS
export TARGET
export ALLOW_EXISTING_OUT=1

case "$TARGET" in
    post-confirm|gameplay-hud) ;;
    *) echo "TARGET must be post-confirm or gameplay-hud (got: $TARGET)" >&2; exit 2 ;;
esac
if [ "$EXERCISE_FLAG" -eq 1 ] && [ "$TARGET" != "gameplay-hud" ]; then
    echo "EXERCISE_GAMEPLAY is only applied to TARGET=gameplay-hud" >&2
fi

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
mkdir -p "$OUT/logs"

stop_app() {
    adb "${ADB_ARGS[@]}" shell am force-stop "$PKG" >/dev/null 2>&1 || return 1
    local pid
    pid=$(query_pid) || return 1
    [ -z "$pid" ]
}

cleanup() {
    [ "$CLEANUP_DONE" -eq 1 ] && return
    if [ "${PREFLIGHT_REFUSED:-0}" -eq 1 ]; then
        CLEANUP_DONE=1
        return
    fi
    if stop_app; then
        APP_STOPPED=1
    else
        APP_STOPPED=0
        CLEANUP_OK=0
        echo "[cleanup] WARNING: $PKG is still running or ADB failed" >&2
    fi
    # Keep event capture alive through the verified shutdown, then synchronize
    # both writers before any file-log collection or result construction.
    # Captures run under setsid, so kill the whole process group.
    if [ -n "$CAP_STAGE2" ]; then kill -- -"$CAP_STAGE2" 2>/dev/null || kill "$CAP_STAGE2" 2>/dev/null || true; wait "$CAP_STAGE2" 2>/dev/null || true; fi
    if [ -n "$CAP_STAGE2_EVENTS" ]; then kill -- -"$CAP_STAGE2_EVENTS" 2>/dev/null || kill "$CAP_STAGE2_EVENTS" 2>/dev/null || true; wait "$CAP_STAGE2_EVENTS" 2>/dev/null || true; fi
    if [ "$BACKUP_CAPTURED" -eq 1 ]; then
        if adb "${ADB_ARGS[@]}" push "$OUT/config.before.toml" "$TOML" >/dev/null 2>&1             && adb "${ADB_ARGS[@]}" pull "$TOML" "$OUT/config.restored.toml" >/dev/null 2>&1             && cmp -s "$OUT/config.before.toml" "$OUT/config.restored.toml"; then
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
        PREFLIGHT_REFUSED=1
        exit 3
    fi
fi
stop_app || { echo "could not stop $PKG before capturing config" >&2; exit 2; }
adb "${ADB_ARGS[@]}" pull "$TOML" "$OUT/config.before.toml" >/dev/null || exit 2
BACKUP_CAPTURED=1
CONFIG_BEFORE_SHA=$(sha256sum "$OUT/config.before.toml" | cut -d' ' -f1)

if [ -n "$BL_TEST_CVAR" ] || [ -n "$BL_TEST_VALUE" ]; then
    if [ -z "$BL_TEST_CVAR" ] || [ -z "$BL_TEST_VALUE" ]; then
        echo "BL_TEST_CVAR and BL_TEST_VALUE must be supplied together" >&2
        exit 2
    fi
    [[ "$BL_TEST_CVAR" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]] || { echo "invalid BL_TEST_CVAR" >&2; exit 2; }
fi

ASSIGN=(--assign bl_intro_frameskip=true --assign bl_a29d08_full=true --assign mnk_mode=true --assign vulkan_pipeline_pressure_log=true --assign audio_volcado_s=0)
[ -z "$BL_TEST_CVAR" ] || ASSIGN+=(--assign "$BL_TEST_CVAR=$BL_TEST_VALUE")
if [ -n "${PHASE0_BASELINE_INTERVAL_S:-}" ]; then
    [[ "$PHASE0_BASELINE_INTERVAL_S" =~ ^[0-9]+$ ]] || { echo "PHASE0_BASELINE_INTERVAL_S must be an integer" >&2; exit 2; }
    (( PHASE0_BASELINE_INTERVAL_S >= 1 && PHASE0_BASELINE_INTERVAL_S <= 60 )) || { echo "PHASE0_BASELINE_INTERVAL_S must be in 1..60" >&2; exit 2; }
    ASSIGN+=(--assign "perf_baseline_interval_s=$PHASE0_BASELINE_INTERVAL_S")
fi
python3 -B "$ROOT/tools/android_cvar.py" --input "$OUT/config.before.toml" --output "$OUT/config.effective.toml" "${ASSIGN[@]}" || exit 2
adb "${ADB_ARGS[@]}" push "$OUT/config.effective.toml" "$TOML" >/dev/null || exit 2
adb "${ADB_ARGS[@]}" pull "$TOML" "$OUT/config.device.toml" >/dev/null || exit 2
cmp -s "$OUT/config.effective.toml" "$OUT/config.device.toml" || {
    echo "on-device borderlands.toml differs from the effective run config" >&2
    exit 2
}
CONFIG_SHA=$(sha256sum "$OUT/config.effective.toml" | cut -d' ' -f1)
export EXPECTED_CONFIG="$OUT/config.effective.toml"

echo "== stage 1: verified boot -> CLASS SELECT =="
bash "$ROOT/tools/start_new_game.sh" "$OUT"
CLASS_STATUS=$?
if [ -f "$OUT/gameplay_result.json" ]; then
    cp "$OUT/gameplay_result.json" "$OUT/class_result.json" || CLASS_STATUS=2
    if [ -f "$OUT/events.jsonl" ]; then
        cp "$OUT/events.jsonl" "$OUT/class_events.jsonl" || CLASS_STATUS=2
    fi
elif [ "$CLASS_STATUS" -eq 0 ]; then
    CLASS_STATUS=2
fi

STAGE2_SINCE=$(adb "${ADB_ARGS[@]}" shell "date '+%m-%d %H:%M:%S.000'") || CLASS_STATUS=2
[ -n "$STAGE2_SINCE" ] || CLASS_STATUS=2
if [ "$CLASS_STATUS" -eq 0 ]; then
    echo "== stage 2: verified CLASS SELECT -> CONFIRM -> blue intro =="
    rm -f "$OUT/gameplay_result.json" "$OUT/events.jsonl" "$OUT/final_result.json"
    setsid bash -c '
        bin=$1; secs=$2; since=$3; shift 3
        exec timeout "$secs" "$bin" "$@" logcat -T "$since" -v threadtime Borderlands:V "*:S"
    ' _ "$ADB_BIN" "$NAV_MAX_SECONDS" "$STAGE2_SINCE" "${ADB_ARGS[@]}" >> "$OUT/button.log" 2>&1 &
    CAP_STAGE2=$!
    setsid bash -c '
        bin=$1; since=$2; shift 2
        "$bin" "$@" logcat -T "$since" -v threadtime 2>/dev/null | grep --line-buffered -E "MISSING_FUNC|FATAL|unregistered function|VK_ERROR_DEVICE_LOST|Unhandled guest|Fatal signal|SIGABRT|SIGSEGV|\\[a29d08\\]|\\[d78\\]|\\[borderlands\\]\\[state\\]|MegaIntro|frameskip"
    ' _ "$ADB_BIN" "$STAGE2_SINCE" "${ADB_ARGS[@]}" >> "$OUT/events.log" &
    CAP_STAGE2_EVENTS=$!
    python3 -B "$ROOT/tools/gameplay_watch.py" --out "$OUT" --target "$TARGET" --skip-title --package "$PKG" --max-seconds "$NAV_MAX_SECONDS" --retry-after "$RETRY_AFTER" --a-hold-ms "$A_HOLD_MS" --gp-times "$GP_TIMES" "${HOLD_FORWARD_ARGS[@]}" "${EXERCISE_ARGS[@]}" "${INPUT_PROBE_ARGS[@]}" "${SERIAL_ARGS[@]}"
    NAV_STATUS=$?
else
    NAV_STATUS=$CLASS_STATUS
fi
[ ! -f "$OUT/gameplay_result.json" ] || cp "$OUT/gameplay_result.json" "$OUT/final_result.json" || NAV_STATUS=2

# Capture Android input-to-present evidence while the process is still alive.
if adb "${ADB_ARGS[@]}" shell pidof "$PKG" >/dev/null 2>&1; then
    adb "${ADB_ARGS[@]}" shell dumpsys gfxinfo "$PKG" framestats > "$OUT/framestats.txt" || true
fi

# Freeze guest writes/rotation before final collection; cleanup repeats this
# verified stop as a no-op and then restores the original config.
if ! stop_app; then
    APP_STOPPED=0
    CLEANUP_OK=0
fi
python3 -B "$ROOT/tools/run_log.py" collect --snapshot "$OUT/log_snapshot.json" --out "$OUT/logs" --adb "$ADB_BIN" "${SERIAL_ARGS[@]}" || LOG_COLLECTION_OK=0
cleanup
trap - EXIT INT TERM HUP

export RESULT_CONFIG_BEFORE_SHA="$CONFIG_BEFORE_SHA"
export RESULT_CONFIG_RESTORED_SHA="$CONFIG_RESTORED_SHA"
export RESULT_CONFIG_RESTORE_OK="$CONFIG_RESTORE_OK"
export RESULT_APP_STOPPED="$APP_STOPPED"
export RESULT_CLEANUP_DONE="$CLEANUP_DONE"
export RESULT_CLEANUP_OK="$CLEANUP_OK"
export RESULT_LOG_COLLECTION_OK="$LOG_COLLECTION_OK"
export RESULT_CONFIG_SHA="$CONFIG_SHA"
export RESULT_CLASS_STATUS="$CLASS_STATUS"
export RESULT_NAV_STATUS="$NAV_STATUS"
export RESULT_BL_TEST_CVAR="$BL_TEST_CVAR"
export RESULT_BL_TEST_VALUE="$BL_TEST_VALUE"
export RESULT_TARGET="$TARGET"
python3 - "$OUT" <<'PY'
import json
import os
from pathlib import Path
import sys

out = Path(sys.argv[1])

def load(name):
    path = out / name
    if not path.exists():
        return {}
    return json.loads(path.read_text(encoding="utf-8"))

class_result = load("class_result.json")
final = load("final_result.json")
final_details = final.get("details", class_result.get("details", {}))
if not isinstance(final_details, dict):
    final_details = {"message": final_details}
milestones = []
for item in class_result.get("milestones", []) + final.get("milestones", []):
    if item not in milestones:
        milestones.append(item)
target = os.environ["RESULT_TARGET"]
required = ["main_menu", "class_select", "confirm_character", "post_confirm"]
if target == "gameplay-hud":
    required.append("gameplay_hud")
restore_ok = os.environ["RESULT_CONFIG_RESTORE_OK"] == "1"
app_stopped = os.environ["RESULT_APP_STOPPED"] == "1"
cleanup_ok = os.environ["RESULT_CLEANUP_OK"] == "1"
logs_ok = os.environ["RESULT_LOG_COLLECTION_OK"] == "1"
class_exit = int(os.environ["RESULT_CLASS_STATUS"])
nav_exit = int(os.environ["RESULT_NAV_STATUS"])
fresh_final = bool(final) and final.get("target") == target
class_pid = class_result.get("pid")
final_pid = final.get("pid")
observation_pids = [record.get("pid") for record in final.get("observation_records", [])
                    if isinstance(record, dict)]
pids_continuous = bool(class_pid and final_pid and class_pid == final_pid
                       and not final_details.get("pid_error")
                       and all(pid == final_pid for pid in observation_pids))
complete = (fresh_final and class_exit == 0 and nav_exit == 0
            and all(name in milestones for name in required)
            and pids_continuous and restore_ok and app_stopped and cleanup_ok and logs_ok)
status = final.get("status", class_result.get("status", "harness_error"))
if status in {"passed", "pass", "success"} and not complete:
    status = "harness_error"
if not restore_ok or not app_stopped or not cleanup_ok or not logs_ok:
    status = "harness_error"
result = {
    "schema_version": 1,
    "status": status,
    "milestones": milestones,
    "required_milestones": required,
    "pid": final.get("pid", class_result.get("pid")),
    "config_sha256": os.environ["RESULT_CONFIG_SHA"],
    "config_before_sha256": os.environ["RESULT_CONFIG_BEFORE_SHA"],
    "config_restored_sha256": os.environ["RESULT_CONFIG_RESTORED_SHA"],
    "config_restore_ok": restore_ok,
    "app_stopped": app_stopped,
    "log_collection_ok": logs_ok,
    "log_dir": "logs",
    "details": {
        "message": final_details.get("message", ""),
        "gp_times": final_details.get("gp_times"),
        "post_confirm_signature": final_details.get("post_confirm_signature"),
        "class_exit": class_exit,
        "navigation_exit": nav_exit,
        "target": (
            "gameplay HUD confirmed by [borderlands][state] hud_ready"
            if target == "gameplay-hud"
            else "post-confirm blue Windshear intro (not a gameplay claim)"),
        "fresh_final_result": fresh_final,
        "pids_continuous": pids_continuous,
        "treatment": {
            "name": os.environ["RESULT_BL_TEST_CVAR"] or None,
            "value": os.environ["RESULT_BL_TEST_VALUE"] or None,
        },
        "cleaned_up": os.environ["RESULT_CLEANUP_DONE"] == "1" and cleanup_ok,
    },
}
(out / "run_result.json").write_text(json.dumps(result, indent=2, sort_keys=True) + "\n", encoding="utf-8")
print(json.dumps({k: result[k] for k in ("status", "milestones", "required_milestones", "config_restore_ok", "app_stopped", "log_collection_ok")}, sort_keys=True))
PY
BUILD_STATUS=$?
[ "$BUILD_STATUS" -eq 0 ] || exit "$BUILD_STATUS"

if [ "$VERIFY_RUN" != "0" ]; then
    bash "$ROOT/tools/verify_run.sh" "$OUT"
    VERIFY_STATUS=$?
else
    VERIFY_STATUS=$NAV_STATUS
fi
if [ "$CLEANUP_OK" -ne 1 ] || [ "$LOG_COLLECTION_OK" -ne 1 ]; then
    exit 1
fi
exit "$VERIFY_STATUS"
