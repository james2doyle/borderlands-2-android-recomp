#!/usr/bin/env python3
"""title_watch.py - press START only while the BL2 interactive title card is up.

Why: menu reach through the attract reel is erratic. The one screen that must
be acted on is the static BL2 logo title card; every other screen (intro/attract
video, transitions) must be left alone, and the menu must NEVER receive a press
(NEW GAME is highlighted). This watches screencaps and presses Enter (66, the
BorderlandsActivity Enter->START mapping) only on the title signature.

Title signature (measured on 2026-11-19 captures, 3200x1440 screenshots):
  center cyan fraction > 0.05  AND  outer cyan fraction < 0.01
  title card: center 0.093, outer 0.000
  teal/black broken menu: center 0.030-0.092, outer 0.031-0.075
  attract/video: center <= 0.030, outer 0.006-0.036
The outer ring is the discriminator: the title's cyan logo is central on a dark
background; the menu's teal bands reach the frame edges.

On a title hit the watcher sends START, re-checks after 1.2 s, and only sends
the second START at the 3 s mark if the title signature is still up (the first
press can already open the menu; a blind second START then backs out to the
attract, as seen in run9). It never presses on any other signature.

Exit: after a press, two consecutive checks either static (pixel-change
fraction < 15%) or matching the current broken-menu band signature
(0.02 < outer cyan < 0.25, mean luma 15-140) are reported as the menu
candidate. The real menu animates its feedback bands (2 s change 0.2-0.5), so
the band check is normally the one that fires; the static check covers a clean
menu. Screenshots of the title hits and the final candidate are kept under
--out for eyeball verification.

Usage:
  python3 -B tools/title_watch.py --out /tmp/opencode/title_watch
  python3 -B tools/title_watch.py --out DIR --dry-run      # never presses
  python3 -B tools/title_watch.py --out DIR --no-exit      # keep watching
  python3 -B tools/title_watch.py --out DIR --max-seconds 300
"""
import argparse
import io
import os
import subprocess
import sys
import time

from PIL import Image

SHOT_W, SHOT_H = 200, 90
KEYEVENT = "66"
PACKAGE = "com.borderlands.recomp"


def adb_cmd(serial, *args):
    cmd = ["adb"]
    if serial:
        cmd += ["-s", serial]
    return cmd + list(args)


def sh(*args, **kwargs):
    return subprocess.run(args, check=True, capture_output=True, **kwargs)


def game_pid(serial, package=PACKAGE):
    res = subprocess.run(adb_cmd(serial, "shell", "pidof", package),
                         capture_output=True, text=True)
    pid = res.stdout.strip()
    return pid.split()[0] if pid else None


def dump_crash_tail(serial, out_dir):
    res = subprocess.run(adb_cmd(serial, "logcat", "-d", "-t", "200"),
                         capture_output=True, text=True, errors="replace")
    hits = [
        line for line in res.stdout.splitlines()
        if any(k in line for k in (
            "FATAL", "SIGSEGV", "SIGABRT", "DEVICE_LOST",
            "tombstone", "WIN DEATH", "has died", "Fatal signal"
        ))
    ]
    tail = hits[-12:] if hits else res.stdout.splitlines()[-12:]
    if tail:
        with open(os.path.join(out_dir, "crash_log.txt"), "w") as f:
            f.write("\n".join(tail) + "\n")
        for line in tail[-6:]:
            print("  log:", line, flush=True)


def check_alive(serial, package, expected_pid, out_dir, step):
    pid = game_pid(serial, package)
    if not pid:
        print("CRASH/EXIT: %s is not running (%s; was pid %s)"
              % (package, step, expected_pid or "none"), flush=True)
        dump_crash_tail(serial, out_dir)
        return None
    if expected_pid and pid != expected_pid:
        print("RESTARTED: %s pid changed %s -> %s (%s)"
              % (package, expected_pid, pid, step), flush=True)
        dump_crash_tail(serial, out_dir)
        return None
    return pid


def screencap(serial):
    png = sh(*adb_cmd(serial, "exec-out", "screencap", "-p")).stdout
    return Image.open(io.BytesIO(png)).convert("RGB")


def features(im):
    small = im.resize((SHOT_W, SHOT_H))
    px = small.load()
    cx0, cx1 = int(SHOT_W * 0.20), int(SHOT_W * 0.80)
    cy0, cy1 = int(SHOT_H * 0.15), int(SHOT_H * 0.85)
    inner_n = inner_cyan = outer_n = outer_cyan = 0
    luma = []
    for y in range(SHOT_H):
        for x in range(SHOT_W):
            r, g, b = px[x, y]
            cyan = b > 120 and g > 100 and r < 120 and b > r + 50 and g > r + 30
            if cx0 <= x < cx1 and cy0 <= y < cy1:
                inner_n += 1
                inner_cyan += cyan
            else:
                outer_n += 1
                outer_cyan += cyan
            luma.append(0.299 * r + 0.587 * g + 0.114 * b)
    return (inner_cyan / max(inner_n, 1), outer_cyan / max(outer_n, 1), luma,
            sum(luma) / max(len(luma), 1))


def changed_fraction(a, b):
    n = min(len(a), len(b))
    changed = sum(1 for i in range(n) if abs(a[i] - b[i]) > 12)
    return changed / max(n, 1)


def is_title(center, outer):
    return center > 0.05 and outer < 0.01


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="/tmp/opencode/title_watch")
    ap.add_argument("--serial", default=None)
    ap.add_argument("--package", default=PACKAGE)
    ap.add_argument("--interval", type=float, default=1.2)
    ap.add_argument("--max-seconds", type=float, default=240.0)
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--no-exit", action="store_true",
                    help="keep watching until max-seconds (still presses only on the title)")
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    pid = check_alive(args.serial, args.package, None, args.out, "startup")
    if not pid:
        return 2
    start = time.monotonic()
    presses = 0
    stable = 0
    menu_like = 0
    last_luma = None
    n = 0
    print("watching for the title card (press=%s, pid=%s)" % (not args.dry_run, pid),
          flush=True)
    while time.monotonic() - start < args.max_seconds:
        n += 1
        if not check_alive(args.serial, args.package, pid, args.out, "loop #%d" % n):
            return 2
        try:
            im = screencap(args.serial)
        except subprocess.CalledProcessError as e:
            print("screencap failed:", e, flush=True)
            time.sleep(args.interval)
            continue
        center, outer, luma, mean_luma = features(im)
        change = changed_fraction(last_luma, luma) if last_luma is not None else 0.0
        last_luma = luma
        title = is_title(center, outer)
        tag = "TITLE" if title else ("stable" if change < 0.15 else "motion")
        print("%5.1fs n=%d center=%.3f outer=%.3f luma=%.0f change=%.2f %s"
              % (time.monotonic() - start, n, center, outer, mean_luma, change, tag),
              flush=True)
        if title:
            stable = 0
            menu_like = 0
            if not args.dry_run:
                im.save(os.path.join(args.out, "title_%02d.png" % (presses + 1)))
                subprocess.run(adb_cmd(args.serial, "shell", "input", "keyevent", KEYEVENT),
                               check=False)
                presses += 1
                print("  -> pressed %s (press #%d)" % (KEYEVENT, presses), flush=True)
                # User-prescribed 2026-11-19 flow: the first START dismisses
                # the title segment and a second START ~3 s later enters the
                # menu. Guard the second press with a re-check so it can never
                # land on the menu (run9: the first press already opened it and
                # the blind second backed out to the attract).
                time.sleep(1.2)
                if not check_alive(args.serial, args.package, pid, args.out,
                                   "after press #%d" % presses):
                    return 2
                im2 = screencap(args.serial)
                c2, o2, l2, m2 = features(im2)
                if is_title(c2, o2):
                    time.sleep(1.8)
                    if not check_alive(args.serial, args.package, pid, args.out,
                                       "before second press"):
                        return 2
                    subprocess.run(adb_cmd(args.serial, "shell", "input", "keyevent", KEYEVENT),
                                   check=False)
                    presses += 1
                    print("  -> still title; pressed again at the 3 s mark (press #%d)" % presses,
                          flush=True)
                else:
                    print("  -> title gone after first press; second press withheld", flush=True)
                last_luma = l2
            time.sleep(args.interval)
            continue
        # Candidate exits (never press here): a static screen, or the teal/black
        # band signature of the current broken menu (dark frame, cyan reaching
        # the outer ring, no central logo). The real menu animates its bands, so
        # the second check is the one that normally fires.
        if not args.no_exit and presses > 0 and change < 0.15:
            stable += 1
            if stable >= 2:
                if not check_alive(args.serial, args.package, pid, args.out, "before exit"):
                    return 2
                im.save(os.path.join(args.out, "final_candidate.png"))
                print("stable non-title screen after a press -> final_candidate.png", flush=True)
                print("VERIFY BY EYE: menu must show MAIN MENU text (NEW GAME is highlighted).",
                      flush=True)
                return 0
        else:
            stable = 0
        if (not args.no_exit and presses > 0 and 0.02 < outer < 0.25
                and 15.0 < mean_luma < 140.0):
            menu_like += 1
            if menu_like >= 2:
                if not check_alive(args.serial, args.package, pid, args.out, "before exit"):
                    return 2
                im.save(os.path.join(args.out, "final_candidate.png"))
                print("band/menu signature after a press -> final_candidate.png", flush=True)
                print("VERIFY BY EYE: menu must show MAIN MENU text (NEW GAME is highlighted).",
                      flush=True)
                return 0
        else:
            menu_like = 0
        time.sleep(args.interval)
    print("stopped after %.0fs, presses=%d (no stable candidate)" %
          (time.monotonic() - start, presses), flush=True)
    return 1


if __name__ == "__main__":
    sys.exit(main())
