#!/usr/bin/env python3
"""menu_dpad_baseline.py - Reach MAIN MENU via title_watch.py and benchmark DPAD input latency.

Backs up and restores device borderlands.toml, enables perf_baseline (1 s interval),
reaches MAIN MENU using title_watch.py, verifies DPAD movement visually, and collects
10 spaced DPAD samples to report frame cadence and input-to-present latency.
"""
import argparse
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import title_watch

PKG = title_watch.PACKAGE
HOME_DIR = f"/sdcard/Android/data/{PKG}/files/home"
TOML_PATH = f"{HOME_DIR}/borderlands.toml"
LOGS_DIR = f"{HOME_DIR}/borderlands/logs"

# TouchControlsView DPAD coordinates on 3200x1440 (x=0.113*W, y=0.38*H, r=0.22*H*0.5):
DPAD_X = 362
DPAD_DOWN_Y = 642
DPAD_UP_Y = 452

PERF_RE = re.compile(r"\[perf-baseline\]\s+(.*)")


def adb(serial, *args, check=True, timeout=20):
    return subprocess.run(
        title_watch.adb_cmd(serial, *args),
        check=check,
        capture_output=True,
        text=True,
        errors="replace",
        timeout=timeout,
    )


def backup_toml(serial, out_dir):
    res = adb(serial, "shell", "cat", TOML_PATH, check=False)
    if res.returncode != 0:
        return None
    backup_path = os.path.join(out_dir, "borderlands.toml.bak")
    with open(backup_path, "w") as f:
        f.write(res.stdout)
    return res.stdout


def push_toml(serial, content, out_dir):
    tmp_path = os.path.join(out_dir, "borderlands.toml.tmp")
    with open(tmp_path, "w") as f:
        f.write(content)
    adb(serial, "push", tmp_path, TOML_PATH)


def patch_toml(original_text, overrides=()):
    override_keys = {k.strip(): v.strip() for k, v in (item.split("=", 1) for item in overrides)}
    override_keys.setdefault("perf_baseline", "true")
    override_keys.setdefault("perf_baseline_interval_s", "1")
    lines = []
    for line in (original_text or "").splitlines():
        stripped = line.strip()
        key = stripped.split("=", 1)[0].strip() if "=" in stripped and not stripped.startswith("#") else None
        if key in override_keys:
            continue
        lines.append(line)
    for k, v in override_keys.items():
        lines.append(f"{k} = {v}")
    return "\n".join(lines) + "\n"


def send_touch_dpad(serial, down=True, hold_ms=90):
    y = DPAD_DOWN_Y if down else DPAD_UP_Y
    adb(serial, "shell", "input", "swipe", str(DPAD_X), str(y), str(DPAD_X), str(y), str(hold_ms))


def send_key_dpad(serial, down=True):
    key = "KEYCODE_DPAD_DOWN" if down else "KEYCODE_DPAD_UP"
    adb(serial, "shell", "input", "keycombination", "KEYCODE_SHIFT_LEFT", key)


def newest_log(serial):
    res = adb(serial, "shell", f"ls -t {LOGS_DIR}/borderlands_*.log 2>/dev/null | head -n 1")
    return res.stdout.strip()


def parse_kv(line):
    out = {}
    for tok in line.split():
        if "=" in tok:
            k, v = tok.split("=", 1)
            out[k] = v
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--out", default="/tmp/menu_dpad_baseline")
    p.add_argument("--serial", default=None)
    p.add_argument("--mode", choices=("touch", "key"), default="touch")
    p.add_argument("--samples", type=int, default=10)
    p.add_argument("--interval", type=float, default=1.2)
    p.add_argument("--set", action="append", default=[], help="TOML override key=value")
    args = p.parse_args()

    os.makedirs(args.out, exist_ok=True)
    orig_toml = backup_toml(args.serial, args.out)
    if orig_toml is None:
        print("ERROR: could not read device borderlands.toml", file=sys.stderr)
        return 1

    try:
        push_toml(args.serial, patch_toml(orig_toml, args.set), args.out)

        print("== Cold booting to MAIN MENU ==", flush=True)
        adb(args.serial, "shell", "am", "force-stop", PKG)
        adb(args.serial, "logcat", "-c")
        adb(args.serial, "shell", "am", "start", "-n", f"{PKG}/.BorderlandsActivity")

        watch_dir = os.path.join(args.out, "title_watch")
        os.makedirs(watch_dir, exist_ok=True)
        rc = subprocess.run(
            [
                sys.executable, "-B",
                os.path.join(os.path.dirname(os.path.abspath(__file__)), "title_watch.py"),
                "--out", watch_dir,
                "--max-seconds", "90",
            ] + (["--serial", args.serial] if args.serial else []),
            check=False,
        ).returncode
        if rc != 0:
            print(f"ERROR: title_watch failed with rc={rc}", file=sys.stderr)
            return rc

        time.sleep(1.5)
        title_watch.screencap(args.serial).save(os.path.join(args.out, "menu_before.png"))

        # Single visual check: DPAD DOWN then DPAD UP.
        send_fn = send_touch_dpad if args.mode == "touch" else send_key_dpad
        print(f"== Visual DPAD check ({args.mode}) ==", flush=True)
        send_fn(args.serial, down=True)
        time.sleep(0.5)
        title_watch.screencap(args.serial).save(os.path.join(args.out, "menu_after_down.png"))
        send_fn(args.serial, down=False)
        time.sleep(0.5)
        title_watch.screencap(args.serial).save(os.path.join(args.out, "menu_after_up.png"))

        print(f"== Sampling {args.samples} DPAD {args.mode} inputs ({args.interval}s apart) ==", flush=True)
        t_start = time.monotonic()
        for i in range(args.samples):
            send_fn(args.serial, down=(i % 2 == 0))
            time.sleep(args.interval)
        time.sleep(1.5)
        elapsed = time.monotonic() - t_start
        print(f"== Sampling complete in {elapsed:.1f}s ==", flush=True)

        log_path = newest_log(args.serial)
        if log_path:
            local_log = os.path.join(args.out, os.path.basename(log_path))
            adb(args.serial, "pull", log_path, local_log)
            perf_lines = []
            with open(local_log, "r", errors="replace") as f:
                for line in f:
                    m = PERF_RE.search(line)
                    if m:
                        perf_lines.append((line[:25], parse_kv(m.group(1))))
            with open(os.path.join(args.out, "perf_baseline.txt"), "w") as f:
                for ts, kv in perf_lines:
                    f.write(f"{ts} {kv}\n")
            input_samples = [kv for _, kv in perf_lines if int(kv.get("input_events", "0")) > 0]
            print(f"== Collected {len(perf_lines)} perf-baseline intervals ({len(input_samples)} with input) ==", flush=True)
            for kv in input_samples[-12:]:
                print(
                    f"  frames={kv.get('frames')} presents={kv.get('presents')} "
                    f"ft_p50={kv.get('frame_p50_ms')}ms ft_p99={kv.get('frame_p99_ms')}ms "
                    f"in_ev={kv.get('input_events')} "
                    f"in2pres_p50={kv.get('input_to_present_p50_ms')}ms "
                    f"in2pres_p99={kv.get('input_to_present_p99_ms')}ms "
                    f"in2pres_max={kv.get('input_to_present_max_ms')}ms",
                    flush=True,
                )
        return 0
    finally:
        adb(args.serial, "shell", "am", "force-stop", PKG, check=False)
        push_toml(args.serial, orig_toml, args.out)
        print("== Restored borderlands.toml ==", flush=True)


if __name__ == "__main__":
    raise SystemExit(main())
