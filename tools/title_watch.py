#!/usr/bin/env python3
"""title_watch.py - hold START only while the BL2 interactive title card is up.

REQUIREMENT: skip the movies when using this script. The device
borderlands.toml MUST have bl_intro_skip = true and
bl_intro_frameskip = true (startup-card skip in src/movies_intro_skip.cpp)
before launching; otherwise this watcher sits through the full startup
intro movies (and the Attract reel behind the title card) and title
detection/menu reach is delayed or never happens. Verify both keys in
files/home/borderlands.toml before every run. (Attract.bik itself is
not skipped - it must play for the title/menu transition; the skip
above covers the startup cards ahead of it.)

Why: menu reach through the attract reel is erratic. The one screen that must
be acted on is the static BL2 logo title card; every other screen (intro/attract
video, transitions) must be left alone, and the menu must never receive a
START press; gameplay_watch.py handles CONTINUE/NEW GAME selection afterward.
This watches screencaps and sends START as a
sustained keyboard keyevent (mnk_mode keybind_start = Enter) only on the title
signature. A quick Enter keyevent is not enough on this build; START must be
held past the platform long-press timeout. No touch coordinates are used.

Title signature (measured on 2026-11-20 clean-render captures):
  center warm/yellow fraction > 0.05  AND  outer warm fraction < 0.01
  title card: center 0.088, outer 0.000
  clean menu: center 0.001, outer 0.001 (white UI text instead)
  legal/logo screens: center 0.000, outer 0.000
The outer ring is the discriminator: the BL2 logo is warm and central on a dark
background; menu backgrounds and video frames do not put warm pixels at the
frame edges. Older cyan-title builds are still accepted as a fallback.

On a title hit the watcher sends START, re-checks after 1.2 s, and only sends
the second START at the 3 s mark if the title signature is still up (the first
press can already open the menu; a blind second START then backs out to the
attract, as seen in run9). It never presses on any other signature.

Exit: after a press, two consecutive checks either static (pixel-change
fraction < 15%) or a bright screen with substantial white UI text in the
center (the clean menu) are reported as the menu candidate. The title's
"Press (A) button" text is too small to match. Screenshots of the title hits
and the final candidate are kept under --out for eyeball verification.

Usage:
  python3 -B tools/title_watch.py --out /tmp/title_watch
  python3 -B tools/title_watch.py --out DIR --dry-run      # never presses
  python3 -B tools/title_watch.py --out DIR --no-exit      # keep watching
  python3 -B tools/title_watch.py --out DIR --max-seconds 300
"""
import argparse
import io
import math
import os
import subprocess
import sys
import time

from PIL import Image


class AdbError(RuntimeError):
    pass

SHOT_W, SHOT_H = 200, 90
START_TIMEOUT_MS = 2500
# Startup cards can match the legacy cyan title fallback (run9: luma 14 at
# 0.6 s). Do not press before the real interactive card can be up.
TITLE_MIN_UPTIME_S = 8.0
PACKAGE = "com.borderlands.recomp"


def adb_cmd(serial, *args):
    cmd = [os.environ.get("ADB", "adb")]
    if serial:
        cmd += ["-s", serial]
    return cmd + list(args)


def hold_start(serial, timeout_ms):
    # Sustained START via keyboard (mnk_mode keybind_start = "X,Return").
    try:
        subprocess.run(adb_cmd(serial, "shell", "input", "keyevent",
                               "--longpress", "KEYCODE_ENTER"),
                       check=True, timeout=max(15.0, timeout_ms / 1000.0 + 10.0))
    except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired) as exc:
        raise AdbError(f"START input delivery failed: {exc}") from exc


def sh(*args, **kwargs):
    return subprocess.run(args, check=True, capture_output=True, **kwargs)


def game_pid(serial, package=PACKAGE):
    try:
        res = subprocess.run(adb_cmd(serial, "shell", "pidof", package),
                             capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise AdbError(f"pidof failed: {exc}") from exc
    if res.returncode == 1 and not res.stdout.strip() and not res.stderr.strip():
        return None
    if res.returncode != 0:
        raise AdbError(f"pidof failed: {res.stderr.strip() or res.stdout.strip()}")
    pid = res.stdout.strip()
    return pid.split()[0] if pid else None


def wait_for_pid(serial, package=PACKAGE, timeout=15.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        pid = game_pid(serial, package)
        if pid:
            return pid
        time.sleep(0.5)
    return None


def dump_crash_tail(serial, out_dir):
    res = subprocess.run(adb_cmd(serial, "logcat", "-d", "-t", "200"),
                         capture_output=True, text=True, errors="replace", timeout=10)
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
    png = sh(*adb_cmd(serial, "exec-out", "screencap", "-p"), timeout=20).stdout
    return Image.open(io.BytesIO(png)).convert("RGB")


def features(im):
    small = im.resize((SHOT_W, SHOT_H))
    px = small.load()
    cx0, cx1 = int(SHOT_W * 0.20), int(SHOT_W * 0.80)
    cy0, cy1 = int(SHOT_H * 0.15), int(SHOT_H * 0.85)
    inner_n = outer_n = 0
    inner_warm = outer_warm = 0
    inner_white = outer_white = 0
    inner_cyan = outer_cyan = 0
    luma = []
    for y in range(SHOT_H):
        for x in range(SHOT_W):
            r, g, b = px[x, y]
            # BL2's clean title logo is yellow/orange on black.
            warm = r > 145 and g > 95 and b < 120 and r > b + 55 and g > b + 25
            white = r > 200 and g > 200 and b > 200
            cyan = b > 120 and g > 100 and r < 120 and b > r + 50 and g > r + 30
            if cx0 <= x < cx1 and cy0 <= y < cy1:
                inner_n += 1
                inner_warm += warm
                inner_white += white
                inner_cyan += cyan
            else:
                outer_n += 1
                outer_warm += warm
                outer_white += white
                outer_cyan += cyan
            luma.append(0.299 * r + 0.587 * g + 0.114 * b)
    return (inner_warm / max(inner_n, 1), outer_warm / max(outer_n, 1),
            inner_white / max(inner_n, 1), outer_white / max(outer_n, 1),
            inner_cyan / max(inner_n, 1), outer_cyan / max(outer_n, 1), luma,
            sum(luma) / max(len(luma), 1))


def changed_fraction(a, b):
    n = min(len(a), len(b))
    changed = sum(1 for i in range(n) if abs(a[i] - b[i]) > 12)
    return changed / max(n, 1)


def is_title(warm_center, warm_outer, cyan_center, cyan_outer):
    # Current clean render: warm/yellow logo. Keep the old cyan signature as a
    # fallback for builds captured before the color fix.
    return ((warm_center > 0.05 and warm_outer < 0.01) or
            (cyan_center > 0.05 and cyan_outer < 0.01))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="/tmp/title_watch")
    ap.add_argument("--serial", default=None)
    ap.add_argument("--package", default=PACKAGE)
    ap.add_argument("--hold-ms", type=int, default=START_TIMEOUT_MS)
    ap.add_argument("--min-title-seconds", type=float, default=TITLE_MIN_UPTIME_S,
                    help="ignore title-like frames during the first N seconds")
    ap.add_argument("--interval", type=float, default=1.2)
    ap.add_argument("--max-seconds", type=float, default=240.0)
    ap.add_argument("--max-presses", type=int, default=4)
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--no-exit", action="store_true",
                    help="keep watching until max-seconds (still presses only on the title)")
    args = ap.parse_args()
    timings = (args.interval, args.max_seconds, args.hold_ms, args.min_title_seconds)
    if (not all(math.isfinite(float(v)) for v in timings)
            or args.interval <= 0 or args.max_seconds <= 0
            or args.hold_ms <= 0 or args.max_presses < 1
            or args.min_title_seconds < 0):
        ap.error("interval/max-seconds/hold-ms must be positive; max-presses >= 1")

    os.makedirs(args.out, exist_ok=True)
    pid = wait_for_pid(args.serial, args.package)
    if not pid:
        print("launch timeout: package did not appear", flush=True)
        return 2
    pid = check_alive(args.serial, args.package, pid, args.out, "startup")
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
        im = screencap(args.serial)
        (center, outer, white_center, white_outer, cyan_center, cyan_outer, luma,
         mean_luma) = features(im)
        change = changed_fraction(last_luma, luma) if last_luma is not None else 0.0
        last_luma = luma
        title = (time.monotonic() - start >= args.min_title_seconds
                 and is_title(center, outer, cyan_center, cyan_outer))
        tag = "TITLE" if title else ("stable" if change < 0.15 else "motion")
        print("%5.1fs n=%d center=%.3f outer=%.3f luma=%.0f change=%.2f %s"
              % (time.monotonic() - start, n, center, outer, mean_luma, change, tag),
              flush=True)
        if title:
            stable = 0
            menu_like = 0
            if not args.dry_run and presses >= args.max_presses:
                print(f"title input limit reached ({presses} START presses)", flush=True)
                return 1
            if not args.dry_run:
                im.save(os.path.join(args.out, "title_%02d.png" % (presses + 1)))
                hold_start(args.serial, args.hold_ms)
                presses += 1
                print("  -> sustained START keyevent (KEYCODE_ENTER longpress, "
                      "press #%d)" % presses, flush=True)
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
                c2, o2, wc2, wo2, cc2, co2, l2, m2 = features(im2)
                last_luma = l2
                if is_title(c2, o2, cc2, co2):
                    time.sleep(1.8)
                    if not check_alive(args.serial, args.package, pid, args.out,
                                       "before second press"):
                        return 2
                    # The menu can appear during this wait. Require the title
                    # immediately before the second START, not only at t+1.2s.
                    im3 = screencap(args.serial)
                    c3, o3, wc3, wo3, cc3, co3, l3, m3 = features(im3)
                    if not is_title(c3, o3, cc3, co3):
                        print("  -> title gone before second press; second withheld", flush=True)
                        last_luma = l3
                        time.sleep(args.interval)
                        continue
                    if presses >= args.max_presses:
                        print(f"title input limit reached ({presses} START presses)", flush=True)
                        return 1
                    hold_start(args.serial, args.hold_ms)
                    presses += 1
                    last_luma = l3
                    print("  -> still title; held START again at the 3 s mark (press #%d)"
                          % presses, flush=True)
                else:
                    print("  -> title gone after first press; second press withheld", flush=True)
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
                print("VERIFY BY EYE: menu must show MAIN MENU text; CONTINUE or NEW GAME may be highlighted.",
                      flush=True)
                return 0
        else:
            stable = 0
        # Clean menu: the UI puts substantial white text in the center, while
        # the title logo (warm) is gone. Two consecutive hits avoid a single
        # bright transition frame.
        if (not args.no_exit and presses > 0 and white_center > 0.05
                and mean_luma > 50.0):
            menu_like += 1
            if menu_like >= 2:
                if not check_alive(args.serial, args.package, pid, args.out, "before exit"):
                    return 2
                im.save(os.path.join(args.out, "final_candidate.png"))
                print("band/menu signature after a press -> final_candidate.png", flush=True)
                print("VERIFY BY EYE: menu must show MAIN MENU text; CONTINUE or NEW GAME may be highlighted.",
                      flush=True)
                return 0
        else:
            menu_like = 0
        time.sleep(args.interval)
    print("stopped after %.0fs, presses=%d (no stable candidate)" %
          (time.monotonic() - start, presses), flush=True)
    return 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AdbError, OSError, subprocess.CalledProcessError,
            subprocess.TimeoutExpired) as exc:
        print(f"harness/ADB error: {exc}", file=sys.stderr, flush=True)
        sys.exit(3)
