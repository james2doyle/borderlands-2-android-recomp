#!/usr/bin/env bash
# Copy the extracted game into the app's external files directory and start it.
#
# Usage: android/push_game.sh [--no-start]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PKG=com.borderlands.recomp
DEST=/sdcard/Android/data/$PKG/files/game

[ -f "$ROOT/game/default.xex" ] || {
    echo "game/default.xex is missing; extract your own disc first" >&2; exit 1; }

echo "== pushing $ROOT/game to $DEST =="
adb shell mkdir -p "$DEST"
adb push "$ROOT/game/." "$DEST/"
# adb creates files as the shell user; make sure the app can read them.
adb shell chmod -R a+rX "/sdcard/Android/data/$PKG/files"

if [ "${1:-}" != "--no-start" ]; then
    echo "== starting $PKG =="
    adb shell am force-stop "$PKG" || true
    adb shell am start -n "$PKG/.BorderlandsActivity"
fi
