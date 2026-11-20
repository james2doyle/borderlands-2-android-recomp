#!/bin/bash
# reach_menu.sh — cold boot to the BL2 verified menu, hands-free.
# Proven 2026-11-19 on APK b0d099eb (Enter->START mapping in
# BorderlandsActivity.dispatchKeyEvent) with the troca toml staged.
# Flow: boot -> 66 skips logo segment -> 66 advances -> 66 x4 mash lands
# the menu (title window is short; the mash covers it). NO input after the
# menu shot — NEW GAME is highlighted, confirming would start a run.
# The troca probe logs at most 8 lines at scene build and they rotate out
# of the ring buffer fast (streamtick spam), so they are captured live to
# troca-live.txt instead of dumped at the end.
# Usage: tools/reach_menu.sh [outdir]   (default: /tmp/opencode/reach_menu)
set -u
OUT="${1:-/tmp/opencode/reach_menu}"
mkdir -p "$OUT"
PKG="com.borderlands.recomp"
CAP=""
BOOT_PID=""

check_alive() {
  local step="$1"
  local cur
  cur="$(adb shell pidof "$PKG" 2>/dev/null | awk '{print $1}')"
  if [ -z "$cur" ]; then
    echo "CRASH/EXIT: $PKG is not running ($step; was pid ${BOOT_PID:-none})" >&2
    adb logcat -d -t 200 | grep -E "FATAL|SIGSEGV|SIGABRT|DEVICE_LOST|tombstone|WIN DEATH|has died|Fatal signal" | tail -12 > "$OUT/crash_log.txt"
    tail -6 "$OUT/crash_log.txt" >&2
    [ -n "$CAP" ] && kill "$CAP" 2>/dev/null || true
    exit 2
  fi
  if [ -n "$BOOT_PID" ] && [ "$cur" != "$BOOT_PID" ]; then
    echo "RESTARTED: $PKG pid changed $BOOT_PID -> $cur ($step)" >&2
    [ -n "$CAP" ] && kill "$CAP" 2>/dev/null || true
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
adb logcat -s NFSMW-rex:V '*:S' 2>/dev/null | grep --line-buffered "troca" > "$OUT/troca-live.txt" &
CAP=$!
sleep 23
check_alive "before rm_boot"
adb exec-out screencap -p > "$OUT/rm_boot.png"
adb shell input keyevent 66; sleep 8; check_alive "after s1"; adb exec-out screencap -p > "$OUT/rm_s1.png"
adb shell input keyevent 66; sleep 6; check_alive "after s2"; adb exec-out screencap -p > "$OUT/rm_s2.png"
for i in 1 2 3 4; do check_alive "before mash $i"; adb shell input keyevent 66; sleep 2; done
sleep 5; check_alive "before rm_menu"; adb exec-out screencap -p > "$OUT/rm_menu.png"
sleep 10; check_alive "before rm_menu_stable"; adb exec-out screencap -p > "$OUT/rm_menu_stable.png"
kill "$CAP" 2>/dev/null || true
echo "== troca fires this session: $(wc -l < "$OUT/troca-live.txt") =="
head -8 "$OUT/troca-live.txt"
echo "== shots: rm_boot rm_s1 rm_s2 rm_menu rm_menu_stable in $OUT =="
echo "VERIFY BY EYE: rm_menu must show MAIN MENU text. If attract instead, rerun."
