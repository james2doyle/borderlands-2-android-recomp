#!/usr/bin/env bash
# Drive a cold boot to CLASS SELECT using verified screen states, not timers.
# Usage: tools/start_new_game.sh [fresh-outdir] [--no-restart]
#   --no-restart  navigate the current app session without force-stopping it
#   MENU_ONLY=1  stop at MAIN MENU instead of selecting NEW GAME
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT="${1:-/tmp/start_new_game}"
if [ "$OUT" = "--no-restart" ]; then
    OUT=/tmp/start_new_game
    NO_RESTART=1
else
    NO_RESTART=0
    [ "${2:-}" = "--no-restart" ] && NO_RESTART=1
fi
if [ -e "$OUT" ] && [ ! -d "$OUT" ]; then
    echo "output path is not a directory: $OUT" >&2
    exit 64
fi
if [ "${ALLOW_EXISTING_OUT:-0}" != "1" ] && [ -d "$OUT" ]; then
    shopt -s nullglob dotglob
    existing=("$OUT"/*)
    shopt -u nullglob dotglob
    if [ "${#existing[@]}" -ne 0 ]; then
        echo "output directory must be empty: $OUT" >&2
        exit 64
    fi
fi
mkdir -p "$OUT"

PKG=${PKG:-com.borderlands.recomp}
ADB_SERIAL=${ADB_SERIAL:-}
NAV_MAX_SECONDS=${NAV_MAX_SECONDS:-180}
TITLE_TIMEOUT=${TITLE_TIMEOUT:-90}
RETRY_AFTER=${RETRY_AFTER:-6}
A_HOLD_MS=${A_HOLD_MS:-110}
EXPECTED_CONFIG=${EXPECTED_CONFIG:-}
TOML=/sdcard/Android/data/${PKG}/files/home/borderlands.toml
CAP=""
CAP_EVENTS=""
SERIAL_ARGS=()
[ -n "$ADB_SERIAL" ] && SERIAL_ARGS=(--serial "$ADB_SERIAL")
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

# shellcheck disable=SC2329 # invoked indirectly by the EXIT trap
kill_capture() {
    # Captures run under setsid, so the PID is the process-group leader;
    # kill the whole group (adb + grep) and fall back to the PID alone.
    [ -n "${1:-}" ] || return 0
    kill -- -"$1" 2>/dev/null || kill "$1" 2>/dev/null || true
    wait "$1" 2>/dev/null || true
}

# shellcheck disable=SC2329 # invoked indirectly by the EXIT trap
cleanup() {
    local rc=$?
    kill_capture "$CAP"
    kill_capture "$CAP_EVENTS"
    CAP=""
    CAP_EVENTS=""
    python3 -B "$ROOT/tools/run_log.py" collect --snapshot "$OUT/log_snapshot.json" --out "$OUT/logs" --adb "$ADB_BIN" "${SERIAL_ARGS[@]}" >/dev/null 2>&1 || true
    return "$rc"
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP

if [ "$NO_RESTART" -eq 0 ]; then
    echo "== stop previous app before log snapshot =="
    adb "${ADB_ARGS[@]}" shell am force-stop "$PKG" || exit 2
    PID=$(query_pid) || exit 2
    [ -z "$PID" ] || { echo "failed to stop $PKG before launch" >&2; exit 2; }
fi

python3 -B "$ROOT/tools/run_log.py" snapshot --out "$OUT" --package "$PKG" --adb "$ADB_BIN" "${SERIAL_ARGS[@]}" || exit 2

if [ "$NO_RESTART" -eq 0 ]; then
    if [ -n "$EXPECTED_CONFIG" ]; then
        adb "${ADB_ARGS[@]}" pull "$TOML" "$OUT/config.launch.toml" >/dev/null || exit 2
        cmp -s "$EXPECTED_CONFIG" "$OUT/config.launch.toml" || {
            echo "launch TOML differs from the verified effective config" >&2
            exit 2
        }
    fi
    adb "${ADB_ARGS[@]}" logcat -c || exit 2
    adb "${ADB_ARGS[@]}" shell am start -n "$PKG/.BorderlandsActivity" >/dev/null || exit 2
else
    echo "== navigate current session =="
fi

if [ "${CAPTURE_LOGCAT:-1}" = "1" ]; then
    # setsid gives each capture its own process group so cleanup can take the
    # whole adb|grep pipeline down, not just its wrapper.
    setsid bash -c '
        bin=$1; secs=$2; shift 2
        exec timeout "$secs" "$bin" "$@" logcat -v threadtime Borderlands:V "*:S"
    ' _ "$ADB_BIN" "$NAV_MAX_SECONDS" "${ADB_ARGS[@]}" > "$OUT/button.log" 2>&1 &
    CAP=$!
    setsid bash -c '
        bin=$1; shift
        "$bin" "$@" logcat -v threadtime 2>/dev/null | grep --line-buffered -E "MISSING_FUNC|FATAL|unregistered function|VK_ERROR_DEVICE_LOST|Unhandled guest|Fatal signal|SIGABRT|SIGSEGV|\\[a29d08\\]|\\[d78\\]|\\[borderlands\\]\\[state\\]|MegaIntro|frameskip"
    ' _ "$ADB_BIN" "${ADB_ARGS[@]}" > "$OUT/events.log" &
    CAP_EVENTS=$!
fi

TARGET=class-select
[ "${MENU_ONLY:-0}" = "1" ] && TARGET=main-menu
INPUT_PROBE_ARGS=()
case "${PHASE0_INPUT_PROBE:-0}" in
    1|[Tt][Rr][Uu][Ee]) INPUT_PROBE_ARGS=(--input-probe) ;;
esac
ARGS=(--out "$OUT" --target "$TARGET" --package "$PKG" --max-seconds "$NAV_MAX_SECONDS" --title-timeout "$TITLE_TIMEOUT" --retry-after "$RETRY_AFTER" --a-hold-ms "$A_HOLD_MS" --gp-times "" "${SERIAL_ARGS[@]}" "${INPUT_PROBE_ARGS[@]}")
python3 -B "$ROOT/tools/gameplay_watch.py" "${ARGS[@]}"
NAV_STATUS=$?

adb "${ADB_ARGS[@]}" logcat -d -v brief 2>/dev/null | grep -E "MegaIntro|frameskip|introskip|MISSING_FUNC|FATAL|SIGABRT|feedmov|movieclose" > "$OUT/game.log" || true

echo "== navigation status: $NAV_STATUS =="
echo "Verify gameplay_result.json and captured milestones, not just screenshots."
exit "$NAV_STATUS"
