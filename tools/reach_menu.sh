#!/bin/bash
# reach_menu.sh — cold boot to the BL2 verified menu, hands-free.
# Flow: boot -> title_watch.py watches for the verified BL2 title-card
# signature and holds START on the on-screen button only while it is up.
# Fixed sleeps miss the title when boot time shifts; a quick Enter keyevent
# is not enough on the clean-render build.
# NO input after the menu shot — NEW GAME is highlighted, confirming would
# start a run.
# The troca probe logs at most 8 lines at scene build and they rotate out
# of the ring buffer fast (streamtick spam), so they are captured live to
# troca-live.txt instead of dumped at the end.
# Usage: tools/reach_menu.sh [outdir]   (default: /tmp/reach_menu)
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT="${1:-/tmp/reach_menu}"
mkdir -p "$OUT"
PKG="com.borderlands.recomp"
CAP=""
BOOT_PID=""

# Captures run under setsid; kill the whole group so adb|grep cannot outlive
# the script when it is interrupted.
stop_capture() {
  [ -n "$CAP" ] || return 0
  kill -- -"$CAP" 2>/dev/null || kill "$CAP" 2>/dev/null || true
  CAP=""
}
trap stop_capture EXIT
trap 'exit 130' INT TERM HUP

check_alive() {
  local step="$1"
  local cur
  cur="$(adb shell pidof "$PKG" 2>/dev/null | awk '{print $1}')"
  if [ -z "$cur" ]; then
    echo "CRASH/EXIT: $PKG is not running ($step; was pid ${BOOT_PID:-none})" >&2
    adb logcat -d -t 200 | grep -E "FATAL|SIGSEGV|SIGABRT|DEVICE_LOST|tombstone|WIN DEATH|has died|Fatal signal" | tail -12 > "$OUT/crash_log.txt"
    tail -6 "$OUT/crash_log.txt" >&2
    stop_capture
    exit 2
  fi
  if [ -n "$BOOT_PID" ] && [ "$cur" != "$BOOT_PID" ]; then
    echo "RESTARTED: $PKG pid changed $BOOT_PID -> $cur ($step)" >&2
    stop_capture
    exit 2
  fi
  BOOT_PID="$cur"
}

echo "== cold boot =="
adb shell am force-stop "$PKG"
adb logcat -c
adb shell am start -n "$PKG/.BorderlandsActivity" >/dev/null
echo "boot $(date +%T)"
sleep 2
check_alive "after launch"
# Background capture: troca lines rotate out fast, grep them live.
setsid bash -c 'adb logcat -s NFSMW-rex:V "*:S" 2>/dev/null | grep --line-buffered "troca"' > "$OUT/troca-live.txt" &
CAP=$!
sleep 4
check_alive "before rm_boot"
adb exec-out screencap -p > "$OUT/rm_boot.png"

# Fixed sleeps miss the short title window when boot time shifts. Let the
# verified title-signature watcher hold START only while the title is up.
# --no-exit keeps it from declaring a bright transition frame the menu; the
# fixed 45 s budget covers the measured ~8-30 s title window.
python3 -B "$ROOT/tools/title_watch.py" --out "$OUT/watch" --max-seconds 45 \
    --no-exit > "$OUT/watch.log" 2>&1 || true
check_alive "after title_watch"
PRESSES=$(grep -c 'held START' "$OUT/watch.log" 2>/dev/null || true)
echo "== title_watch START holds: ${PRESSES:-0} =="
if [ "${PRESSES:-0}" -eq 0 ]; then
    echo "title_watch did not see the title card (see $OUT/watch.log)" >&2
    tail -20 "$OUT/watch.log" >&2
fi
adb exec-out screencap -p > "$OUT/rm_menu.png"
sleep 8
check_alive "before rm_menu_stable"
adb exec-out screencap -p > "$OUT/rm_menu_stable.png"

stop_capture
echo "== troca fires this session: $(wc -l < "$OUT/troca-live.txt") =="
head -8 "$OUT/troca-live.txt"
echo "== shots: rm_boot rm_menu rm_menu_stable in $OUT (watcher: $OUT/watch) =="
echo "VERIFY BY EYE: rm_menu must show MAIN MENU text. If attract instead, rerun."
