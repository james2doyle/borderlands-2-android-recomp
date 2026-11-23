#!/usr/bin/env python3
"""Convert [borderlands][touch] log lines into a deterministic adb keyevent script."""

import argparse
import re
import sys
from pathlib import Path

TOUCH_RE = re.compile(
    r"\[borderlands\]\[touch\]\s+t_ms=(\d+)\s+btn=([0-9A-Fa-f]+)"
    r"\s+lx=(-?\d+)\s+ly=(-?\d+)\s+rx=(-?\d+)\s+ry=(-?\d+)"
    r"\s+lt=(\d+)\s+rt=(\d+)"
)

# XInput button bits -> ReXGlue mnk_mode default Android keycodes.
BUTTON_KEYCODES = [
    (0x0010, "KEYCODE_ENTER"),   # START
    (0x0020, "KEYCODE_TAB"),     # BACK
    (0x0040, "KEYCODE_F"),       # L3 (SPRINT)
    (0x0080, "KEYCODE_K"),       # R3 (MELEE)
    (0x0100, "KEYCODE_1"),       # LB (SKILL)
    (0x0200, "KEYCODE_3"),       # RB (GRENADE)
    (0x1000, "KEYCODE_SPACE"),   # A (JUMP)
    (0x2000, "KEYCODE_DEL"),     # B (CROUCH)
    (0x4000, "KEYCODE_L"),       # X (USE)
    (0x8000, "KEYCODE_P"),       # Y (SWAP)
]

DPAD_BITS = [
    (0x0001, "KEYCODE_DPAD_UP"),
    (0x0002, "KEYCODE_DPAD_DOWN"),
    (0x0004, "KEYCODE_DPAD_LEFT"),
    (0x0008, "KEYCODE_DPAD_RIGHT"),
]


def active_keys(sample, stick_threshold=12000, trigger_threshold=128):
    keys = set()
    btn = sample["btn"]
    for bit, kc in BUTTON_KEYCODES:
        if btn & bit:
            keys.add(kc)
    for bit, kc in DPAD_BITS:
        if btn & bit:
            keys.add("SHIFT+" + kc)
    if sample["lt"] >= trigger_threshold:
        keys.add("KEYCODE_Q")
    if sample["rt"] >= trigger_threshold:
        keys.add("KEYCODE_E")
    if sample["ly"] >= stick_threshold:
        keys.add("KEYCODE_W")
    elif sample["ly"] <= -stick_threshold:
        keys.add("KEYCODE_S")
    if sample["lx"] <= -stick_threshold:
        keys.add("KEYCODE_A")
    elif sample["lx"] >= stick_threshold:
        keys.add("KEYCODE_D")
    if sample["ry"] >= stick_threshold:
        keys.add("KEYCODE_DPAD_UP")
    elif sample["ry"] <= -stick_threshold:
        keys.add("KEYCODE_DPAD_DOWN")
    if sample["rx"] <= -stick_threshold:
        keys.add("KEYCODE_DPAD_LEFT")
    elif sample["rx"] >= stick_threshold:
        keys.add("KEYCODE_DPAD_RIGHT")
    return keys


def parse_lines(lines):
    samples = []
    for line in lines:
        m = TOUCH_RE.search(line)
        if not m:
            continue
        samples.append({
            "t_ms": int(m.group(1)),
            "btn": int(m.group(2), 16),
            "lx": int(m.group(3)),
            "ly": int(m.group(4)),
            "rx": int(m.group(5)),
            "ry": int(m.group(6)),
            "lt": int(m.group(7)),
            "rt": int(m.group(8)),
        })
    return samples


def build_events(samples, stick_threshold=12000, trigger_threshold=128):
    if not samples:
        return []
    held_start = {}
    prev_keys = set()
    events = []
    last_t = samples[0]["t_ms"]
    for s in samples:
        t = s["t_ms"]
        cur_keys = active_keys(s, stick_threshold, trigger_threshold)
        for k in sorted(cur_keys - prev_keys):
            held_start[k] = t
        for k in sorted(prev_keys - cur_keys):
            start_t = held_start.pop(k, t)
            events.append((start_t, max(0, t - start_t), k))
        prev_keys = cur_keys
        last_t = t
    for k in sorted(prev_keys):
        start_t = held_start.pop(k, last_t)
        events.append((start_t, max(0, last_t - start_t), k))
    events.sort(key=lambda e: (e[0], e[2]))
    return events


def render_script(events, serial="30c1f958", min_hold_ms=150):
    out = [
        "#!/usr/bin/env bash",
        "set -euo pipefail",
        'SERIAL="$' + '{ANDROID_SERIAL:-' + serial + '}"',
        "",
    ]
    prev_t = 0
    for start_t, dur_ms, key in events:
        gap_ms = start_t - prev_t
        if gap_ms > 0:
            out.append(f"sleep {gap_ms / 1000.0:.3f}")
        if key.startswith("SHIFT+"):
            kc = key.split("+", 1)[1]
            hold = max(dur_ms, 80)
            out.append(
                f'adb -s "$SERIAL" shell input keycombination -t {hold} KEYCODE_SHIFT_LEFT {kc}'
            )
        elif dur_ms >= min_hold_ms:
            out.append(f'adb -s "$SERIAL" shell input keycombination -t {dur_ms} {key}')
        else:
            out.append(f'adb -s "$SERIAL" shell input keyevent {key}')
        prev_t = start_t
    return "\n".join(out) + "\n"


def selftest():
    sample_log = [
        "I NFSMW-rex: [borderlands][touch] t_ms=100 btn=0010 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0",
        "I NFSMW-rex: [borderlands][touch] t_ms=2600 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0",
        "I NFSMW-rex: [borderlands][touch] t_ms=3000 btn=1000 lx=0 ly=32767 rx=0 ry=0 lt=0 rt=255",
        "I NFSMW-rex: [borderlands][touch] t_ms=3100 btn=0000 lx=0 ly=32767 rx=0 ry=0 lt=0 rt=255",
        "I NFSMW-rex: [borderlands][touch] t_ms=5000 btn=0001 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0",
        "I NFSMW-rex: [borderlands][touch] t_ms=5200 btn=0000 lx=0 ly=0 rx=0 ry=0 lt=0 rt=0",
    ]
    samples = parse_lines(sample_log)
    assert len(samples) == 6, len(samples)
    events = build_events(samples)
    assert (100, 2500, "KEYCODE_ENTER") in events, events
    assert (3000, 100, "KEYCODE_SPACE") in events, events
    assert (3000, 2000, "KEYCODE_W") in events, events
    assert (3000, 2000, "KEYCODE_E") in events, events
    assert (5000, 200, "SHIFT+KEYCODE_DPAD_UP") in events, events
    script = render_script(events)
    assert "input keycombination -t 2500 KEYCODE_ENTER" in script, script
    assert "input keyevent KEYCODE_SPACE" in script, script
    assert "input keycombination -t 2000 KEYCODE_W" in script, script
    assert "input keycombination -t 2000 KEYCODE_E" in script, script
    assert "input keycombination -t 200 KEYCODE_SHIFT_LEFT KEYCODE_DPAD_UP" in script, script
    print("selftest: 10 checks passed")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--log", type=Path, help="Input log path (default: stdin)")
    p.add_argument("--serial", default="30c1f958", help="Default ADB serial")
    p.add_argument("--stick-threshold", type=int, default=12000)
    p.add_argument("--trigger-threshold", type=int, default=128)
    p.add_argument("--min-hold-ms", type=int, default=150)
    p.add_argument("--selftest", action="store_true")
    args = p.parse_args()
    if args.selftest:
        selftest()
        return
    text = args.log.read_text(errors="replace") if args.log else sys.stdin.read()
    samples = parse_lines(text.splitlines())
    if not samples:
        print("no [borderlands][touch] entries found", file=sys.stderr)
        sys.exit(1)
    events = build_events(samples, args.stick_threshold, args.trigger_threshold)
    sys.stdout.write(render_script(events, serial=args.serial, min_hold_ms=args.min_hold_ms))


if __name__ == "__main__":
    main()
