#!/bin/bash
# start_new_game.sh — cold boot to a Borderlands 2 NEW GAME via the exact
# overlay taps captured from the 2026-11-20 manual run.
#
# Captured sequence (device 30c1f958):
#   launch -> 25.93 s -> START down at raw (137,1195), held ~47 ms
#   -> 5.11 s -> A down at raw (654,1239), held ~108 ms
#   -> NEW GAME / MegaIntro
#
# The tap coordinates are the raw overlay positions, inside the Java buttons
# (START bounds [84,1104][305,1356], A bounds [560,1104][812,1356]). The app
# logs every press as "BTN touch label=... rawX=... rawY=..." on tag
# Borderlands, so a replay can be checked against this file.
#
# Presses are synthesized as short holds, not `input tap`: a tap is only ~2 ms
# down/up and the guest input poll regularly misses it (the title card stays
# up). The hold durations below match the captured physical presses. The
# START->A wait defaults to 7 s because the title->menu transition was still
# running at the captured 5.1 s on a cold boot; the menu itself is stable.
#
# Usage: tools/start_new_game.sh [outdir] [--no-restart]
#   --no-restart  replay the taps without force-stopping/starting the app
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT="${1:-/tmp/opencode/start_new_game}"
if [ "$OUT" = "--no-restart" ]; then
    OUT=/tmp/opencode/start_new_game
    NO_RESTART=1
else
    NO_RESTART=0
    [ "${2:-}" = "--no-restart" ] && NO_RESTART=1
fi
mkdir -p "$OUT"

PKG=com.borderlands.recomp
BOOT_WAIT=${BOOT_WAIT:-26}
START_TO_A_WAIT=${START_TO_A_WAIT:-7}
START_HOLD_MS=${START_HOLD_MS:-50}
A_HOLD_MS=${A_HOLD_MS:-110}
START_X=${START_X:-137}
START_Y=${START_Y:-1195}
A_X=${A_X:-654}
A_Y=${A_Y:-1239}
CAP=""

# Zero-distance swipe is a timed press: down, hold, up. The guest only sees
# presses that survive at least one input poll.
press() {
    adb shell input swipe "$1" "$2" "$1" "$2" "$3"
}

cleanup() {
    [ -n "$CAP" ] && kill "$CAP" 2>/dev/null || true
}
trap cleanup EXIT

if [ "$NO_RESTART" -eq 0 ]; then
    echo "== cold boot =="
    adb shell am force-stop "$PKG"
    adb logcat -c
    adb shell am start -n "$PKG/.BorderlandsActivity" >/dev/null
    echo "launch $(date +%T); waiting ${BOOT_WAIT}s for the menu/title"
else
    echo "== replay without restart; waiting ${BOOT_WAIT}s =="
fi

# Capture only the Java button log here; it is tiny and survives the game's
# streamtick spam. Game-side lines are pulled separately at the end.
timeout 120 adb logcat -v threadtime Borderlands:V '*:S' > "$OUT/button.log" 2>&1 &
CAP=$!

sleep "$BOOT_WAIT"
adb exec-out screencap -p > "$OUT/ng_before_start.png"
echo "START press ($START_X,$START_Y) ${START_HOLD_MS}ms $(date +%T)"
press "$START_X" "$START_Y" "$START_HOLD_MS"
if [ "${MENU_ONLY:-0}" = "1" ]; then
    sleep "$START_TO_A_WAIT"
    adb exec-out screencap -p > "$OUT/menu_only.png"
    echo "menu-only: stopped after START at $(date +%T)"
    exit 0
fi
sleep "$START_TO_A_WAIT"
adb exec-out screencap -p > "$OUT/ng_before_a.png"
echo "A press ($A_X,$A_Y) ${A_HOLD_MS}ms $(date +%T)"
press "$A_X" "$A_Y" "$A_HOLD_MS"
sleep 6
adb exec-out screencap -p > "$OUT/ng_after_a.png"
sleep 9
adb exec-out screencap -p > "$OUT/ng_intro.png"

PID=$(adb shell pidof "$PKG" 2>/dev/null | awk '{print $1}')
echo "pid=${PID:-<not running>}"
adb logcat -d -v brief | grep -E "MegaIntro|frameskip|introskip|MISSING_FUNC|FATAL|SIGABRT|feedmov|movieclose" > "$OUT/game.log" 2>/dev/null || true
adb shell "ls -t /sdcard/Android/data/$PKG/files/home/borderlands/logs 2>/dev/null | head -1" | tr -d '\r' |
    while read -r f; do
        [ -n "$f" ] && adb shell "grep -E 'MegaIntro|frameskip|introskip|MISSING_FUNC|feedmov|movieclose' /sdcard/Android/data/$PKG/files/home/borderlands/logs/$f | tail -40" >> "$OUT/game.log"
    done || true

echo "== shots =="
ls -l "$OUT"/ng_*.png 2>/dev/null || true
echo "== button log =="
tail -20 "$OUT/button.log" 2>/dev/null || true
echo "== game markers =="
tail -20 "$OUT/game.log" 2>/dev/null || true
echo "VERIFY BY EYE: ng_before_start should show the menu/title; ng_after_a should enter NEW GAME."
