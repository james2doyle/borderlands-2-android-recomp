#!/usr/bin/env python3
"""touch_log_to_adb.py - turn [borderlands][touch] state transitions into an adb replay.

With 'bl_touch_input_log = true' (borderlands.toml), SetTouchPad() in
android/app/src/main/cpp/touch_gamepad_jni.cpp logs every touch overlay pad
state change as one full snapshot:

  [borderlands][touch] t_ms=1250 btn=1000 lx=0 ly=20000 rx=0 ry=0 lt=0 rt=0

This tool parses those snapshots and writes a bash script that reproduces the
same Xbox 360 pad state on the device through 'adb shell input' and the
ReXGlue mnk_mode keybinds (tools/rexglue-sdk-android/src/input/mnk/
mnk_input_driver.cpp, 'pad' preset). The device must run with mnk_mode = true;
the touch overlay must stay unused while the replay runs because both paths
write the same pad.

Mapping (mnk_mode defaults):
  A 0x1000 -> KEYCODE_SPACE      B 0x2000 -> KEYCODE_DEL (backspace)
  X 0x4000 -> KEYCODE_L          Y 0x8000 -> KEYCODE_P
  START 0x0010 -> KEYCODE_ENTER  BACK 0x0020 -> KEYCODE_TAB
  L3 0x0040 -> KEYCODE_F         R3 0x0080 -> KEYCODE_K
  LB 0x0100 -> KEYCODE_1         RB 0x0200 -> KEYCODE_3
  D-pad 0x0001..0x0008 -> Shift+arrow (keybind_dpad_* = "Shift+Up", ...)
  LT >= 128 -> KEYCODE_Q         RT >= 128 -> KEYCODE_E
  LS |x| or |y| >= 12000 -> KEYCODE_A/D and KEYCODE_W/S
  RS |x| or |y| >= 12000 -> bare arrows (keybind_rstick_* = Up/Down/Left/Right)

'input keyevent' only sends a down/up pair, so a held stick or button becomes
'input keycombination -t <dur_ms>' (or '--longpress'); every command is
anchored to one wall clock so adb latency does not shift later events, and
held actions run in the background so overlapping input (LS forward while
tapping A) keeps its concurrency. keycombination needs two keycodes, so a
single held key is passed twice: the second down is a repeat, the first up
ends the hold.

Usage:
  adb logcat -d | python3 -B tools/touch_log_to_adb.py --out /tmp/replay.sh
  python3 -B tools/touch_log_to_adb.py --log logcat.txt > /tmp/replay.sh
  SERIAL=30c1f958 bash /tmp/replay.sh
  python3 -B tools/touch_log_to_adb.py --selftest
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

TOUCH_RE = re.compile(
    r"\[borderlands\]\[touch\]\s+t_ms=(?P<t_ms>\d+)\s+btn=(?P<btn>[0-9A-Fa-f]{1,4})"
    r"\s+lx=(?P<lx>-?\d+)\s+ly=(?P<ly>-?\d+)"
    r"\s+rx=(?P<rx>-?\d+)\s+ry=(?P<ry>-?\d+)"
    r"\s+lt=(?P<lt>\d+)\s+rt=(?P<rt>\d+)"
)

# XInput button bit -> (action label, keycodes). One entry per mnk_mode bind.
BUTTON_ACTIONS = (
    (0x0001, "dpad-up", ("KEYCODE_SHIFT_LEFT", "KEYCODE_DPAD_UP")),
    (0x0002, "dpad-down", ("KEYCODE_SHIFT_LEFT", "KEYCODE_DPAD_DOWN")),
    (0x0004, "dpad-left", ("KEYCODE_SHIFT_LEFT", "KEYCODE_DPAD_LEFT")),
    (0x0008, "dpad-right", ("KEYCODE_SHIFT_LEFT", "KEYCODE_DPAD_RIGHT")),
    (0x0010, "start", ("KEYCODE_ENTER",)),  # keybind_start = "X,Return"
    (0x0020, "back", ("KEYCODE_TAB",)),     # keybind_back = "Z,Tab"
    (0x0040, "l3", ("KEYCODE_F",)),         # keybind_lstick_press
    (0x0080, "r3", ("KEYCODE_K",)),         # keybind_rstick_press
    (0x0100, "lb", ("KEYCODE_1",)),         # keybind_left_shoulder
    (0x0200, "rb", ("KEYCODE_3",)),         # keybind_right_shoulder
    (0x1000, "a", ("KEYCODE_SPACE",)),      # keybind_a = "Semicolon,Space"
    (0x2000, "b", ("KEYCODE_DEL",)),        # keybind_b = "Quote,Backspace"
    (0x4000, "x", ("KEYCODE_L",)),          # keybind_x
    (0x8000, "y", ("KEYCODE_P",)),          # keybind_y
)

# Bits this tool cannot replay. 0x0400 is GUIDE, unbound in mnk_mode.
UNMAPPED_BITS = {0x0400: "guide"}


@dataclass(frozen=True)
class Sample:
    """One logged pad state."""

    t_ms: int
    btn: int
    lx: int
    ly: int
    rx: int
    ry: int
    lt: int
    rt: int


@dataclass(frozen=True)
class Interval:
    """One key held from start_ms to end_ms."""

    start_ms: int
    end_ms: int
    label: str
    keycodes: tuple[str, ...]

    @property
    def duration_ms(self):
        return self.end_ms - self.start_ms


def warn(message):
    print(f"touch_log_to_adb: {message}", file=sys.stderr)


def parse_lines(lines):
    """Return the touch snapshots in the given log lines, in log order."""
    samples = []
    for line in lines:
        match = TOUCH_RE.search(line)
        if not match:
            continue
        samples.append(
            Sample(
                t_ms=int(match["t_ms"]),
                btn=int(match["btn"], 16),
                lx=int(match["lx"]),
                ly=int(match["ly"]),
                rx=int(match["rx"]),
                ry=int(match["ry"]),
                lt=int(match["lt"]),
                rt=int(match["rt"]),
            )
        )
    return samples


def active_actions(sample, stick_threshold=12000, trigger_threshold=128):
    """Map one pad snapshot to {action label: keycodes}."""
    actions = {}
    for bit, label, keycodes in BUTTON_ACTIONS:
        if sample.btn & bit:
            actions[label] = keycodes
    if sample.lt >= trigger_threshold:
        actions["lt"] = ("KEYCODE_Q",)  # keybind_left_trigger = "Q,I"
    if sample.rt >= trigger_threshold:
        actions["rt"] = ("KEYCODE_E",)  # keybind_right_trigger = "E,O"
    if sample.ly >= stick_threshold:
        actions["ls-up"] = ("KEYCODE_W",)
    elif sample.ly <= -stick_threshold:
        actions["ls-down"] = ("KEYCODE_S",)
    if sample.lx <= -stick_threshold:
        actions["ls-left"] = ("KEYCODE_A",)
    elif sample.lx >= stick_threshold:
        actions["ls-right"] = ("KEYCODE_D",)
    if sample.ry >= stick_threshold:
        actions["rs-up"] = ("KEYCODE_DPAD_UP",)
    elif sample.ry <= -stick_threshold:
        actions["rs-down"] = ("KEYCODE_DPAD_DOWN",)
    if sample.rx <= -stick_threshold:
        actions["rs-left"] = ("KEYCODE_DPAD_LEFT",)
    elif sample.rx >= stick_threshold:
        actions["rs-right"] = ("KEYCODE_DPAD_RIGHT",)
    return actions


def build_intervals(samples, stick_threshold=12000, trigger_threshold=128, tail_ms=250):
    """Turn state snapshots into held-key intervals [start_ms, end_ms).

    A key is down from the sample that first shows it until the sample that
    drops it. Keys still down at the last sample end at last_t_ms + tail_ms,
    the log's own end marker being its last line.
    """
    if not samples:
        return []

    started = {}
    previous = {}
    intervals = []
    last_t = samples[0].t_ms
    for sample in samples:
        if sample.t_ms < last_t:
            warn(f"t_ms goes backwards ({sample.t_ms} after {last_t}); clamping, "
                 "the log may mix runs")
        t_ms = max(sample.t_ms, last_t)
        current = active_actions(sample, stick_threshold, trigger_threshold)
        for label in sorted(previous.keys() - current.keys()):
            intervals.append(
                Interval(started.pop(label, t_ms), t_ms, label, previous[label])
            )
        for label in sorted(current.keys() - previous.keys()):
            started[label] = t_ms
        previous = current
        last_t = t_ms

    end_ms = last_t + max(0, tail_ms)
    for label in sorted(started):
        intervals.append(Interval(started[label], end_ms, label, previous[label]))
    intervals.sort(key=lambda interval: (interval.start_ms, interval.end_ms, interval.label))
    return intervals


def render_command(interval, tap_ms=150, longpress=False):
    """Return (input arguments, blocks for the hold duration)."""
    duration = interval.duration_ms
    keycodes = interval.keycodes
    if len(keycodes) > 1:
        # A chord (D-pad is Shift+arrow) cannot be sent as a plain keyevent.
        return f"keycombination -t {max(duration, tap_ms)} {' '.join(keycodes)}", True
    key = keycodes[0]
    if duration < tap_ms:
        return f"keyevent {key}", False
    if longpress:
        return f"keyevent --longpress {key}", True
    return f"keycombination -t {duration} {key} {key}", True


def render_script(intervals, source, states=0, serial=None, tap_ms=150,
                  longpress=False, span_ms=0):
    """Render the replay as a bash script."""
    lines = [
        "#!/usr/bin/env bash",
        "# Deterministic touch replay for Borderlands 2 (Android arm64).",
        "#",
        f"# Generated by tools/touch_log_to_adb.py from: {source}",
        f"# {states} logged state(s), {len(intervals)} held action(s), span {span_ms} ms.",
        "#",
        "# Requires mnk_mode = true (borderlands.toml) for these keycodes to reach",
        "# guest XInput; leave the touch overlay unused, it writes the same pad.",
        "#",
        "# Every command is anchored to T0 with 'at', so a slow adb call never shifts",
        "# the events after it. Holds run in the background so overlapping input",
        "# keeps its concurrency. keycombination needs two keycodes, so a single",
        "# held key is repeated (the second down is a repeat, the first up ends it).",
        "# at() reads the clock with GNU date (+%s%N): run this on the Linux/WSL",
        "# Android harness host, not on a BSD/macOS date.",
    ]
    if longpress:
        lines += [
            "#",
            "# --longpress mode: single-key holds last the platform long-press",
            "# timeout (~500 ms), not the logged duration; chords still use",
            "# keycombination -t.",
        ]
    lines += ["set -euo pipefail"]
    if serial:
        lines.append(f'SERIAL="${{SERIAL:-{serial}}}"')
    else:
        lines.append(': "${SERIAL:?set SERIAL to the adb serial from adb devices}"')
    lines += [
        "",
        "T0=",
        "now_ms() { echo $(( $(date +%s%N) / 1000000 )); }",
        "",
        "# at <t_ms> <command...>: sleep until t_ms after T0, then run the command.",
        "at() {",
        "  local target=$1",
        "  shift",
        "  local delay=$(( target - ($(now_ms) - T0) ))",
        "  if (( delay > 0 )); then",
        '    sleep "$(awk -v ms="$delay" \'BEGIN { printf "%.3f", ms / 1000 }\')"',
        "  fi",
        '  "$@"',
        "}",
        "",
        "T0=$(now_ms)",
        "",
    ]

    background = False
    for interval in intervals:
        command, blocks = render_command(interval, tap_ms, longpress)
        kind = "hold" if blocks else "tap"
        lines.append(
            f"# t_ms={interval.start_ms} {interval.label} {kind} "
            f"{interval.duration_ms}ms"
        )
        line = f'at {interval.start_ms} adb -s "$SERIAL" shell input {command}'
        if blocks:
            line += " &"
            background = True
        lines.append(line)

    lines.append("")
    if background:
        lines.append("# Reap the background holds so a failed injection exits non-zero.")
    lines.append("wait")
    lines.append(f'echo "touch replay: {len(intervals)} action(s) over {span_ms} ms" >&2')
    return "\n".join(lines) + "\n"


def selftest():
    """Check parsing, conversion and timing on a synthetic log."""
    checks = 0

    def check(condition, message):
        nonlocal checks
        if not condition:
            raise AssertionError(message)
        checks += 1

    log = """
I rex     : [borderlands][touch] t_ms=0 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
I rex     : unrelated log line that must be ignored
I rex     : [borderlands][touch] t_ms=100 btn=1000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=200 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=400 btn=0010 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=2400 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=2500 btn=0000 lx=0 ly=20000 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=2900 btn=0000 lx=-15000 ly=20000 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=3700 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=3800 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=255 rt=0
I rex     : [borderlands][touch] t_ms=4000 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=255
I rex     : [borderlands][touch] t_ms=4300 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=4400 btn=0002 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=4600 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=4700 btn=0000 lx=0 ly=0 rx=0 ry=16000 lt=0 rt=0
I rex     : [borderlands][touch] t_ms=4900 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0
"""
    samples = parse_lines(log.splitlines())
    check(len(samples) == 15, f"parsed {len(samples)} samples, want 15")
    check(samples[1].btn == 0x1000 and samples[1].t_ms == 100, samples[1])
    check(samples[9].rt == 255 and samples[9].lt == 0, samples[9])

    check(active_actions(samples[1]) == {"a": ("KEYCODE_SPACE",)}, active_actions(samples[1]))
    ls_keys = set(active_actions(samples[6]))
    check(ls_keys == {"ls-up", "ls-left"}, ls_keys)

    intervals = build_intervals(samples)
    found = {(i.start_ms, i.duration_ms, i.label, i.keycodes) for i in intervals}
    check(len(intervals) == 8, intervals)
    check((100, 100, "a", ("KEYCODE_SPACE",)) in found, found)
    check((400, 2000, "start", ("KEYCODE_ENTER",)) in found, found)
    check((2500, 1200, "ls-up", ("KEYCODE_W",)) in found, found)
    check((2900, 800, "ls-left", ("KEYCODE_A",)) in found, found)
    check((3800, 200, "lt", ("KEYCODE_Q",)) in found, found)
    check((4000, 300, "rt", ("KEYCODE_E",)) in found, found)
    check((4400, 200, "dpad-down", ("KEYCODE_SHIFT_LEFT", "KEYCODE_DPAD_DOWN")) in found, found)
    check((4700, 200, "rs-up", ("KEYCODE_DPAD_UP",)) in found, found)

    span_ms = max(i.end_ms for i in intervals)
    script = render_script(intervals, "<selftest>", states=len(samples), span_ms=span_ms)

    # Buttons: a short press is a tap, a long one a held combination.
    check('at 100 adb -s "$SERIAL" shell input keyevent KEYCODE_SPACE' in script, script)
    check(
        'at 400 adb -s "$SERIAL" shell input keycombination -t 2000 '
        "KEYCODE_ENTER KEYCODE_ENTER &" in script,
        script,
    )
    # LS forward and left are held concurrently, from their own t_ms.
    check(
        'at 2500 adb -s "$SERIAL" shell input keycombination -t 1200 '
        "KEYCODE_W KEYCODE_W &" in script,
        script,
    )
    check(
        'at 2900 adb -s "$SERIAL" shell input keycombination -t 800 '
        "KEYCODE_A KEYCODE_A &" in script,
        script,
    )
    # Triggers.
    check(
        'at 3800 adb -s "$SERIAL" shell input keycombination -t 200 '
        "KEYCODE_Q KEYCODE_Q &" in script,
        script,
    )
    check(
        'at 4000 adb -s "$SERIAL" shell input keycombination -t 300 '
        "KEYCODE_E KEYCODE_E &" in script,
        script,
    )
    # D-pad is a Shift chord; the right stick is a bare arrow.
    check(
        'at 4400 adb -s "$SERIAL" shell input keycombination -t 200 '
        "KEYCODE_SHIFT_LEFT KEYCODE_DPAD_DOWN &" in script,
        script,
    )
    check(
        'at 4700 adb -s "$SERIAL" shell input keycombination -t 200 '
        "KEYCODE_DPAD_UP KEYCODE_DPAD_UP &" in script,
        script,
    )

    # Timing: the absolute t_ms of every command matches the log, so the
    # deltas (100, 300, 2100, 400, 900, 200, 400, 300 ms) are preserved.
    stamps = [int(m.group(1)) for m in re.finditer(r'^at (\d+) ', script, re.MULTILINE)]
    check(stamps == [100, 400, 2500, 2900, 3800, 4000, 4400, 4700], stamps)

    # A key still down at the last log line is released after --tail-ms.
    tail_intervals = build_intervals(samples[:6], tail_ms=250)
    held = [i for i in tail_intervals if i.label == "ls-up"]
    check(len(held) == 1 and held[0].end_ms == 2500 + 250, held)
    check(held[0].duration_ms == 250, held)

    # A short D-pad tap still gets a minimum hold so the pad samples it.
    short = [Interval(0, 20, "dpad-up", ("KEYCODE_SHIFT_LEFT", "KEYCODE_DPAD_UP"))]
    check(
        render_command(short[0])[0] == "keycombination -t 150 KEYCODE_SHIFT_LEFT KEYCODE_DPAD_UP",
        render_command(short[0]),
    )

    # --longpress is the fallback for single-key holds.
    longpress_script = render_script(intervals, "<selftest>", longpress=True)
    check(
        'at 400 adb -s "$SERIAL" shell input keyevent --longpress KEYCODE_ENTER &'
        in longpress_script,
        longpress_script,
    )

    # SERIAL handling and a syntactically valid script.
    check('SERIAL="${SERIAL:-30c1f958}"' in render_script(intervals, "<t>", serial="30c1f958"),
          "serial default missing")
    check(': "${SERIAL:?' in script, script)
    check(script.rstrip().splitlines()[-1].startswith("echo "), script)
    check("wait" in script.splitlines(), script)
    # The helper must run its command and its arguments, not $$ (selftest trap).
    check('  "$@"' in script, script)
    check("$$" not in script, script)
    bash = shutil.which("bash")
    if bash:
        result = subprocess.run([bash, "-n"], input=script, text=True,
                                capture_output=True, check=False)
        check(result.returncode == 0, f"bash -n: {result.stderr}")

    print(f"selftest: {checks} checks passed")


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Convert [borderlands][touch] log lines into an adb replay script.",
        epilog="Run with --selftest for the offline checks; see the module docstring "
               "for the keycode mapping.",
    )
    parser.add_argument("--log", type=Path, help="log file (default: stdin)")
    parser.add_argument("--out", type=Path, help="write the script here (default: stdout)")
    parser.add_argument("--serial", help="bake a default SERIAL into the script "
                                         "(default: SERIAL must be set)")
    parser.add_argument("--stick-threshold", type=int, default=12000,
                        help="abs stick value that counts as a direction (default: 12000)")
    parser.add_argument("--trigger-threshold", type=int, default=128,
                        help="trigger value that counts as pressed (default: 128)")
    parser.add_argument("--tap-ms", type=int, default=150,
                        help="shorter actions become a tap (default: 150 ms)")
    parser.add_argument("--tail-ms", type=int, default=250,
                        help="release keys still down at the end after this "
                             "(default: 250 ms)")
    parser.add_argument("--longpress", action="store_true",
                        help="use 'input keyevent --longpress' for single-key holds "
                             "(fixed ~500 ms; fallback for older adb)")
    parser.add_argument("--selftest", action="store_true", help="run offline checks")
    args = parser.parse_args(argv)

    if args.selftest:
        selftest()
        return 0

    try:
        text = args.log.read_text(errors="replace") if args.log else sys.stdin.read()
    except OSError as exc:
        warn(f"cannot read {args.log}: {exc}")
        return 1

    samples = parse_lines(text.splitlines())
    if not samples:
        warn("no [borderlands][touch] entries found "
             "(set bl_touch_input_log = true in borderlands.toml)")
        return 1

    unsupported = sorted(
        {bit for sample in samples for bit in UNMAPPED_BITS if sample.btn & bit}
    )
    if unsupported:
        names = ", ".join(f"0x{bit:04X} ({UNMAPPED_BITS[bit]})" for bit in unsupported)
        warn(f"ignoring unmapped button bit(s): {names}")

    intervals = build_intervals(samples, args.stick_threshold, args.trigger_threshold,
                                args.tail_ms)
    span_ms = max((interval.end_ms for interval in intervals), default=samples[-1].t_ms)
    source = str(args.log) if args.log else "<stdin>"
    script = render_script(intervals, source, states=len(samples), serial=args.serial,
                           tap_ms=args.tap_ms, longpress=args.longpress,
                           span_ms=span_ms)

    if args.out:
        args.out.write_text(script)
        os.chmod(args.out, 0o755)
        warn(f"wrote {args.out} ({len(samples)} states, {len(intervals)} actions, "
             f"{span_ms} ms)")
    else:
        sys.stdout.write(script)
    return 0


if __name__ == "__main__":
    sys.exit(main())
