#!/usr/bin/env bash
# Start the Borderlands Android port on the attached adb device, wait for the
# title screen, and capture evidence (screenshot, logcat, app logs).
#
# Usage: android/run_test.sh [wait-seconds] [--marker REGEX] [--settle SECS]
#                            [--logs N|all] [--focus]
#
#   wait-seconds   overall timeout / fixed sleep when --marker is absent (default: 45)
#   --marker REGEX poll logcat for REGEX and stop the wait early once seen
#                  (e.g. 'Attract.bik'); falls back to the full timeout
#   --settle SECS  extra sleep after the marker fires before capturing (default: 10)
#   --logs N|all   pull only the newest N files from the app log dir (default: 2;
#                  'all' restores the old full-directory pull)
#   --focus        also capture the dumpsys focused-window lines (slow; off by default)
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PKG=com.borderlands.recomp
ACTIVITY=$PKG/.BorderlandsActivity
# HOME set by BorderlandsActivity: config, saves, shader cache and logs.
APP_HOME=/sdcard/Android/data/$PKG/files/home
APP_LOGS=$APP_HOME/borderlands/logs

WAIT=45
MARKER=""
SETTLE=10
LOGS_N=2
FOCUS=0

if [[ ${1:-} =~ ^[0-9]+$ ]]; then
    WAIT=$1
    shift
fi
while (($#)); do
    case "$1" in
        --marker)
            MARKER=${2:?missing REGEX for --marker}
            shift 2
            ;;
        --settle)
            SETTLE=${2:?missing SECS for --settle}
            shift 2
            ;;
        --logs)
            LOGS_N=${2:?missing N|all for --logs}
            shift 2
            ;;
        --focus) FOCUS=1; shift ;;
        -h | --help)
            sed -n '2,13p' "$0"
            exit 0
            ;;
        *)
            echo "usage: $0 [wait-seconds] [--marker REGEX] [--settle SECS] [--logs N|all] [--focus]" >&2
            exit 2
            ;;
    esac
done

command -v adb >/dev/null 2>&1 || {
    echo "adb not found in PATH" >&2
    exit 1
}
adb get-state >/dev/null 2>&1 || {
    echo "no adb device attached" >&2
    exit 1
}

STAMP=$(date +%Y%m%d-%H%M%S)
OUT=$ROOT/artifacts/android
SHOT=$OUT/title-screen-$STAMP.png
LOGCAT=$OUT/logcat-$STAMP.txt
LOGS=$OUT/logs-$STAMP
mkdir -p "$OUT"

echo "== clearing logcat and restarting $ACTIVITY =="
adb logcat -c || echo "warning: could not clear logcat" >&2
adb shell am force-stop "$PKG"
adb shell am start -n "$ACTIVITY"

if [ -n "$MARKER" ]; then
    echo "== waiting up to ${WAIT}s for marker /$MARKER/, then settling ${SETTLE}s =="
    deadline=$((SECONDS + WAIT))
    while ((SECONDS < deadline)); do
        if adb logcat -d -s NFSMW-rex:V '*:S' 2>/dev/null | grep -qE "$MARKER"; then
            echo "-- marker seen after ${SECONDS}s"
            break
        fi
        sleep 2
    done
    sleep "$SETTLE"
else
    echo "== waiting ${WAIT}s for the title screen =="
    sleep "$WAIT"
fi

echo "== screencap -> $SHOT =="
adb exec-out screencap -p >"$SHOT"
[ -s "$SHOT" ] || {
    echo "screencap produced no data" >&2
    exit 1
}

echo "== logcat -> $LOGCAT =="
adb logcat -d -v threadtime \
    Borderlands:V SDL:V NFSMW-rex:V FH2-driver:V DEBUG:V AndroidRuntime:V \
    libc:V vulkan:V Adreno:V '*:S' >"$LOGCAT"

echo "== external files: $APP_HOME =="
adb shell ls -la "$APP_HOME" || echo "(missing: $APP_HOME)"

if adb shell ls "$APP_LOGS" >/dev/null 2>&1; then
    echo "== pulling logs -> $LOGS =="
    mkdir -p "$LOGS"
    if [ "$LOGS_N" = "all" ]; then
        adb pull "$APP_LOGS" "$LOGS"
    else
        adb shell "ls -t '$APP_LOGS' | head -$LOGS_N" | tr -d '\r' | while IFS= read -r f; do
            [ -n "$f" ] && adb pull "$APP_LOGS/$f" "$LOGS/"
        done
    fi
else
    echo "(no logs directory at $APP_LOGS)"
fi

if ((FOCUS)); then
    echo "== focused window =="
    adb shell "dumpsys window | grep -E 'mCurrentFocus|mFocusedApp'" || true
fi

PID=$(adb shell pidof "$PKG" 2>/dev/null || true)
echo "== pid: ${PID:-<not running>} =="

echo "artifacts:"
echo "  $SHOT"
echo "  $LOGCAT"
if [ -d "$LOGS" ]; then
    echo "  $LOGS/"
fi
