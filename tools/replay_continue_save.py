#!/usr/bin/env python3
"""Replay a recorded CONTINUE (load-save) session on the current Android save.

The NEW GAME harness (tools/test_gameplay_entry.sh) drives MAIN MENU -> CLASS
SELECT -> CONFIRM -> blue intro. Loading the existing save is a different path:
CONTINUE is already highlighted, the A press goes straight to the save load,
and the run ends in real gameplay. This tool replays a recorded touch timeline
for that path so a current save can be reloaded repeatably.

Recording (manual session, see docs/ANDROID_GAP_REPLAY_LOOP.md):

    bl_touch_input_log = true   # [borderlands][touch] snapshots per pad change
    ... play: tap START on the title card, A on CONTINUE, then move/aim ...
    python3 -B tools/run_log.py collect --snapshot <dir>/log_snapshot.json \
        --out <dir>/logs
    python3 -B tools/touch_log_to_adb.py --log <dir>/logs/<stem>.log \
        --out <dir>/replay.sh --tap-ms 20

Replay (this tool):

    python3 -B tools/replay_continue_save.py --log <dir>/logs/<stem>.log \
        --out <fresh-dir> [--serial <serial>]

What this tool guarantees, and what it does not:

  * The replay is anchored to the first logged pad state, which is the START
    tap on the title card. The app must already be on the title card when the
    timeline starts, so this tool cold-boots and waits for the verified title
    signature without sending any input.
  * Presses shorter than the converter's --tap-ms collapse into a 1 ms tap that
    the guest never samples (observed: a recorded 63 ms START press became a
    1 ms down/up and the title card ignored it). The timeline is therefore
    converted with a tap threshold below the shortest recorded press.
  * adb keyevents arrive through the legacy key path, not the touch overlay, so
    the replay's own [borderlands][touch] log only carries the first press. The
    pass criterion is the engine's [borderlands][state] hud_ready marker plus a
    live process, never the replay's touch log.
  * The game rewrites the save on every load, so the save hash changes between
    runs and is recorded for reference only.
  * Config: the device TOML is backed up, bl_touch_input_log is enabled for the
    run, and the original bytes are restored on every exit path.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

import title_watch
import touch_log_to_adb

ROOT = Path(__file__).resolve().parent.parent
PACKAGE = title_watch.PACKAGE
DEFAULT_TOML = f"/sdcard/Android/data/{PACKAGE}/files/home/borderlands.toml"
SAVE_PATH = ("/sdcard/Android/data/" + PACKAGE + "/files/home/borderlands/"
             "B13EBABEBABEBABE/5454087C/00000001/Save0001.sav/SaveGame.sav")

HUD_READY_RE = re.compile(r"\[borderlands\]\[state\]\s+hud_ready\b")
FPS_RE = re.compile(
    r"fps:\s*(?P<fps>[0-9.]+)\s*\((?P<frames>\d+) frames in "
    r"(?P<seconds>[0-9.]+) s,\s*(?P<average_ms>[0-9.]+) ms average, "
    r"worst (?P<worst_ms>[0-9.]+) ms, CPU do processador de comandos "
    r"(?P<cpu_ms>-?[0-9.]+) ms por quadro\)")
FATAL_RE = re.compile(
    r"FATAL|MISSING_FUNC|unregistered function|VK_ERROR_DEVICE_LOST|Unhandled guest")


class ReplayError(RuntimeError):
    pass


def adb(serial, *args, timeout=30, check=True, binary=False):
    kwargs = {"capture_output": True, "timeout": timeout}
    if not binary:
        kwargs.update(text=True, errors="replace")
    result = subprocess.run(title_watch.adb_cmd(serial, *args), check=False, **kwargs)
    if check and result.returncode != 0:
        stderr = result.stderr if binary else result.stderr
        raise ReplayError(f"adb {' '.join(args)} failed: {stderr}")
    return result


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    return sha256_bytes(path.read_bytes())


def read_toml(serial, toml) -> bytes:
    return adb(serial, "exec-out", "cat", toml, binary=True).stdout


def write_toml(serial, toml, data: bytes) -> None:
    remote_tmp = f"{toml}.replay-{os.getpid()}.tmp"
    local = Path(os.environ.get("TMPDIR", "/tmp")) / f"replay-continue-{os.getpid()}.toml"
    local.write_bytes(data)
    try:
        adb(serial, "push", str(local), remote_tmp)
        adb(serial, "shell", "mv", remote_tmp, toml)
    finally:
        local.unlink(missing_ok=True)
    if read_toml(serial, toml) != data:
        raise ReplayError("on-device TOML differs from the intended bytes")


def save_hash(serial) -> str | None:
    result = adb(serial, "exec-out", "cat", SAVE_PATH, binary=True, check=False)
    if result.returncode != 0 or not result.stdout:
        return None
    return sha256_bytes(result.stdout)


def parse_post_hud_fps(text: str) -> list[dict]:
    """FPS windows logged after the engine's hud_ready marker."""
    seen = False
    windows = []
    for line in text.splitlines():
        if HUD_READY_RE.search(line):
            seen = True
            continue
        if not seen:
            continue
        match = FPS_RE.search(line)
        if match:
            sample = {key: float(value) for key, value in match.groupdict().items()}
            if sample["frames"] > 0 and sample["seconds"] > 0:
                windows.append(sample)
    return windows


def summarize_windows(windows: list[dict]) -> dict:
    if not windows:
        return {"count": 0}
    frames = sum(w["frames"] for w in windows)
    seconds = sum(w["seconds"] for w in windows)
    return {
        "count": len(windows),
        "fps": frames / seconds if seconds else None,
        "mean_frame_ms": seconds * 1000.0 / frames if frames else None,
        "max_window_worst_ms": max(w["worst_ms"] for w in windows),
        "mean_command_cpu_ms": (sum(w["cpu_ms"] for w in windows) / len(windows)),
    }


def build_timeline(log_path: Path, out_dir: Path, serial: str | None, tap_ms: int):
    """Convert a recorded touch log into a faithful replay script."""
    samples = touch_log_to_adb.parse_lines(
        log_path.read_text(encoding="utf-8", errors="replace").splitlines())
    if not samples:
        raise ReplayError("no [borderlands][touch] entries found; record with "
                          "bl_touch_input_log = true")
    intervals = touch_log_to_adb.build_intervals(samples)
    if not intervals:
        raise ReplayError("recorded timeline contains no pad actions")
    shortest = min(interval.duration_ms for interval in intervals)
    if tap_ms >= shortest:
        raise ReplayError(
            f"--tap-ms {tap_ms} would collapse the shortest recorded press "
            f"({shortest} ms) into a 1 ms tap the guest never samples; "
            f"use --tap-ms below {shortest}")
    span_ms = max(interval.end_ms for interval in intervals)
    script = touch_log_to_adb.render_script(
        intervals, str(log_path), states=len(samples), serial=serial,
        tap_ms=tap_ms, span_ms=span_ms)
    path = out_dir / "replay.sh"
    path.write_text(script, encoding="utf-8")
    os.chmod(path, 0o755)
    return {
        "path": str(path),
        "states": len(samples),
        "actions": len(intervals),
        "span_ms": span_ms,
        "shortest_press_ms": shortest,
        "tap_ms": tap_ms,
    }


def wait_for_title(serial, out_dir: Path, pid: str, max_seconds: float,
                   interval: float) -> Path | None:
    """Observe only: never send input before the timeline starts."""
    deadline = time.monotonic() + max_seconds
    index = 0
    while time.monotonic() < deadline:
        try:
            image = title_watch.screencap(serial)
        except (title_watch.AdbError, OSError, subprocess.SubprocessError):
            return None
        path = out_dir / f"title_{index:02d}.png"
        image.save(path)
        index += 1
        features = title_watch.features(image)
        if title_watch.is_title(features[0], features[1], features[4], features[5]):
            return path
        if title_watch.check_alive(serial, PACKAGE, pid, str(out_dir), "title wait") is None:
            return None
        time.sleep(interval)
    return None


def run(args) -> int:
    out = Path(args.out)
    if out.exists() and any(out.iterdir()):
        raise ReplayError(f"output directory must be fresh/empty: {out}")
    out.mkdir(parents=True, exist_ok=True)
    shots = out / "shots"
    shots.mkdir()

    serial = args.serial
    adb(serial, "get-state")
    # Two config modes. Standalone: this tool owns the device TOML (backup, add
    # its recording key, restore). Embedded: the caller already wrote the
    # effective config (an A/B harness that must keep control and treatment
    # differing in exactly one key), so this tool only reads it and never writes
    # or restores it.
    embedded = args.effective_config is not None
    original = read_toml(serial, args.toml)
    original_sha = sha256_bytes(original)
    if not embedded:
        (out / "config.before.toml").write_bytes(original)
    result = {
        "schema_version": 1,
        "package": PACKAGE,
        "serial": serial,
        "toml": args.toml,
        "config_before_sha256": original_sha,
        "status": "harness_error",
        "message": "",
        "timeline": None,
        "pid": None,
        "hud_ready": False,
        "hud_ready_line": None,
        "save_before_sha256": save_hash(serial),
        "save_after_sha256": None,
        "post_hud_fps": {"count": 0},
        "fatal_markers": 0,
        "cleanup": {},
    }

    pid = None
    try:
        result["timeline"] = build_timeline(Path(args.log), out, serial, args.tap_ms)
        adb(serial, "shell", "am", "force-stop", PACKAGE)
        if title_watch.game_pid(serial, PACKAGE):
            raise ReplayError("app is still running after force-stop")
        if embedded:
            effective_bytes = Path(args.effective_config).read_bytes()
            if effective_bytes != original:
                raise ReplayError("embedded effective config is not the config on the "
                                  "device; the caller must push it before this run")
            result["config_effective_sha256"] = sha256_bytes(effective_bytes)
            result["config_mode"] = "embedded"
        else:
            import android_cvar
            effective = android_cvar.update(
                original.decode("utf-8"), ["bl_touch_input_log=true"])
            write_toml(serial, args.toml, effective.encode("utf-8"))
            result["config_effective_sha256"] = sha256_bytes(effective.encode("utf-8"))
            result["config_mode"] = "standalone"
        adb(serial, "logcat", "-c", check=False)

        adb(serial, "shell", "am", "start", "-W", "-n", f"{PACKAGE}/.BorderlandsActivity",
            timeout=60)
        pid = title_watch.wait_for_pid(serial, PACKAGE)
        if not pid:
            raise ReplayError("app did not start")
        result["pid"] = pid
        title_shot = wait_for_title(serial, shots, pid, args.title_timeout, args.interval)
        if title_shot is None:
            raise ReplayError("verified title card never appeared; the replay is "
                              "anchored to the START tap and cannot start elsewhere")
        result["title_shot"] = str(title_shot)
        result["touch_states_before_replay"] = len(touch_log_to_adb.parse_lines(
            adb(serial, "logcat", "-d", "-v", "threadtime", "-s", "NFSMW-rex:V", "*:S",
                check=False).stdout.splitlines()))

        started = time.monotonic()
        replay = subprocess.run(
            ["bash", result["timeline"]["path"]],
            env={**os.environ, "SERIAL": serial or ""},
            capture_output=True, text=True, timeout=max(60.0, result["timeline"]["span_ms"] / 1000.0 + 120.0))
        result["replay_returncode"] = replay.returncode
        result["replay_stderr_tail"] = replay.stderr.strip().splitlines()[-3:]

        # The load is not instantaneous: keep observing until hud_ready or the
        # settle budget expires, without sending any further input.
        deadline = time.monotonic() + args.settle_seconds
        logcat = ""
        hud_at = None
        while time.monotonic() < deadline:
            logcat = adb(serial, "logcat", "-d", "-v", "threadtime", check=False).stdout
            if hud_at is None and HUD_READY_RE.search(logcat):
                hud_at = time.monotonic()
                result["load_seconds"] = round(hud_at - started, 3)
                if args.post_hud_seconds <= 0:
                    break
                deadline = hud_at + args.post_hud_seconds
            if title_watch.check_alive(serial, PACKAGE, pid, str(out), "settle") is None:
                break
            time.sleep(2.0)
        if hud_at is None:
            result["load_seconds"] = round(time.monotonic() - started, 3)
        result["post_hud_observed_seconds"] = (
            round(time.monotonic() - hud_at, 3) if hud_at is not None else 0.0)

        end_shot = shots / "end_screen.png"
        try:
            title_watch.screencap(serial).save(end_shot)
            result["end_shot"] = str(end_shot)
        except (title_watch.AdbError, OSError, subprocess.SubprocessError) as exc:
            result["end_shot_error"] = str(exc)

        hud_lines = [line for line in logcat.splitlines() if HUD_READY_RE.search(line)]
        result["hud_ready"] = bool(hud_lines)
        result["hud_ready_line"] = hud_lines[-1].strip() if hud_lines else None
        result["post_hud_fps"] = summarize_windows(parse_post_hud_fps(logcat))
        result["fatal_markers"] = len(FATAL_RE.findall(logcat))
        alive = title_watch.game_pid(serial, PACKAGE) == pid
        result["app_alive"] = alive

        if not hud_lines:
            result["status"] = "timeout"
            result["message"] = "engine hud_ready marker never appeared after the replay"
        elif not alive:
            result["status"] = "crashed"
            result["message"] = "app exited or restarted before the pass was recorded"
        elif result["fatal_markers"]:
            result["status"] = "failed"
            result["message"] = "fatal markers present in the run logcat"
        else:
            result["status"] = "passed"
            result["message"] = "CONTINUE load reached the gameplay HUD via replay"
    except (ReplayError, title_watch.AdbError, OSError, subprocess.SubprocessError,
            ValueError, UnicodeError) as exc:
        result["status"] = "harness_error"
        result["message"] = f"{type(exc).__name__}: {exc}"
    finally:
        try:
            adb(serial, "shell", "am", "force-stop", PACKAGE, check=False)
            result["cleanup"]["app_stopped"] = not title_watch.game_pid(serial, PACKAGE)
        except (ReplayError, title_watch.AdbError, OSError) as exc:
            result["cleanup"]["app_stop_error"] = str(exc)
        if not embedded:
            try:
                write_toml(serial, args.toml, original)
                restored = read_toml(serial, args.toml)
                result["cleanup"]["config_restore_ok"] = restored == original
                result["config_restored_sha256"] = sha256_bytes(restored)
            except (ReplayError, OSError) as exc:
                result["cleanup"]["config_restore_error"] = str(exc)
        result["save_after_sha256"] = save_hash(serial)
        (out / "replay_result.json").write_text(
            json.dumps(result, indent=2, sort_keys=True) + "\n", encoding="utf-8")

    print(json.dumps({key: result[key] for key in (
        "status", "message", "pid", "hud_ready", "load_seconds", "post_hud_fps",
        "fatal_markers", "cleanup")}, sort_keys=True), flush=True)
    print(f"evidence: {out}", file=sys.stderr)
    return 0 if result["status"] == "passed" else 1


def selftest() -> int:
    checks = 0

    def check(condition, message):
        nonlocal checks
        if not condition:
            raise AssertionError(message)
        checks += 1

    log = "\n".join([
        "[borderlands][touch] t_ms=0 btn=0010 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0",
        "[borderlands][touch] t_ms=63 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0",
        "[borderlands][touch] t_ms=2586 btn=1000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0",
        "[borderlands][touch] t_ms=2671 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0",
        "[borderlands][touch] t_ms=34134 btn=0000 lx=0 ly=20000 rx=0 ry=0 lt=0 rt=0",
        "[borderlands][touch] t_ms=35516 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0",
    ])
    import tempfile
    with tempfile.TemporaryDirectory(prefix="replay-continue-selftest-") as tmp:
        out = Path(tmp)
        log_path = out / "session.log"
        log_path.write_text(log, encoding="utf-8")
        info = build_timeline(log_path, out, "SERIAL", 20)
        check(info["states"] == 6, info)
        check(info["actions"] == 3, info)
        check(info["shortest_press_ms"] == 63, info)
        script = Path(info["path"]).read_text(encoding="utf-8")
        check("keycombination -t 63 KEYCODE_ENTER KEYCODE_ENTER" in script, script)
        check("keycombination -t 85 KEYCODE_SPACE KEYCODE_SPACE" in script, script)
        check("keyevent KEYCODE_ENTER\n" not in script, "START collapsed into a tap")
        try:
            build_timeline(log_path, out / "bad", "SERIAL", 150)
        except ReplayError as exc:
            check("would collapse" in str(exc), str(exc))
        else:
            raise AssertionError("accepted a tap threshold that collapses the START press")
        (out / "bad").mkdir(exist_ok=True)
        empty = out / "empty.log"
        empty.write_text("no touch entries here\n", encoding="utf-8")
        try:
            build_timeline(empty, out, "SERIAL", 20)
        except ReplayError as exc:
            check("bl_touch_input_log" in str(exc), str(exc))
        else:
            raise AssertionError("accepted a log without touch entries")

    text = "\n".join([
        "12-06 16:38:04 I rex: fps: 22.1 (111 frames in 5.0 s, 45.3 ms average, worst 73.1 ms, CPU do processador de comandos 14.2 ms por quadro)",
        "12-06 16:38:11 I rex: [borderlands][state] hud_ready hud=43665D00 movie=42F09200 pawn=44C413B0 player=41EF9960 hp=115.4",
        "12-06 16:38:14 I rex: fps: 21.7 (109 frames in 5.0 s, 46.0 ms average, worst 73.5 ms, CPU do processador de comandos 14.2 ms por quadro)",
        "12-06 16:38:19 I rex: fps: 23.6 (119 frames in 5.0 s, 42.4 ms average, worst 58.6 ms, CPU do processador de comandos 12.8 ms por quadro)",
    ])
    windows = parse_post_hud_fps(text)
    check(len(windows) == 2, windows)
    summary = summarize_windows(windows)
    check(summary["count"] == 2, summary)
    check(abs(summary["fps"] - (109 + 119) / 10.0) < 1e-6, summary)
    check(abs(summary["max_window_worst_ms"] - 73.5) < 1e-9, summary)
    check(summarize_windows([]) == {"count": 0}, "empty summary")
    check(len(FATAL_RE.findall("MISSING_FUNC 0x82\nVK_ERROR_DEVICE_LOST\n")) == 2, "fatal regex")
    # Every field written to replay_result.json must be JSON-serializable; a Path
    # leaked here once and crashed the run after the device work was already done.
    json.dumps({"title_shot": str(Path("shots/title_00.png")),
                "end_shot": str(Path("shots/end_screen.png")),
                "post_hud_fps": summarize_windows(windows)})

    print(f"selftest: {checks} checks passed")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--log", type=Path, help="recorded session log with [borderlands][touch] entries")
    parser.add_argument("--out", type=Path, help="fresh output directory")
    parser.add_argument("--serial", default=os.environ.get("ADB_SERIAL"))
    parser.add_argument("--toml", default=DEFAULT_TOML)
    parser.add_argument("--tap-ms", type=int, default=20,
                        help="tap threshold for the converter; must stay below the "
                             "shortest recorded press (default: 20)")
    parser.add_argument("--title-timeout", type=float, default=120.0,
                        help="seconds to wait for the verified title card")
    parser.add_argument("--settle-seconds", type=float, default=90.0,
                        help="seconds to keep waiting for hud_ready after the replay")
    parser.add_argument("--post-hud-seconds", type=float, default=0.0,
                        help="seconds to keep observing after hud_ready; the A/B "
                             "verdict layer needs at least 15 s of post-HUD FPS "
                             "windows (1 warmup + 2 samples of 5 s)")
    parser.add_argument("--effective-config", type=Path,
                        help="config the caller already pushed to the device; this "
                             "tool then neither writes nor restores the device TOML")
    parser.add_argument("--interval", type=float, default=2.0,
                        help="title observation interval in seconds")
    parser.add_argument("--selftest", action="store_true")
    return parser


def main(argv=None) -> int:
    args = build_parser().parse_args(argv)
    if args.selftest:
        return selftest()
    if not args.log or not args.out:
        print("replay_continue_save: --log and --out are required", file=sys.stderr)
        return 2
    if (args.tap_ms < 1 or args.title_timeout <= 0 or args.settle_seconds <= 0
            or args.interval <= 0 or args.post_hud_seconds < 0):
        print("replay_continue_save: timings must be positive", file=sys.stderr)
        return 2
    try:
        return run(args)
    except ReplayError as exc:
        print(f"replay_continue_save: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
