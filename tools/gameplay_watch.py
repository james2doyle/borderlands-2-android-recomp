#!/usr/bin/env python3
"""State-driven Borderlands 2 Android menu/gameplay-entry navigator.

Only sends input on a recognized source screen. Unknown screens and white
transitions are never clicked. A post_confirm milestone means the post-confirm
transition was observed while the app stayed alive; it is not a gameplay claim.
The optional gameplay-hud target additionally requires the engine's own
``[borderlands][state] hud_ready`` marker from engine_state_probe.cpp. With
``--hold-forward-seconds`` it can then hold the MOVE touch stick forward for a
bounded exercise window before the pass is recorded. ``--exercise-gameplay``
additionally drives sprint, jump, use, melee, fire, aim and skill actions during
that window, each logged as an ``exercise_action`` event.
"""

from __future__ import annotations

import argparse
import contextlib
from dataclasses import asdict, dataclass
import io
import json
import math
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
import traceback

from PIL import Image, ImageStat

import title_watch

ROOT = Path(__file__).resolve().parent.parent
TARGETS = ("main-menu", "class-select", "confirm-character", "post-confirm",
           "gameplay-hud")
TARGET_RANK = {"main-menu": 1, "class-select": 2,
               "confirm-character": 3, "post-confirm": 4,
               "gameplay-hud": 5}
STATE_RANK = {"main_menu": 1, "class_select": 2,
              "confirm_character": 3, "post_confirm": 4,
              "gameplay_hud": 5}
STATE_FILE = {
    "main_menu": "ng_before_a.png",
    "class_select": "ng_intro.png",
    "confirm_character": "confirm_char.png",
    "post_confirm": "post_confirm.png",
    "gameplay_hud": "gameplay_hud.png",
}
# engine_state_probe.cpp's transition-only marker; the full line carries
# hud/movie/pawn/player/hp fields that this navigator does not need to parse.
HUD_READY_RE = re.compile(r"\[borderlands\]\[state\]\s+hud_ready\b")

# TouchControlsView.java createControls() normalized layout on 3200x1440:
# MOVE (.18,.64) -> (576,922), AIM (.80,.78) -> (2560,1123), L3 (.33,.86),
# R3 (.65,.86), A (.80,.55), X (.71,.46), RT (.965,.20), LB (.14,.20).
# mnk_mode=true maps the buttons to keyevents, so the exercise never competes
# with the single MOVE touch pointer held by --hold-forward-seconds.
EXERCISE_HOLD_SECONDS = 45.0
INPUT_PROBE_SETTLE_SECONDS = 7.0
HUD_INPUT_PROBE_SETTLE_SECONDS = 3.5
EXERCISE_AIM_X, EXERCISE_AIM_Y = 2560, 1123
EXERCISE_AIM_DX, EXERCISE_AIM_MS = -160, 160
# (offset_seconds, action, keycode); keycodes follow mnk_input_driver.cpp
# (keybind_lstick_press=F, keybind_a=Space, keybind_x=L, keybind_rstick_press=K,
# keybind_right_trigger=E, keybind_left_shoulder=1).
EXERCISE_STEPS = (
    (5.0, "sprint", "KEYCODE_F"),       # L3 SPRINT
    (12.0, "jump", "KEYCODE_SPACE"),    # A JUMP
    (18.0, "interact", "KEYCODE_L"),    # X USE
    (24.0, "melee", "KEYCODE_K"),       # R3 MELEE
    (30.0, "fire", "KEYCODE_E"),        # RT FIRE
    (36.0, "aim_swipe", None),          # AIM touch stick nudge
    (40.0, "skill", "KEYCODE_1"),       # LB SKILL
)


@dataclass(frozen=True)
class ScreenFeatures:
    warm_center: float
    warm_outer: float
    cyan_center: float
    cyan_outer: float
    white_center: float
    mean_luma: float
    menu_yellow: float
    class_cyan: float
    confirm_yellow: float
    blue_red: float
    preview_red_bias: float = 0.0
    preview_luma_std: float = 0.0

    @property
    def continue_selected(self):
        return self.preview_red_bias > -5.0 or self.preview_luma_std > 31.0

    @property
    def new_game_selected(self):
        # CONTINUE's orange selection marker occupies more of this ROI than the
        # NEW GAME marker. Verify the post-DOWN frame before allowing A.
        return 0.015 < self.menu_yellow <= 0.055


@dataclass(frozen=True)
class Observation:
    state: str
    features: ScreenFeatures
    luma: list[float]


def fraction(im, box, predicate):
    w, h = im.size
    x0, y0, x1, y1 = box
    crop = im.crop((int(x0 * w), int(y0 * h), int(x1 * w), int(y1 * h)))
    crop = crop.resize((100, 40))
    px = crop.load()
    pixels = [px[x, y] for y in range(crop.height) for x in range(crop.width)]
    return sum(bool(predicate(*p)) for p in pixels) / max(1, len(pixels))


def yellow(r, g, b):
    return r > 140 and g > 105 and b < 150 and r > b + 35 and g > b + 25


def light_cyan(r, g, b):
    return b > 120 and g > 110 and r < 200 and b > r + 5 and g >= r - 5


def observe(im):
    (center, outer, white_center, _white_outer, cyan_center, cyan_outer,
     luma, mean_luma) = title_watch.features(im)
    small = im.resize((title_watch.SHOT_W, title_watch.SHOT_H))
    means = ImageStat.Stat(small).mean
    w, h = im.size
    preview = im.crop((int(0.35 * w), int(0.25 * h), int(0.75 * w), int(0.85 * h)))
    preview_means = ImageStat.Stat(preview).mean
    preview_luma_std = ImageStat.Stat(preview.convert("L")).stddev[0]
    features = ScreenFeatures(
        warm_center=center,
        warm_outer=outer,
        cyan_center=cyan_center,
        cyan_outer=cyan_outer,
        white_center=white_center,
        mean_luma=mean_luma,
        menu_yellow=fraction(im, (0.14, 0.09, 0.29, 0.20), yellow),
        class_cyan=fraction(im, (0.72, 0.055, 0.87, 0.15), light_cyan),
        confirm_yellow=fraction(im, (0.14, 0.29, 0.35, 0.38), yellow),
        blue_red=means[2] - means[0],
        preview_red_bias=preview_means[0] - preview_means[2],
        preview_luma_std=preview_luma_std,
    )
    return Observation(classify_features(features), features, luma)


def classify_features(f):
    if title_watch.is_title(f.warm_center, f.warm_outer,
                            f.cyan_center, f.cyan_outer):
        return "title"
    # The menu's yellow selection is unique to MAIN MENU; check it before the
    # noisier cyan ROI so a bright backdrop cannot promote it to CLASS SELECT.
    if f.menu_yellow > 0.015 and f.class_cyan >= 0.05 and f.confirm_yellow < 0.20:
        return "main_menu"
    # The CLASS SELECT title occupies this ROI on both class screens. A blue
    # intro can fill the same ROI, so reject frames with global blue dominance.
    class_title = (f.class_cyan >= 0.05 and f.blue_red < 45.0
                   and f.mean_luma < 75.0 and f.preview_luma_std < 60.0)
    if class_title:
        return "confirm_character" if f.confirm_yellow > 0.07 else "class_select"
    if f.mean_luma > 170.0 and f.white_center > 0.45:
        return "white_flash"
    return "unknown"


def screencap(serial):
    return title_watch.screencap(serial)


def read_hud_ready(path, offset):
    """Return (hud_ready lines, new offset) for complete lines appended to path."""
    try:
        with Path(path).open("rb") as stream:
            size = stream.seek(0, 2)
            if size < offset:
                offset = 0  # the stream was truncated or replaced between polls
            stream.seek(offset)
            data = stream.read()
    except OSError:
        return [], offset
    end = data.rfind(b"\n")
    if end < 0:
        # Keep the partial tail for the next poll instead of splitting a line.
        return [], offset
    complete = data[:end + 1]
    lines = complete.decode("utf-8", errors="replace").splitlines()
    return ([line for line in lines if HUD_READY_RE.search(line)],
            offset + len(complete))


def hold_a(args):
    cmd = title_watch.adb_cmd(
        args.serial, "shell", "input", "keyevent", "--longpress", "KEYCODE_SPACE",
    )
    try:
        subprocess.run(cmd, check=True,
                       timeout=max(15.0, args.a_hold_ms / 1000.0 + 10.0))
    except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired) as exc:
        raise title_watch.AdbError(f"A input delivery failed: {exc}") from exc


def press_dpad_down(args):
    # A 120 ms hold can be polled twice and advance CONTINUE to FIND GAMES.
    cmd = title_watch.adb_cmd(args.serial, "shell", "input", "keycombination",
                              "-t", "20", "KEYCODE_SHIFT_LEFT", "KEYCODE_DPAD_DOWN")
    try:
        subprocess.run(cmd, check=True, timeout=15.0)
    except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired) as exc:
        raise title_watch.AdbError(f"DPAD DOWN input delivery failed: {exc}")


def send_input_probe(args):
    """Send an unbound modifier so input-to-present can be sampled without moving the pose."""
    cmd = title_watch.adb_cmd(args.serial, "shell", "input", "keyevent", "KEYCODE_SHIFT_LEFT")
    try:
        subprocess.run(cmd, check=True, timeout=10.0)
    except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired) as exc:
        raise title_watch.AdbError(f"input probe delivery failed: {exc}")


def move_touch(serial, action, x, y):
    """Send one synthetic touch event to the on-screen MOVE stick."""
    cmd = title_watch.adb_cmd(
        serial, "shell", "input", "motionevent", action, str(x), str(y),
    )
    try:
        subprocess.run(cmd, check=True, timeout=10.0)
    except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired) as exc:
        raise title_watch.AdbError(
            f"MOVE {action} delivery failed: {exc}") from exc


def exercise_input(serial, action, keycode, aim_x=EXERCISE_AIM_X,
                   aim_y=EXERCISE_AIM_Y):
    """Deliver one exercise action; buttons use keyevents, never a touch pointer.

    The aim nudge is a single-pointer swipe and is only safe while the MOVE
    touch pointer is released (see Navigator.swipe_aim).
    """
    if action == "aim_swipe":
        parts = ("swipe", str(aim_x), str(aim_y),
                 str(aim_x + EXERCISE_AIM_DX), str(aim_y), str(EXERCISE_AIM_MS))
    else:
        parts = ("keyevent", keycode)
    cmd = title_watch.adb_cmd(serial, "shell", "input", *parts)
    try:
        subprocess.run(cmd, check=True, timeout=10.0)
    except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired) as exc:
        raise title_watch.AdbError(
            f"exercise {action} delivery failed: {exc}") from exc


class Navigator:
    def __init__(self, args):
        self.args = args
        self.out = args.out
        self.out.mkdir(parents=True, exist_ok=True)
        self.events_log = (Path(args.events_log) if args.events_log
                           else self.out / "events.log")
        self.events_offset = 0
        self.hud_ready_seen = False
        self.hold_forward_active = False
        self.hold_forward_started_at = None
        self.hold_forward_seconds = 0.0
        self.exercise_active = False
        self.exercise_started_at = None
        self.exercise_next = 0
        self.exercise_records = []
        self.started = time.monotonic()
        self.deadline = self.started + args.max_seconds
        self.pid = None
        self.milestones = []
        self.presses = []
        self.press_counts = {}
        self.menu_downs = 0
        self.new_game_armed = False
        self.menu_down_at = None
        self.new_game_seen = False
        self.menu_input_probed = False
        self.hud_input_probed = False
        self.last_press = 0.0
        self.confirm_pressed_at = None
        self.confirm_luma = None
        self.confirm_attempt_id = 0
        self.post_confirmed_at = None
        self.captured_times = set()
        self.observation_records = []
        self.title_runs = 0
        self.events = []
        self.last_shot = None
        self.status = "timeout"
        self.message = "target not reached"
        self.final_state = "unknown"

    def elapsed(self):
        return time.monotonic() - self.started

    def event(self, kind, **fields):
        row = {"t": round(self.elapsed(), 3), "event": kind, **fields}
        self.events.append(row)
        print(json.dumps(row, sort_keys=True), flush=True)

    def add_milestone(self, state):
        if state not in self.milestones:
            self.milestones.append(state)
            self.event("milestone", state=state)

    def alive(self, step):
        if not self.pid:
            return True
        current = title_watch.check_alive(
            self.args.serial, self.args.package, self.pid,
            str(self.out), step,
        )
        if current:
            return True
        self.status = "crashed"
        self.message = "app exited or restarted during " + step
        return False

    def capture(self, name):
        im = screencap(self.args.serial)
        path = self.out / name
        im.save(path)
        self.last_shot = str(path)
        return im

    def target_reached(self):
        return self.args.target.replace("-", "_") in self.milestones

    def completion_ready(self):
        """True when the target and (where claimed) its evidence are complete."""
        if not self.target_reached():
            return False
        if self.args.target in ("post-confirm", "gameplay-hud"):
            # Keep the navigator alive while the optional MOVE exercise runs so
            # the run actually holds forward for the requested duration.
            return (self.observations_done() and not self.hold_forward_active
                    and not self.exercise_active)
        return True

    def save_gameplay_hud_shot(self):
        """Save gameplay_hud.png from the latest capture (or a fresh screencap)."""
        destination = self.out / STATE_FILE["gameplay_hud"]
        source = Path(self.last_shot) if self.last_shot else None
        try:
            if source is not None and source.is_file() and source != destination:
                shutil.copyfile(source, destination)
            else:
                self.capture(STATE_FILE["gameplay_hud"])
        except (title_watch.AdbError, OSError) as exc:
            # Transport/storage faults must not discard the engine's HUD evidence.
            self.event("gameplay_hud_capture_failed", error=str(exc))
            return
        self.event("gameplay_hud_screenshot", source=str(source) if source else None,
                   path=str(destination))
        self.last_shot = str(destination)

    def poll_hud_ready(self):
        """Record gameplay_hud once the engine probe reports HUD readiness."""
        hits, self.events_offset = read_hud_ready(self.events_log, self.events_offset)
        if hits:
            if not self.hud_ready_seen:
                self.event("hud_ready", count=len(hits), sample=hits[-1].strip())
            self.hud_ready_seen = True
        if not self.hud_ready_seen or "gameplay_hud" in self.milestones:
            return False
        if (self.args.target != "gameplay-hud"
                and "post_confirm" not in self.milestones):
            # post-confirm runs keep the milestone optional, but a marker seen
            # before the intro is retained and recorded once the intro lands.
            return False
        self.add_milestone("gameplay_hud")
        self.save_gameplay_hud_shot()
        if not self.probe_input("gameplay_hud"):
            return False
        # Start the optional exercise only after the evidence screenshot exists,
        # so gameplay_hud.png still shows the untouched post-load frame.
        self.start_hold_forward()
        return True

    def press_forward_touch(self):
        """Grab the MOVE stick and push it forward; raises AdbError on failure."""
        move_touch(self.args.serial, "DOWN", self.args.move_x, self.args.move_y)
        move_touch(self.args.serial, "MOVE", self.args.move_x,
                   self.args.move_up_y)

    def start_hold_forward(self):
        """Press the MOVE stick forward once the gameplay HUD is confirmed."""
        if (self.hold_forward_active or self.hold_forward_started_at is not None
                or self.args.target != "gameplay-hud"):
            return False
        seconds = self.args.hold_forward_seconds
        if self.args.exercise_gameplay:
            # The exercise needs its whole window even when the caller did not
            # request a hold; an explicitly longer hold is preserved.
            seconds = max(seconds, EXERCISE_HOLD_SECONDS)
        if seconds <= 0 or self.args.dry_run:
            return False
        self.hold_forward_seconds = seconds
        self.hold_forward_active = True
        self.hold_forward_started_at = time.monotonic()
        try:
            self.press_forward_touch()
        except title_watch.AdbError as exc:
            # A partial DOWN must never leave the stick pressed.
            self.event("hold_forward_error", error=str(exc))
            self.stop_hold_forward()
            return False
        self.event("hold_forward_start", x=self.args.move_x,
                   rest_y=self.args.move_y, forward_y=self.args.move_up_y,
                   seconds=seconds)
        if self.args.exercise_gameplay:
            self.start_exercise()
        return True

    def poll_hold_forward(self):
        """Release the forward hold once its configured duration has elapsed."""
        if not self.hold_forward_active or self.hold_forward_started_at is None:
            return False
        if (time.monotonic() - self.hold_forward_started_at
                < self.hold_forward_seconds):
            return False
        return self.stop_hold_forward()

    def stop_hold_forward(self):
        """Release the MOVE stick; idempotent and safe on every exit path."""
        if not self.hold_forward_active:
            return False
        self.abort_exercise("hold_forward_stop")
        self.hold_forward_active = False
        try:
            move_touch(self.args.serial, "UP", self.args.move_x,
                       self.args.move_up_y)
        except title_watch.AdbError as exc:
            self.event("hold_forward_error", error=str(exc))
            return False
        self.event("hold_forward_stop", x=self.args.move_x,
                   y=self.args.move_up_y)
        return True

    def start_exercise(self):
        """Start the post-hud_ready gameplay exercise clock."""
        if (self.exercise_active or self.exercise_started_at is not None
                or not self.args.exercise_gameplay
                or self.args.target != "gameplay-hud"
                or self.args.dry_run):
            return False
        self.exercise_active = True
        self.exercise_started_at = time.monotonic()
        self.exercise_next = 0
        self.event("exercise_start", hold_seconds=self.hold_forward_seconds,
                   steps=[{"offset_seconds": offset, "action": action,
                           "keycode": keycode}
                          for offset, action, keycode in EXERCISE_STEPS])
        return True

    def abort_exercise(self, reason):
        """Stop pending exercise actions; idempotent and safe on exit paths."""
        if not self.exercise_active:
            return False
        self.exercise_active = False
        pending = ["{}@{:g}s".format(action, offset)
                   for offset, action, _ in EXERCISE_STEPS[self.exercise_next:]]
        self.event("exercise_abort", reason=reason,
                   completed=len(self.exercise_records), pending=pending)
        return True

    def finish_exercise(self):
        if not self.exercise_active:
            return False
        self.exercise_active = False
        self.event("exercise_complete", actions=len(self.exercise_records))
        return True

    def exercise_completed(self):
        return (self.args.exercise_gameplay
                and len(self.exercise_records) == len(EXERCISE_STEPS))

    def log_exercise_event(self, record):
        """Mirror the delivered action into the live events.log stream."""
        row = {"event": "exercise_action", **record}
        try:
            with self.events_log.open("a", encoding="utf-8") as stream:
                stream.write("[exercise] " + json.dumps(row, sort_keys=True) + "\n")
        except OSError as exc:
            self.event("exercise_log_error", error=str(exc))

    def swipe_aim(self):
        """Nudge AIM without stranding the held MOVE pointer.

        The input swipe command injects pointer 0, the same pointer
        TouchControlsView hands to the MOVE stick, so forward is released for
        the swipe and re-pressed at the same deflection afterwards. The hold
        deadline is not extended, so the total forward window stays bounded.
        """
        if not self.hold_forward_active:
            raise title_watch.AdbError("AIM swipe requires an active forward hold")
        move_touch(self.args.serial, "UP", self.args.move_x, self.args.move_up_y)
        self.hold_forward_active = False
        try:
            exercise_input(self.args.serial, "aim_swipe", None,
                           self.args.aim_x, self.args.aim_y)
        finally:
            self.hold_forward_active = True
            try:
                self.press_forward_touch()
            except title_watch.AdbError:
                # Never leave a DOWN pointer behind, and never let the exit
                # path send a second UP for an already-released touch.
                try:
                    move_touch(self.args.serial, "UP", self.args.move_x,
                               self.args.move_up_y)
                except title_watch.AdbError:
                    pass
                self.hold_forward_active = False
                raise
        self.event("exercise_forward_resume", x=self.args.move_x,
                   y=self.args.move_up_y)

    def poll_exercise(self):
        """Deliver at most one due exercise action per observation tick."""
        if not self.exercise_active or self.exercise_started_at is None:
            return False
        if self.exercise_next >= len(EXERCISE_STEPS):
            return self.finish_exercise()
        offset, action, keycode = EXERCISE_STEPS[self.exercise_next]
        elapsed = time.monotonic() - self.exercise_started_at
        if elapsed < offset:
            return False
        try:
            if action == "aim_swipe":
                self.swipe_aim()
            else:
                exercise_input(self.args.serial, action, keycode,
                               self.args.aim_x, self.args.aim_y)
        except title_watch.AdbError as exc:
            self.event("exercise_input_error", action=action, error=str(exc))
            self.abort_exercise("input_error")
            return False
        record = {"sequence": self.exercise_next + 1, "action": action,
                  "offset_seconds": offset,
                  "elapsed_seconds": round(elapsed, 3)}
        if keycode:
            record["keycode"] = keycode
        else:
            record["from_xy"] = [self.args.aim_x, self.args.aim_y]
            record["to_xy"] = [self.args.aim_x + EXERCISE_AIM_DX,
                               self.args.aim_y]
            record["forward_hold_released"] = True
        self.exercise_next += 1
        self.exercise_records.append(record)
        self.event("exercise_action", **record)
        self.log_exercise_event(record)
        if self.exercise_next >= len(EXERCISE_STEPS):
            self.finish_exercise()
        return True

    def finish(self, status, message):
        if status == "passed" and not self.args.dry_run:
            current_pid = title_watch.game_pid(self.args.serial, self.args.package)
            if not current_pid or current_pid != self.pid:
                status = "crashed"
                message = "app exited or restarted before the pass was recorded"
        if self.args.dry_run and status == "passed":
            status = "dry_run"
        self.status = status
        self.message = message
        return status == "passed"

    def run_title_watcher(self):
        self.title_runs += 1
        cmd = [
            sys.executable, "-B", str(ROOT / "tools" / "title_watch.py"),
            "--out", str(self.out / "title"),
            "--max-seconds", str(min(self.args.title_timeout,
                                     max(1, self.deadline - time.monotonic()))),
            "--package", self.args.package,
        ]
        if self.args.serial:
            cmd += ["--serial", self.args.serial]
        if self.args.dry_run:
            cmd += ["--dry-run"]
        self.event("title_watch_start")
        result = subprocess.run(cmd, check=False)
        self.event("title_watch_exit", returncode=result.returncode)
        return result.returncode

    def fail_title(self, returncode):
        if returncode == 2:
            self.finish("crashed", "app exited during title navigation")
        elif returncode == 3:
            self.finish("harness_error", "title watcher ADB/harness failure")
        else:
            self.finish("timeout", "title watcher did not produce a menu candidate")
        return self.write_result()

    def probe_input(self, pose):
        if not self.args.input_probe:
            return True
        if pose == "main_menu":
            if self.menu_input_probed:
                return True
            self.menu_input_probed = True
        elif pose == "gameplay_hud":
            if self.hud_input_probed:
                return True
            self.hud_input_probed = True
        else:
            raise ValueError(f"unsupported input probe pose: {pose}")
        if self.args.dry_run:
            self.event("would_probe_input", pose=pose)
            return True
        try:
            send_input_probe(self.args)
        except title_watch.AdbError as exc:
            self.event("input_error", error=str(exc))
            self.finish("harness_error", str(exc))
            return False
        self.event("probe_input", pose=pose)
        if pose == "main_menu":
            # Keep the diagnostic probe out of the following navigation input's
            # aggregate window so each fixed pose has its own latency sample.
            time.sleep(INPUT_PROBE_SETTLE_SECONDS)
        elif pose == "gameplay_hud":
            # Let the aggregate logger flush before the harness stops the app.
            time.sleep(HUD_INPUT_PROBE_SETTLE_SECONDS)
        return True

    def move_off_continue(self):
        if self.menu_downs >= 1 or self.new_game_armed:
            self.finish("stuck", "NEW GAME selection was already armed; refusing another menu step")
            return False
        self.menu_downs += 1
        self.last_press = time.monotonic()
        self.menu_down_at = self.last_press
        if self.args.dry_run:
            self.event("would_press", button="DPAD_DOWN", source_state="main_menu",
                       attempt=self.menu_downs)
            self.new_game_armed = True
            return True
        try:
            press_dpad_down(self.args)
        except title_watch.AdbError as exc:
            self.event("input_error", error=str(exc))
            self.finish("harness_error", str(exc))
            return False
        self.new_game_armed = True
        self.event("press", button="DPAD_DOWN", source_state="main_menu",
                   attempt=self.menu_downs)
        return True

    def can_press_a(self, state):
        return state != "main_menu" or self.new_game_seen

    def press_a(self, state):
        count = self.press_counts.get(state, 0)
        if count >= self.args.max_presses_per_state:
            self.finish("stuck", f"no transition after {count} A presses on {state}")
            return False
        self.press_counts[state] = count + 1
        self.last_press = time.monotonic()
        if self.args.dry_run:
            self.event("would_press", button="A", source_state=state,
                       attempt=count + 1, hold_ms=self.args.a_hold_ms)
            return True
        try:
            hold_a(self.args)
        except title_watch.AdbError as exc:
            self.event("input_error", error=str(exc))
            self.finish("harness_error", str(exc))
            return False
        self.event("press", button="A", source_state=state,
                   attempt=count + 1, hold_ms=self.args.a_hold_ms)
        self.presses.append({"source_state": state, "button": "A",
                             "t": round(self.elapsed(), 3)})
        if state == "confirm_character":
            # Each delivered confirm starts a new causal attempt. Observations
            # belong only to the positively identified transition that follows.
            self.confirm_attempt_id += 1
            self.confirm_pressed_at = time.monotonic()
            self.post_confirmed_at = None
            self.captured_times = set()
            self.observation_records = []
        return True

    def capture_observations(self):
        if self.post_confirmed_at is None or "post_confirm" not in self.milestones:
            return
        elapsed = time.monotonic() - self.post_confirmed_at
        for value in self.args.gp_times:
            if value not in self.captured_times and elapsed >= value:
                self.capture(f"gp_{value:g}s.png")
                self.captured_times.add(value)
                record = {
                    "scheduled_seconds": value,
                    "actual_seconds": round(elapsed, 3),
                    "confirm_attempt": self.confirm_attempt_id,
                    "pid": title_watch.game_pid(self.args.serial, self.args.package),
                }
                self.observation_records.append(record)
                self.event("observation", **record)

    def observations_done(self):
        return set(self.args.gp_times) == self.captured_times

    def run(self):
        try:
            return self._navigate()
        finally:
            # A pushed MOVE stick must never outlive the navigator, including
            # title-watcher failures and unexpected harness exceptions.
            self.abort_exercise("navigator_exit")
            self.stop_hold_forward()

    def _navigate(self):
        self.pid = title_watch.wait_for_pid(self.args.serial, self.args.package)
        if not self.pid:
            self.finish("timeout", "app did not appear during the startup grace period")
            return self.write_result()
        self.pid = title_watch.check_alive(
            self.args.serial, self.args.package, self.pid, str(self.out), "startup")
        if not self.pid:
            self.finish("crashed", "app exited during startup")
            return self.write_result()

        initial_im = screencap(self.args.serial)
        initial_path = self.out / "ng_before_start.png"
        if not initial_path.exists():
            initial_im.save(initial_path)
            self.last_shot = str(initial_path)
        initial = observe(initial_im)
        self.event("initial", state=initial.state, features=asdict(initial.features))
        if initial.state == "title":
            self.add_milestone("title")
        needs_title = initial.state in ("title", "unknown", "white_flash")
        if needs_title and not self.args.skip_title:
            title_status = self.run_title_watcher()
            if title_status != 0:
                return self.fail_title(title_status)
            if not self.alive("title watcher"):
                return self.write_result()

        stable_state = None
        stable_count = 0
        while time.monotonic() < self.deadline:
            if not self.alive("navigation"):
                break
            self.poll_hud_ready()
            if self.status == "harness_error":
                break
            im = screencap(self.args.serial)
            current = observe(im)
            self.final_state = current.state
            if current.state == stable_state:
                stable_count += 1
            else:
                stable_state = current.state
                stable_count = 1
            self.event("screen", state=current.state, stable=stable_count,
                       menu_yellow=round(current.features.menu_yellow, 4),
                       class_cyan=round(current.features.class_cyan, 4),
                       confirm_yellow=round(current.features.confirm_yellow, 4))

            if stable_count < self.args.confirm_frames:
                time.sleep(self.args.interval)
                continue

            if current.state == "title":
                if self.title_runs >= 2:
                    self.finish("stuck", "title card remains after bounded title attempts")
                    break
                if self.args.skip_title:
                    self.event("title_reappeared", runs=self.title_runs)
                title_status = self.run_title_watcher()
                if title_status != 0:
                    return self.fail_title(title_status)
                stable_state = None
                stable_count = 0
                continue

            if (current.state in STATE_RANK and current.state != "post_confirm"
                    and current.state not in self.milestones):
                self.add_milestone(current.state)
                path = self.out / STATE_FILE[current.state]
                im.save(path)
                self.last_shot = str(path)

            if self.completion_ready():
                self.finish("passed", "reached " + self.args.target)
                break

            if (self.args.target in ("post-confirm", "gameplay-hud")
                    and self.confirm_pressed_at is not None
                    and "post_confirm" not in self.milestones
                    and current.state == "unknown"
                    and current.features.blue_red > 45.0
                    and time.monotonic() - self.confirm_pressed_at >= 2.0
                    and self.confirm_luma is not None
                    and title_watch.changed_fraction(
                        self.confirm_luma, current.luma) > 0.15):
                self.add_milestone("post_confirm")
                self.post_confirmed_at = time.monotonic()
                self.event("post_confirm_signature", signature="blue_windshear_intro",
                           confirm_attempt=self.confirm_attempt_id)
                path = self.out / STATE_FILE["post_confirm"]
                im.save(path)
                self.last_shot = str(path)

            if current.state == "main_menu":
                first_menu_probe = self.args.input_probe and not self.menu_input_probed
                if not self.probe_input("main_menu"):
                    break
                if first_menu_probe:
                    # The settling delay deliberately spans a quiet menu window;
                    # recapture before sending the navigation chord.
                    stable_state = None
                    stable_count = 0
                    continue

            if (current.state == "main_menu" and current.features.continue_selected
                    and not self.new_game_armed):
                if not self.move_off_continue():
                    break
                stable_state = None
                stable_count = 0
                continue

            if current.state == "main_menu" and self.new_game_armed:
                if current.features.new_game_selected:
                    if not self.new_game_seen:
                        self.capture("ng_before_a.png")
                        self.new_game_seen = True
                        self.event("menu_selection", selected="NEW GAME",
                                   menu_yellow=round(current.features.menu_yellow, 4))
                elif time.monotonic() - self.menu_down_at >= self.args.retry_after:
                    self.finish("harness_error",
                                "NEW GAME highlight not observed after DPAD DOWN; refusing A")
                    break

            if current.state in ("main_menu", "class_select", "confirm_character"):
                state_rank = STATE_RANK[current.state]
                if (state_rank < TARGET_RANK[self.args.target]
                        and self.can_press_a(current.state)
                        and time.monotonic() - self.last_press >= self.args.retry_after):
                    if current.state == "confirm_character":
                        self.confirm_luma = current.luma
                    if not self.press_a(current.state):
                        break

            self.capture_observations()
            # Exercise before the hold check so a due action still lands on the
            # tick that ends the forward window.
            self.poll_exercise()
            self.poll_hold_forward()
            # A marker that arrived during the final observation must still be
            # recorded before a post-confirm pass is written.
            self.poll_hud_ready()
            if self.status == "harness_error":
                break
            if (self.args.target == "post-confirm"
                    and "post_confirm" in self.milestones
                    and self.observations_done()):
                self.finish("passed", "post-confirm transition observed; gameplay not claimed")
                break
            if (self.args.target == "gameplay-hud"
                    and "gameplay_hud" in self.milestones
                    and self.observations_done()
                    and not self.hold_forward_active):
                self.finish("passed", "gameplay HUD observed; observations complete")
                break
            time.sleep(self.args.interval)

        if self.status == "timeout":
            self.message = (f"target {self.args.target} not reached; "
                            f"last_state={self.final_state}, milestones={self.milestones}")
            try:
                self.capture("timeout.png")
            except Exception as exc:
                self.event("timeout_capture_failed", error=str(exc))
        return self.write_result()

    def write_result(self):
        # Release the MOVE stick before the evidence is serialized so the stop
        # event is recorded even when the observation loop ended early.
        self.stop_hold_forward()
        pid = None
        pid_error = None
        try:
            pid = title_watch.game_pid(self.args.serial, self.args.package)
        except title_watch.AdbError as exc:
            pid_error = str(exc)
        result = {
            "status": self.status,
            "target": self.args.target,
            "milestones": self.milestones,
            "pid": pid,
            "presses": self.presses,
            "observations": sorted(self.captured_times),
            "observation_records": self.observation_records,
            "last_state": self.final_state,
            "last_screenshot": self.last_shot,
            "details": {"message": self.message,
                        "gp_times": self.args.gp_times,
                        "post_confirm_signature": "blue_windshear_intro",
                        "events_log": str(self.events_log),
                        "hud_ready_seen": self.hud_ready_seen,
                        "hold_forward_seconds": self.args.hold_forward_seconds,
                        "hold_forward_effective_seconds": self.hold_forward_seconds,
                        "exercise_gameplay": self.args.exercise_gameplay,
                        "exercise_completed": self.exercise_completed(),
                        "exercise_actions": self.exercise_records,
                        "pid_error": pid_error},
            "events": self.events,
        }
        path = self.out / "gameplay_result.json"
        path.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n",
                        encoding="utf-8")
        (self.out / "events.jsonl").write_text(
            "".join(json.dumps(e, sort_keys=True) + "\n" for e in self.events),
            encoding="utf-8")
        print(json.dumps({k: result[k] for k in
                          ("status", "target", "milestones", "last_state", "details")},
                         sort_keys=True), flush=True)
        return 0 if self.status == "passed" else 1


def parse_gp_times(value):
    if not value.strip():
        return []
    try:
        result = [float(v) for v in value.replace(",", " ").split()]
    except ValueError as exc:
        raise argparse.ArgumentTypeError("GP times must be numbers") from exc
    if any(not math.isfinite(v) or v < 0 for v in result):
        raise argparse.ArgumentTypeError("GP times must be finite and nonnegative")
    return result


def build_parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out", type=Path, default=Path("/tmp/gameplay_watch"))
    p.add_argument("--target", choices=TARGETS, default="post-confirm")
    p.add_argument("--events-log", type=Path,
                   help="logcat event stream scanned for engine HUD readiness "
                        "(default: <out>/events.log)")
    p.add_argument("--serial")
    p.add_argument("--package", default=title_watch.PACKAGE)
    p.add_argument("--max-seconds", type=float, default=180.0)
    p.add_argument("--title-timeout", type=float, default=90.0)
    p.add_argument("--interval", type=float, default=1.0)
    p.add_argument("--retry-after", type=float, default=6.0)
    p.add_argument("--confirm-frames", type=int, default=2)
    p.add_argument("--max-presses-per-state", type=int, default=3)
    p.add_argument("--a-x", type=int, default=654)
    p.add_argument("--a-y", type=int, default=1239)
    p.add_argument("--a-hold-ms", type=int, default=110)
    p.add_argument("--hold-forward-seconds", type=float, default=0.0,
                   help="hold forward on the MOVE touch stick for N seconds "
                        "after hud_ready is observed")
    p.add_argument("--move-x", type=int, default=576,
                   help="MOVE touch-stick X for --hold-forward-seconds")
    p.add_argument("--move-y", type=int, default=922,
                   help="MOVE touch-stick rest Y (TouchControlsView .18,.64 "
                        "on 3200x1440)")
    p.add_argument("--move-up-y", type=int, default=740,
                   help="MOVE touch-stick forward Y for the hold")
    p.add_argument("--aim-x", type=int, default=EXERCISE_AIM_X,
                   help="AIM touch-stick X for the exercise swipe "
                        "(TouchControlsView .80,.78 on 3200x1440)")
    p.add_argument("--aim-y", type=int, default=EXERCISE_AIM_Y,
                   help="AIM touch-stick Y for the exercise swipe")
    p.add_argument("--exercise-gameplay", action="store_true",
                   help="after hud_ready, hold MOVE forward for at least "
                        f"{EXERCISE_HOLD_SECONDS:g} s and fire sprint/jump/use/"
                        "melee/fire/aim/skill actions (keyevents need "
                        "mnk_mode=true); default off")
    p.add_argument("--gp-times", type=parse_gp_times, default=[3.0, 8.0, 15.0],
                   help="space/comma-separated post-confirm observation times")
    p.add_argument("--skip-title", action="store_true",
                   help="never invoke title_watch; fail rather than clicking an unknown screen")
    p.add_argument("--dry-run", action="store_true", help="observe only; never send input")
    p.add_argument("--input-probe", action="store_true",
                   help="send one unbound Shift key at fixed menu and HUD poses for "
                        "input-to-present latency evidence")
    p.add_argument("--classify", type=Path, metavar="PNG",
                   help="classify one offline screenshot and exit")
    p.add_argument("--selftest", action="store_true")
    return p


def selftest():
    base = dict(warm_center=0.0, warm_outer=0.0, cyan_center=0.0,
                cyan_outer=0.0, white_center=0.0, mean_luma=50.0,
                menu_yellow=0.0, class_cyan=0.0, confirm_yellow=0.0,
                blue_red=17.0)
    cases = [
        ({"warm_center": 0.088}, "title"),
        ({"menu_yellow": 0.1022, "class_cyan": 0.0968}, "main_menu"),
        ({"menu_yellow": 0.1022, "class_cyan": 0.30}, "main_menu"),
        ({"menu_yellow": 0.2677, "class_cyan": 0.0, "confirm_yellow": 0.7185}, "unknown"),
        ({"class_cyan": 0.3157}, "class_select"),
        ({"class_cyan": 0.318, "confirm_yellow": 0.2238}, "confirm_character"),
        ({"class_cyan": 0.6773, "blue_red": 85.8}, "unknown"),
        ({"mean_luma": 200.0, "white_center": 0.8}, "white_flash"),
        ({}, "unknown"),
    ]
    for changes, expected in cases:
        values = dict(base)
        values.update(changes)
        actual = classify_features(ScreenFeatures(**values))
        if actual != expected:
            raise AssertionError(f"{changes}: expected {expected}, got {actual}")
    if parse_gp_times("3, 8 15") != [3.0, 8.0, 15.0]:
        raise AssertionError("GP time parsing")
    parser = build_parser()
    defaults = parser.parse_args([])
    if defaults.hold_forward_seconds != 0.0:
        raise AssertionError("hold-forward-seconds must default to 0.0")
    if (defaults.move_x, defaults.move_y, defaults.move_up_y) != (576, 922, 740):
        raise AssertionError("MOVE touch-stick defaults")
    forced = parser.parse_args(["--hold-forward-seconds", "2.5"])
    if forced.hold_forward_seconds != 2.5:
        raise AssertionError("hold-forward-seconds parsing")
    checks = len(cases) + 4
    if defaults.exercise_gameplay:
        raise AssertionError("--exercise-gameplay must default to False")
    checks += 1
    if (defaults.aim_x, defaults.aim_y) != (EXERCISE_AIM_X, EXERCISE_AIM_Y):
        raise AssertionError("AIM touch-stick defaults")
    checks += 1
    if parser.parse_args(["--exercise-gameplay"]).exercise_gameplay is not True:
        raise AssertionError("--exercise-gameplay parsing")
    checks += 1
    offsets = [offset for offset, _action, _keycode in EXERCISE_STEPS]
    if offsets != sorted(offsets) or len(set(offsets)) != len(offsets):
        raise AssertionError("exercise offsets must be strictly increasing")
    checks += 1
    if offsets[-1] >= EXERCISE_HOLD_SECONDS:
        raise AssertionError("exercise must finish inside the forward hold")
    checks += 1
    expected_keys = {"sprint": "KEYCODE_F", "jump": "KEYCODE_SPACE",
                     "interact": "KEYCODE_L", "melee": "KEYCODE_K",
                     "fire": "KEYCODE_E", "skill": "KEYCODE_1"}
    scheduled = {action: keycode for _offset, action, keycode in EXERCISE_STEPS}
    if scheduled != {**expected_keys, "aim_swipe": None}:
        raise AssertionError("exercise action keycodes")
    checks += 1
    checks += mock_exercise_selftest()
    print(f"selftest: {checks} checks passed")
    return 0


def mock_exercise_selftest():
    """Drive the exercise schedule offline through the fake ADB seams."""
    global move_touch, exercise_input
    checks = 0
    original_move, original_exercise = move_touch, exercise_input
    try:
        with tempfile.TemporaryDirectory(prefix="gameplay-selftest-") as tmp:
            out = Path(tmp)
            args = build_parser().parse_args([
                "--out", str(out), "--target", "gameplay-hud",
                "--gp-times", "3", "--exercise-gameplay"])
            nav = Navigator(args)
            (out / "events.log").write_text(
                "[borderlands][state] hud_ready hud=408B0600 movie=42000100 "
                "pawn=42000200 player=42000300 hp=100.0\n", encoding="utf-8")
            shot = out / "latest.png"
            shot.write_bytes(b"shot")
            nav.last_shot = str(shot)
            calls = []
            move_touch = lambda serial, action, x, y: calls.append(
                ("touch", action, x, y))
            exercise_input = lambda serial, action, keycode, aim_x, aim_y: (
                calls.append(("input", action, keycode, aim_x, aim_y)))
            with contextlib.redirect_stdout(io.StringIO()):
                if (not nav.poll_hud_ready()
                        or not nav.hud_ready_seen
                        or "gameplay_hud" not in nav.milestones):
                    raise AssertionError("mock exercise: hud_ready not recorded")
                if calls[:2] != [("touch", "DOWN", 576, 922),
                                 ("touch", "MOVE", 576, 740)]:
                    raise AssertionError("mock exercise: forward hold not started")
                if not (nav.hold_forward_active and nav.exercise_active):
                    raise AssertionError("mock exercise: exercise did not start")
                if nav.hold_forward_seconds != EXERCISE_HOLD_SECONDS:
                    raise AssertionError("mock exercise: hold is not the window")
                checks += 1
                nav.captured_times = set(nav.args.gp_times)
                if nav.completion_ready():
                    raise AssertionError("mock exercise: pass before the actions")
                checks += 1
                fired = []
                for offset, action, _keycode in EXERCISE_STEPS:
                    nav.exercise_started_at = time.monotonic() - offset
                    if not nav.poll_exercise():
                        raise AssertionError(
                            "mock exercise: {} not delivered".format(action))
                    fired.append(action)
                if fired != [step[1] for step in EXERCISE_STEPS]:
                    raise AssertionError("mock exercise: action order")
                if (nav.exercise_active or not nav.exercise_completed()
                        or nav.exercise_next != len(EXERCISE_STEPS)):
                    raise AssertionError("mock exercise: did not complete")
                checks += 1
                if [row["event"] for row in nav.events].count(
                        "exercise_action") != len(EXERCISE_STEPS):
                    raise AssertionError("mock exercise: exercise_action events")
                logged = (out / "events.log").read_text(encoding="utf-8")
                if logged.count("exercise_action") != len(EXERCISE_STEPS):
                    raise AssertionError("mock exercise: events.log mirror")
                checks += 1
                if nav.completion_ready():
                    raise AssertionError("mock exercise: pass before release")
                checks += 1
                nav.hold_forward_started_at -= EXERCISE_HOLD_SECONDS + 1.0
                if not nav.poll_hold_forward():
                    raise AssertionError("mock exercise: hold did not release")
                if calls[-1] != ("touch", "UP", 576, 740):
                    raise AssertionError("mock exercise: stick not released")
                if not nav.completion_ready():
                    raise AssertionError("mock exercise: pass not ready")
                checks += 1
    finally:
        move_touch = original_move
        exercise_input = original_exercise
    return checks


def main(argv=None):
    args = build_parser().parse_args(argv)
    if args.selftest:
        return selftest()
    if args.classify:
        current = observe(Image.open(args.classify).convert("RGB"))
        print(json.dumps({"state": current.state,
                          "features": asdict(current.features)}, indent=2))
        return 0
    timings = (args.max_seconds, args.title_timeout, args.interval,
               args.retry_after, args.a_hold_ms)
    if (not all(math.isfinite(float(value)) for value in timings)
            or any(value <= 0 for value in timings)):
        raise SystemExit("all timing values must be finite and positive")
    if args.confirm_frames < 1 or args.max_presses_per_state < 1:
        raise SystemExit("confirm-frames and max-presses-per-state must be positive")
    if args.aim_x <= 0 or args.aim_y <= 0:
        raise SystemExit("aim-x and aim-y must be positive")
    if (not math.isfinite(args.hold_forward_seconds)
            or args.hold_forward_seconds < 0):
        raise SystemExit("hold-forward-seconds must be finite and nonnegative")
    navigator = Navigator(args)
    try:
        return navigator.run()
    except Exception as exc:
        # A transport or capture failure must still leave a fresh machine-
        # readable failure instead of a stale/passed stage result.
        navigator.event("harness_error", error=str(exc))
        navigator.finish("harness_error", f"{type(exc).__name__}: {exc}")
        (navigator.out / "exception.txt").write_text(
            traceback.format_exc(), encoding="utf-8")
        return navigator.write_result()


if __name__ == "__main__":
    sys.exit(main())
