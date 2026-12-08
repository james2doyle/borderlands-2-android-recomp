#!/usr/bin/env python3
"""Offline integration tests for the Android shell gameplay harness."""

import contextlib
from collections import Counter
import importlib.util
import io
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import time
import tomllib
from unittest import mock
import unittest


REPO_TOOLS = Path(__file__).resolve().parent
REPO_ROOT = REPO_TOOLS.parent
ORIGINAL_TOML = "bl_intro_frameskip = false\nbl_a29d08_full = false\n"

FAKE_ADB = r'''#!/usr/bin/env python3
import os
from pathlib import Path
import shutil
import sys

root = Path(os.environ["FAKE_DEVICE_ROOT"])
config = root / "borderlands.toml"
pid = root / "pid"
args = sys.argv[1:]
if args[:1] == ["-s"]:
    args = args[2:]

def out(text=""):
    sys.stdout.write(text)

if args == ["get-state"]:
    out("device\n")
    raise SystemExit(0)
if args[:2] == ["shell", "am"] and args[2:3] == ["force-stop"]:
    pid.write_text("")
    if os.environ.get("FAKE_MUTATE_ON_STOP") == "1" and os.environ.get("EXPECTED_CONFIG"):
        config.write_text("bl_intro_frameskip = true\nbl_a29d08_full = true\nbl_tampered = true\n")
    raise SystemExit(0)
if args[:2] == ["shell", "am"] and args[2:3] == ["start"]:
    pid.write_text("12345\n")
    raise SystemExit(0)
if args[:2] == ["shell", "date"] or (len(args) == 2 and args[0] == "shell" and args[1].startswith("date ")):
    out("11-22 15:00:00.000\n")
    raise SystemExit(0)
if args[:2] == ["shell", "pidof"]:
    out(pid.read_text() if pid.exists() else "")
    raise SystemExit(0)
if args and args[0] == "pull":
    if args[1].endswith("borderlands.toml"):
        shutil.copyfile(config, args[2])
    raise SystemExit(0)
if args and args[0] == "push":
    if os.environ.get("FAKE_FAIL_RESTORE") == "1" and args[1].endswith("config.before.toml"):
        raise SystemExit(1)
    shutil.copyfile(args[1], config)
    raise SystemExit(0)
if args and args[0] == "logcat":
    raise SystemExit(0)
raise SystemExit(0)
'''

FAKE_GAMEPLAY = r'''#!/usr/bin/env python3
import argparse
import json
import os
from pathlib import Path
import sys

p = argparse.ArgumentParser()
p.add_argument("--out", type=Path, required=True)
p.add_argument("--target", required=True)
args, _ = p.parse_known_args()
args.out.mkdir(parents=True, exist_ok=True)
(args.out / "fake_argv.json").write_text(json.dumps(sys.argv[1:]))
with (args.out / "fake_argv_history.jsonl").open("a") as stream:
    stream.write(json.dumps(sys.argv[1:]) + "\n")
mode = os.environ.get("FAKE_GAMEPLAY_MODE", "pass")
if args.target == "post-confirm" and mode == "stage2-no-result":
    raise SystemExit(1)
if args.target == "post-confirm":
    milestones = ["class_select", "confirm_character", "post_confirm"]
    observations = [3.0]
elif args.target == "gameplay-hud":
    milestones = ["class_select", "confirm_character", "post_confirm",
                  "gameplay_hud"]
    observations = [3.0]
else:
    milestones = ["main_menu", "class_select"]
    observations = []
result = {
    "status": "passed",
    "target": args.target,
    "milestones": milestones,
    "pid": "12345",
    "presses": [],
    "observations": observations,
    "details": {"message": "fake", "gp_times": observations},
}
(args.out / "gameplay_result.json").write_text(json.dumps(result))
(args.out / "events.jsonl").write_text("{}\n")
for name in ("ng_before_start.png", "ng_before_a.png", "ng_intro.png",
             "confirm_char.png", "post_confirm.png", "gp_3s.png"):
    (args.out / name).write_bytes(b"fake-" + name.encode())
'''

FAKE_RUN_LOG = r'''#!/usr/bin/env python3
import json
from pathlib import Path
import sys

args = sys.argv[1:]
if args and args[0] == "snapshot":
    out = Path(args[args.index("--out") + 1])
    out.mkdir(parents=True, exist_ok=True)
    (out / "log_snapshot.json").write_text(json.dumps({"schema_version": 1}))
elif args and args[0] == "collect":
    out = Path(args[args.index("--out") + 1])
    out.mkdir(parents=True, exist_ok=True)
    (out / "borderlands_fake.log").write_text("clean\n")
    (out / "manifest.json").write_text(json.dumps({
        "status": "complete", "errors": [],
        "stems": [{"output": "borderlands_fake.log"}],
    }))
else:
    raise SystemExit(2)
'''


class AndroidInputInstrumentationTests(unittest.TestCase):
    def test_key_down_timestamps_cross_the_jni_boundary(self):
        activity = (REPO_ROOT / "android/app/src/main/java/com/borderlands/recomp/"
                    "BorderlandsActivity.java").read_text(encoding="utf-8")
        jni = (REPO_ROOT / "android/app/src/main/cpp/touch_gamepad_jni.cpp").read_text(
            encoding="utf-8")
        self.assertIn("event.getAction() == KeyEvent.ACTION_DOWN", activity)
        self.assertIn("event.getRepeatCount() == 0", activity)
        self.assertIn("rex_sdl_note_input_event();", activity)
        self.assertIn(
            "Java_com_borderlands_recomp_BorderlandsActivity_rex_1sdl_1note_1input_1event",
            jni,
        )
        self.assertIn("rex::core::GetPerformanceBaseline().NoteInput();", jni)


class HarnessIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="android-harness-test-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.tools = self.root / "tools"
        self.tools.mkdir()
        for name in ("start_new_game.sh", "test_gameplay_entry.sh", "android_cvar.py"):
            shutil.copyfile(REPO_TOOLS / name, self.tools / name)
        self.device = self.root / "device"
        self.device.mkdir()
        (self.device / "borderlands.toml").write_text(ORIGINAL_TOML)
        (self.device / "pid").write_text("")
        self.bin = self.root / "bin"
        self.bin.mkdir()
        self.write_executable(self.bin / "adb", FAKE_ADB)
        self.write_executable(self.tools / "gameplay_watch.py", FAKE_GAMEPLAY)
        self.write_executable(self.tools / "run_log.py", FAKE_RUN_LOG)

    @staticmethod
    def write_executable(path, content):
        path.write_text(content)
        path.chmod(path.stat().st_mode | stat.S_IXUSR)

    def run_harness(self, name="run", extra_env=None, precreate=False):
        out = self.root / name
        if precreate:
            out.mkdir()
            (out / "config.before.toml").write_text("stale = true\n")
        env = os.environ.copy()
        env.update({
            "PATH": str(self.bin) + os.pathsep + env["PATH"],
            "FAKE_DEVICE_ROOT": str(self.device),
            "VERIFY_RUN": "0",
            "GP_TIMES": "3",
        })
        if extra_env:
            env.update(extra_env)
        result = subprocess.run(
            ["bash", str(self.tools / "test_gameplay_entry.sh"), str(out)],
            env=env, text=True, capture_output=True, check=False, timeout=20)
        return result, out

    def read_result(self, out):
        return json.loads((out / "run_result.json").read_text())

    def test_success_restores_original_and_emits_pass(self):
        completed, out = self.run_harness()
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        result = self.read_result(out)
        self.assertEqual(result["status"], "passed")
        self.assertEqual(result["milestones"], [
            "main_menu", "class_select", "confirm_character", "post_confirm"])
        self.assertTrue(result["config_restore_ok"])
        self.assertTrue(result["app_stopped"])
        self.assertTrue(result["log_collection_ok"])
        self.assertEqual((self.device / "borderlands.toml").read_text(), ORIGINAL_TOML)

    def test_missing_stage_two_result_cannot_reuse_stage_one_pass(self):
        completed, out = self.run_harness(
            extra_env={"FAKE_GAMEPLAY_MODE": "stage2-no-result"})
        self.assertNotEqual(completed.returncode, 0, completed.stdout)
        self.assertEqual(self.read_result(out)["status"], "harness_error")

    def test_restore_failure_is_nonzero_even_without_verifier(self):
        completed, out = self.run_harness(extra_env={"FAKE_FAIL_RESTORE": "1"})
        self.assertNotEqual(completed.returncode, 0, completed.stdout)
        result = self.read_result(out)
        self.assertEqual(result["status"], "harness_error")
        self.assertFalse(result["config_restore_ok"])
        self.assertFalse(result["details"]["cleaned_up"])

    def test_launch_config_mutation_fails_closed(self):
        completed, out = self.run_harness(extra_env={"FAKE_MUTATE_ON_STOP": "1"})
        self.assertNotEqual(completed.returncode, 0, completed.stdout)
        self.assertEqual(self.read_result(out)["status"], "harness_error")

    def test_nonempty_output_is_rejected_before_adb(self):
        completed, out = self.run_harness(precreate=True)
        self.assertEqual(completed.returncode, 64, completed.stdout + completed.stderr)
        self.assertEqual((out / "config.before.toml").read_text(), "stale = true\n")
        self.assertFalse((out / "run_result.json").exists())


    def test_verifier_records_engine_hud_ready(self):
        import run_log_verify
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / "borderlands_1.log"
            log.write_text("[borderlands][state] hud_ready hud=408B0600 movie=42000100 pawn=42000200 player=42000300 hp=100.0\n")
            scan = run_log_verify.scan_logs([log])
            self.assertEqual(len(scan["engine_hud_ready_hits"]), 1)

    def test_gameplay_hud_target_flows_through_stage_two(self):
        completed, out = self.run_harness(
            name="hud", extra_env={"TARGET": "gameplay-hud"})
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        result = self.read_result(out)
        self.assertEqual(result["status"], "passed")
        self.assertIn("gameplay_hud", result["milestones"])
        self.assertEqual(result["required_milestones"], [
            "main_menu", "class_select", "confirm_character", "post_confirm",
            "gameplay_hud"])
        final = json.loads((out / "final_result.json").read_text())
        self.assertEqual(final["target"], "gameplay-hud")
        self.assertIn("hud_ready", result["details"]["target"])

    def test_hold_forward_seconds_is_forwarded_when_nonzero(self):
        completed, out = self.run_harness(
            name="hold", extra_env={"TARGET": "gameplay-hud",
                                    "HOLD_FORWARD_SECONDS": "2.5"})
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        argv = json.loads((out / "fake_argv.json").read_text())
        index = argv.index("--hold-forward-seconds")
        self.assertEqual(argv[index + 1], "2.5")

    def test_phase0_probe_and_interval_are_forwarded(self):
        completed, out = self.run_harness(
            name="phase0", extra_env={
                "TARGET": "gameplay-hud",
                "PHASE0_INPUT_PROBE": "1",
                "PHASE0_BASELINE_INTERVAL_S": "1",
                "BL_TEST_CVAR": "perf_baseline",
                "BL_TEST_VALUE": "true",
            })
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        argv = json.loads((out / "fake_argv.json").read_text())
        self.assertIn("--input-probe", argv)
        history = [json.loads(line) for line in
                   (out / "fake_argv_history.jsonl").read_text().splitlines()]
        self.assertGreaterEqual(len(history), 2)
        self.assertTrue(all("--input-probe" in stage for stage in history))
        config = (out / "config.effective.toml").read_text()
        self.assertIn("perf_baseline = true", config)
        self.assertIn("perf_baseline_interval_s = 1", config)

    def test_phase0_interval_rejects_out_of_range_values(self):
        completed, out = self.run_harness(
            name="phase0-bad-interval", extra_env={"PHASE0_BASELINE_INTERVAL_S": "61"})
        self.assertEqual(completed.returncode, 2, completed.stdout + completed.stderr)
        self.assertFalse((out / "run_result.json").exists())

    def test_hold_forward_flag_is_omitted_for_zero_or_unset(self):
        cases = (("no-hold", None), ("zero-hold", "0"), ("float-zero", "0.0"))
        for name, value in cases:
            with self.subTest(name=name):
                extra_env = None if value is None else {"HOLD_FORWARD_SECONDS": value}
                completed, out = self.run_harness(name=name, extra_env=extra_env)
                self.assertEqual(completed.returncode, 0,
                                 completed.stdout + completed.stderr)
                argv = json.loads((out / "fake_argv.json").read_text())
                self.assertNotIn("--hold-forward-seconds", argv)

    def test_exercise_gameplay_forwards_flag_when_enabled(self):
        for name, value in (("exercise-1", "1"), ("exercise-true", "true"),
                            ("exercise-TRUE", "TRUE")):
            with self.subTest(name=name):
                completed, out = self.run_harness(
                    name=name, extra_env={"TARGET": "gameplay-hud",
                                          "EXERCISE_GAMEPLAY": value})
                self.assertEqual(completed.returncode, 0,
                                 completed.stdout + completed.stderr)
                argv = json.loads((out / "fake_argv.json").read_text())
                self.assertIn("--exercise-gameplay", argv)

    def test_exercise_gameplay_flag_is_omitted_by_default(self):
        cases = (("no-exercise", None), ("exercise-zero", "0"),
                 ("exercise-false", "false"))
        for name, value in cases:
            with self.subTest(name=name):
                extra_env = {"TARGET": "gameplay-hud"}
                if value is not None:
                    extra_env["EXERCISE_GAMEPLAY"] = value
                completed, out = self.run_harness(
                    name=name, extra_env=extra_env)
                self.assertEqual(completed.returncode, 0,
                                 completed.stdout + completed.stderr)
                argv = json.loads((out / "fake_argv.json").read_text())
                self.assertNotIn("--exercise-gameplay", argv)

    def test_invalid_target_is_rejected_before_navigation(self):
        completed, out = self.run_harness(
            name="bad-target", extra_env={"TARGET": "hud"})
        self.assertEqual(completed.returncode, 2, completed.stdout + completed.stderr)
        self.assertFalse((out / "run_result.json").exists())


class GameplayHudDetectionTests(unittest.TestCase):
    HUD_LINE = ("[borderlands][state] hud_ready hud=408B0600 movie=42000100 "
                "pawn=42000200 player=42000300 hp=100.0\n")

    def setUp(self):
        import gameplay_watch
        self.gw = gameplay_watch
        self.temp = tempfile.TemporaryDirectory(prefix="gameplay-hud-test-")
        self.addCleanup(self.temp.cleanup)
        self.out = Path(self.temp.name)

    def navigator(self, target, extra=()):
        args = self.gw.build_parser().parse_args([
            "--out", str(self.out), "--target", target, "--gp-times", "3",
            *extra])
        return self.gw.Navigator(args)

    def patch_move_touch(self, calls):
        original = self.gw.move_touch
        self.addCleanup(setattr, self.gw, "move_touch", original)
        self.gw.move_touch = lambda serial, action, x, y: calls.append((action, x, y))

    def patch_exercise_input(self, calls):
        original = self.gw.exercise_input
        self.addCleanup(setattr, self.gw, "exercise_input", original)
        self.gw.exercise_input = lambda serial, action, keycode, aim_x, aim_y: (
            calls.append((action, keycode, aim_x, aim_y)))

    def latest_shot(self):
        path = self.out / "latest.png"
        path.write_bytes(b"shot")
        return path

    def test_main_menu_is_not_misclassified_as_class_select(self):
        features = self.gw.ScreenFeatures(
            warm_center=0.0, warm_outer=0.0, cyan_center=0.0, cyan_outer=0.0,
            white_center=0.0, mean_luma=66.0, menu_yellow=0.024,
            class_cyan=0.4575, confirm_yellow=0.0, blue_red=21.0,
            preview_red_bias=5.0, preview_luma_std=34.0)
        self.assertEqual(self.gw.classify_features(features), "main_menu")
        self.assertTrue(features.continue_selected)

    def test_new_game_menu_has_no_continue_preview(self):
        features = self.gw.ScreenFeatures(
            warm_center=0.0, warm_outer=0.0, cyan_center=0.0, cyan_outer=0.0,
            white_center=0.0, mean_luma=68.0, menu_yellow=0.0355,
            class_cyan=0.487, confirm_yellow=0.0, blue_red=26.0,
            preview_red_bias=-22.0, preview_luma_std=28.0)
        self.assertEqual(self.gw.classify_features(features), "main_menu")
        self.assertFalse(features.continue_selected)

    def test_new_game_selection_uses_menu_highlight(self):
        base = dict(
            warm_center=0.0, warm_outer=0.0, cyan_center=0.0, cyan_outer=0.0,
            white_center=0.0, mean_luma=50.0, class_cyan=0.2,
            confirm_yellow=0.0, blue_red=20.0)
        continue_menu = self.gw.ScreenFeatures(**base, menu_yellow=0.089)
        new_game_menu = self.gw.ScreenFeatures(**base, menu_yellow=0.0393)
        self.assertFalse(continue_menu.new_game_selected)
        self.assertTrue(new_game_menu.new_game_selected)

    def test_main_menu_a_requires_verified_new_game_selection(self):
        nav = self.navigator("class-select", extra=("--dry-run",))
        self.assertFalse(nav.can_press_a("main_menu"))
        nav.new_game_seen = True
        self.assertTrue(nav.can_press_a("main_menu"))
        self.assertTrue(nav.can_press_a("class_select"))

    def test_input_probe_is_once_per_fixed_pose_and_dry_run_safe(self):
        nav = self.navigator("gameplay-hud", extra=("--dry-run", "--input-probe"))
        calls = []
        original = self.gw.send_input_probe
        self.addCleanup(setattr, self.gw, "send_input_probe", original)
        self.gw.send_input_probe = lambda args: calls.append(args)
        nav.probe_input("main_menu")
        nav.probe_input("main_menu")
        nav.probe_input("gameplay_hud")
        nav.probe_input("gameplay_hud")
        self.assertEqual(calls, [])
        self.assertEqual([event["pose"] for event in nav.events
                          if event["event"] == "would_probe_input"],
                         ["main_menu", "gameplay_hud"])

    def test_bright_menu_transition_is_not_class_select(self):
        features = self.gw.ScreenFeatures(
            warm_center=0.0, warm_outer=0.0, cyan_center=0.0, cyan_outer=0.0,
            white_center=0.14, mean_luma=88.6, menu_yellow=0.0,
            class_cyan=0.753, confirm_yellow=0.0, blue_red=26.8,
            preview_red_bias=-33.8, preview_luma_std=73.4)
        self.assertEqual(self.gw.classify_features(features), "unknown")

    def test_class_select_tolerates_animated_cyan_title(self):
        for class_cyan in (0.0757, 0.3227, 0.774):
            features = self.gw.ScreenFeatures(
                warm_center=0.0, warm_outer=0.0, cyan_center=0.0, cyan_outer=0.0,
                white_center=0.0, mean_luma=65.0, menu_yellow=0.0,
                class_cyan=class_cyan, confirm_yellow=0.0, blue_red=25.0)
            self.assertEqual(self.gw.classify_features(features), "class_select")

    def test_blue_intro_is_not_class_select(self):
        features = self.gw.ScreenFeatures(
            warm_center=0.0, warm_outer=0.0, cyan_center=0.0, cyan_outer=0.0,
            white_center=0.0, mean_luma=176.0, menu_yellow=0.0,
            class_cyan=1.0, confirm_yellow=0.0, blue_red=59.5)
        self.assertEqual(self.gw.classify_features(features), "unknown")

    def test_dpad_down_uses_mnk_shift_chord(self):
        args = self.gw.build_parser().parse_args(["--out", str(self.out)])
        calls = []
        original = self.gw.subprocess.run
        self.addCleanup(setattr, self.gw.subprocess, "run", original)
        self.gw.subprocess.run = lambda cmd, **kwargs: calls.append(cmd)
        self.gw.press_dpad_down(args)
        self.assertIn("keycombination", calls[0])
        self.assertIn("KEYCODE_SHIFT_LEFT", calls[0])
        self.assertIn("KEYCODE_DPAD_DOWN", calls[0])
        duration = calls[0].index("-t")
        self.assertEqual(calls[0][duration + 1], "20")

    def test_continue_selection_moves_down_before_new_game(self):
        nav = self.navigator("class-select", extra=("--dry-run",))
        self.assertTrue(nav.move_off_continue())
        self.assertEqual(nav.menu_downs, 1)
        self.assertTrue(nav.new_game_armed)
        self.assertEqual(nav.events[-1]["button"], "DPAD_DOWN")
        self.assertEqual(nav.events[-1]["source_state"], "main_menu")
        self.assertFalse(nav.move_off_continue())
        self.assertEqual(nav.menu_downs, 1)

    def test_event_log_scan_is_incremental_and_line_safe(self):
        log = self.out / "events.log"
        log.write_text("noise\n" + self.HUD_LINE + "tail\n")
        hits, offset = self.gw.read_hud_ready(log, 0)
        self.assertEqual(len(hits), 1)
        self.assertEqual(self.gw.read_hud_ready(log, offset), ([], offset))
        with log.open("ab") as stream:
            stream.write(b"[borderlands][state] hud_re")
        self.assertEqual(self.gw.read_hud_ready(log, offset), ([], offset))
        with log.open("ab") as stream:
            stream.write(b"ady partial-line\n")
        hits, offset = self.gw.read_hud_ready(log, offset)
        self.assertEqual(len(hits), 1)
        self.assertEqual(self.gw.read_hud_ready(log, offset), ([], offset))

    def test_gameplay_hud_target_records_milestone_and_screenshot(self):
        nav = self.navigator("gameplay-hud")
        (self.out / "events.log").write_text(self.HUD_LINE)
        nav.last_shot = str(self.latest_shot())
        self.assertTrue(nav.poll_hud_ready())
        self.assertIn("gameplay_hud", nav.milestones)
        self.assertEqual((self.out / "gameplay_hud.png").read_bytes(), b"shot")
        self.assertEqual(nav.last_shot, str(self.out / "gameplay_hud.png"))
        self.assertFalse(nav.poll_hud_ready())
        self.assertEqual(nav.milestones.count("gameplay_hud"), 1)

    def test_post_confirm_target_records_hud_only_after_the_intro(self):
        nav = self.navigator("post-confirm")
        (self.out / "events.log").write_text(self.HUD_LINE)
        nav.last_shot = str(self.latest_shot())
        self.assertFalse(nav.poll_hud_ready())
        self.assertNotIn("gameplay_hud", nav.milestones)
        nav.add_milestone("post_confirm")
        self.assertTrue(nav.poll_hud_ready())
        self.assertIn("gameplay_hud", nav.milestones)
        self.assertTrue((self.out / "gameplay_hud.png").is_file())

    def test_gameplay_hud_completion_requires_hud_and_observations(self):
        nav = self.navigator("gameplay-hud")
        nav.add_milestone("gameplay_hud")
        self.assertTrue(nav.target_reached())
        self.assertFalse(nav.completion_ready())
        nav.captured_times = set(nav.args.gp_times)
        self.assertTrue(nav.observations_done())
        self.assertTrue(nav.completion_ready())

    def test_post_confirm_default_completion_does_not_require_hud(self):
        nav = self.navigator("post-confirm")
        nav.add_milestone("post_confirm")
        nav.captured_times = set(nav.args.gp_times)
        self.assertTrue(nav.completion_ready())
        self.assertNotIn("gameplay_hud", nav.milestones)

    def ready_hud_navigator(self, target="gameplay-hud", extra=()):
        nav = self.navigator(target, extra)
        (self.out / "events.log").write_text(self.HUD_LINE)
        nav.last_shot = str(self.latest_shot())
        return nav

    def test_hold_forward_defaults_off_and_never_touches_the_stick(self):
        nav = self.ready_hud_navigator()
        calls = []
        self.patch_move_touch(calls)
        self.assertEqual(nav.args.hold_forward_seconds, 0.0)
        self.assertTrue(nav.poll_hud_ready())
        self.assertFalse(nav.hold_forward_active)
        self.assertFalse(nav.poll_hold_forward())
        self.assertFalse(nav.stop_hold_forward())
        self.assertEqual(calls, [])

    def test_hold_forward_starts_on_hud_ready_and_releases_after_duration(self):
        nav = self.ready_hud_navigator(extra=("--hold-forward-seconds", "1.5"))
        calls = []
        self.patch_move_touch(calls)
        nav.captured_times = set(nav.args.gp_times)
        self.assertTrue(nav.poll_hud_ready())
        self.assertEqual(calls, [("DOWN", 576, 922), ("MOVE", 576, 740)])
        self.assertTrue(nav.hold_forward_active)
        # The pass must wait for the exercise instead of ending at the HUD.
        self.assertFalse(nav.completion_ready())
        self.assertFalse(nav.poll_hold_forward())  # duration not yet elapsed
        self.assertEqual(len(calls), 2)
        nav.hold_forward_started_at -= 2.0
        self.assertTrue(nav.poll_hold_forward())
        self.assertFalse(nav.hold_forward_active)
        self.assertTrue(nav.completion_ready())
        self.assertEqual(calls[-1], ("UP", 576, 740))
        self.assertEqual([row["event"] for row in nav.events[-2:]],
                         ["hold_forward_start", "hold_forward_stop"])
        # Release is idempotent so the exit-path finally cannot send a second UP.
        self.assertFalse(nav.stop_hold_forward())
        self.assertEqual(len(calls), 3)

    def test_hold_forward_is_limited_to_the_gameplay_hud_target(self):
        nav = self.ready_hud_navigator("post-confirm",
                                       ("--hold-forward-seconds", "1"))
        calls = []
        self.patch_move_touch(calls)
        nav.add_milestone("post_confirm")
        self.assertTrue(nav.poll_hud_ready())
        self.assertFalse(nav.hold_forward_active)
        self.assertEqual(calls, [])

    def test_hold_forward_dry_run_never_sends_input(self):
        nav = self.ready_hud_navigator(
            extra=("--hold-forward-seconds", "1", "--dry-run"))
        calls = []
        self.patch_move_touch(calls)
        self.assertTrue(nav.poll_hud_ready())
        self.assertFalse(nav.hold_forward_active)
        self.assertEqual(calls, [])

    def test_exercise_gameplay_defaults_off_and_is_target_limited(self):
        defaults = self.gw.build_parser().parse_args(["--out", str(self.out)])
        self.assertFalse(defaults.exercise_gameplay)
        nav = self.ready_hud_navigator("post-confirm", ("--exercise-gameplay",))
        calls = []
        self.patch_move_touch(calls)
        self.patch_exercise_input(calls)
        nav.add_milestone("post_confirm")
        nav.captured_times = set(nav.args.gp_times)
        self.assertTrue(nav.poll_hud_ready())
        self.assertFalse(nav.hold_forward_active)
        self.assertFalse(nav.exercise_active)
        self.assertFalse(nav.exercise_completed())
        self.assertEqual(calls, [])

    def test_exercise_gameplay_dry_run_never_sends_input(self):
        nav = self.ready_hud_navigator(
            extra=("--exercise-gameplay", "--dry-run"))
        calls = []
        self.patch_move_touch(calls)
        self.patch_exercise_input(calls)
        self.assertTrue(nav.poll_hud_ready())
        self.assertFalse(nav.hold_forward_active)
        self.assertFalse(nav.exercise_active)
        self.assertEqual(calls, [])

    def test_exercise_gameplay_holds_forward_and_fires_actions(self):
        nav = self.ready_hud_navigator(extra=("--exercise-gameplay",))
        touch_calls, input_calls = [], []
        self.patch_move_touch(touch_calls)
        self.patch_exercise_input(input_calls)
        nav.captured_times = set(nav.args.gp_times)
        self.assertTrue(nav.poll_hud_ready())
        self.assertTrue(nav.hold_forward_active)
        self.assertTrue(nav.exercise_active)
        self.assertEqual(nav.hold_forward_seconds,
                         self.gw.EXERCISE_HOLD_SECONDS)
        self.assertEqual(touch_calls[:2],
                         [("DOWN", 576, 922), ("MOVE", 576, 740)])
        self.assertFalse(nav.completion_ready())

        fired = []
        for offset, action, _keycode in self.gw.EXERCISE_STEPS:
            nav.exercise_started_at = time.monotonic() - offset
            self.assertTrue(nav.poll_exercise())
            fired.append(action)
        expected = [step[1] for step in self.gw.EXERCISE_STEPS]
        self.assertEqual(fired, expected)
        self.assertFalse(nav.exercise_active)
        self.assertTrue(nav.exercise_completed())
        self.assertEqual([call[0] for call in input_calls], expected)
        self.assertEqual(input_calls[0], ("sprint", "KEYCODE_F", 2560, 1123))
        self.assertEqual(input_calls[5], ("aim_swipe", None, 2560, 1123))
        actions = [row for row in nav.events
                   if row["event"] == "exercise_action"]
        self.assertEqual([row["action"] for row in actions], expected)
        self.assertEqual(actions[5]["from_xy"], [2560, 1123])
        self.assertEqual(actions[5]["to_xy"], [2400, 1123])
        logged = (self.out / "events.log").read_text(encoding="utf-8")
        self.assertEqual(logged.count("exercise_action"),
                         len(self.gw.EXERCISE_STEPS))
        # The aim swipe releases and re-grabs the held MOVE pointer.
        self.assertIn(("UP", 576, 740), touch_calls)
        self.assertFalse(nav.completion_ready())
        nav.hold_forward_started_at -= self.gw.EXERCISE_HOLD_SECONDS + 1.0
        self.assertTrue(nav.poll_hold_forward())
        self.assertEqual(touch_calls[-1], ("UP", 576, 740))
        self.assertTrue(nav.completion_ready())

    def test_exercise_gameplay_aborts_pending_actions_on_hold_stop(self):
        nav = self.ready_hud_navigator(extra=("--exercise-gameplay",))
        calls = []
        self.patch_move_touch(calls)
        self.patch_exercise_input(calls)
        self.assertTrue(nav.poll_hud_ready())
        nav.exercise_started_at = time.monotonic() - 5.0
        self.assertTrue(nav.poll_exercise())
        nav.hold_forward_started_at -= self.gw.EXERCISE_HOLD_SECONDS + 1.0
        self.assertTrue(nav.poll_hold_forward())
        self.assertFalse(nav.exercise_active)
        abort = [row for row in nav.events
                 if row["event"] == "exercise_abort"]
        self.assertEqual(len(abort), 1)
        self.assertEqual(abort[0]["reason"], "hold_forward_stop")
        self.assertEqual(abort[0]["completed"], 1)
        self.assertEqual(len(abort[0]["pending"]),
                         len(self.gw.EXERCISE_STEPS) - 1)


class TestAndroidPerformanceAndManifestLocks(unittest.TestCase):
    def test_manifest_valid_and_contains_critical_closures(self):
        import re
        import tomllib

        manifest_path = REPO_ROOT / "borderlands_goty_manifest.toml"
        data = tomllib.loads(manifest_path.read_text(encoding="utf-8"))
        self.assertNotIn("functions", data)
        funcs = data["entrypoint"]["functions"]
        for addr, entry in funcs.items():
            self.assertRegex(addr, r"^0x[0-9A-Fa-f]{8}$")
            self.assertRegex(entry["name"], r"^sub_[0-9A-F]{8}$")
        required_addrs = {
            "0x82965958",
            "0x82DC3128",
            "0x8341D7D8",
            "0x82DC3618",
            "0x83474F00",
            "0x82BA20A8",
            "0x82CC96F0",
            "0x82532748",
            "0x82985698",
            "0x82BA11D0",
            "0x82ED75F0",
            "0x83411778",
        }
        missing = required_addrs - set(funcs.keys())
        self.assertEqual(missing, set())

    def test_perf_patches_and_defaults_locked(self):
        patches_dir = REPO_ROOT / "android" / "patches"
        expected = {
            "28-vulkan-atalho-image-store.patch": [
                "gpu_atalho_image_store, true",
            ],
            "30-vulkan-dynamic-constants-ubo.patch": [
                "VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC",
            ],
            "31-vulkan-readback-max-bytes.patch": [
                "gpu_readback_max_bytes, 1048576",
                "written_address == 0x1F5F8000u",
            ],
            "32-vulkan-pipeline-cache-save-debounce.patch": [
                "std::chrono::seconds(5)",
                "ShutdownShaderStorage();",
            ],
            "33-vulkan-nonblocking-readback-fif2-paint-thread.patch": [
                "REXCVAR_DEFINE_BOOL(gpu_readback_nonblocking, false",
                "REXCVAR_DEFINE_INT32(vulkan_max_frames_in_flight, 2",
                "#define REX_PRESENT_HILO_PROPIO_DEFAULT true",
                "dcb_exec_ns",
            ],
            "34-vulkan-atalho-all-depth.patch": [
                "REXCVAR_DEFINE_BOOL(gpu_atalho_all_depth, true",
                "REXCVAR_GET(gpu_atalho_all_depth)",
            ],
            "61-vulkan-atalho-no-depth-default.patch": [
                "REXCVAR_DEFINE_BOOL(gpu_atalho_all_depth, false",
                "can cause sliding shadows",
            ],
            "62-vulkan-atalho-139ee000-bypass-restore.patch": [
                "resolve_info.copy_dest_base == 0x139EE000u",
                "hangs KGSL",
            ],
        }
        for patch_name, needles in expected.items():
            patch_path = patches_dir / patch_name
            self.assertTrue(patch_path.is_file(), f"Missing patch {patch_name}")
            text = patch_path.read_text(encoding="utf-8")
            for needle in needles:
                self.assertIn(needle, text, f"{needle!r} missing from {patch_name}")

        sdk_dir = REPO_ROOT / "tools" / "rexglue-sdk-android"
        if sdk_dir.is_dir():
            cp_cpp = (sdk_dir / "src/graphics/vulkan/command_processor.cpp").read_text(encoding="utf-8")
            self.assertIn("REXCVAR_DEFINE_BOOL(gpu_readback_nonblocking, false", cp_cpp)
            self.assertIn("REXCVAR_DEFINE_INT32(gpu_readback_max_bytes, 1048576", cp_cpp)
            self.assertIn("written_address == 0x1F5F8000u", cp_cpp)
            self.assertIn("REXCVAR_DEFINE_INT32(vulkan_max_frames_in_flight, 2", cp_cpp)
            pres_cpp = (sdk_dir / "src/ui/presenter.cpp").read_text(encoding="utf-8")
            self.assertIn("#define REX_PRESENT_HILO_PROPIO_DEFAULT true", pres_cpp)
            rt_cpp = (sdk_dir / "src/graphics/vulkan/render_target_cache.cpp").read_text(encoding="utf-8")
            self.assertIn("REXCVAR_DEFINE_BOOL(gpu_atalho_all_depth, false", rt_cpp)
            # 61 supersedes 34's gpu_atalho_all_depth default lines, so 34 no
            # longer reverse-applies alone; 62 supersedes 61's bypass removal,
            # so 61 likewise; reverse-check the current head of each chain.
            for patch_name in (
                "32-vulkan-pipeline-cache-save-debounce.patch",
                "33-vulkan-nonblocking-readback-fif2-paint-thread.patch",
                "62-vulkan-atalho-139ee000-bypass-restore.patch",
            ):
                res = subprocess.run(
                    ["patch", "-d", str(sdk_dir), "-p1", "-R", "--dry-run"],
                    input=(patches_dir / patch_name).read_text(encoding="utf-8"),
                    text=True,
                    capture_output=True,
                    check=False,
                )
                self.assertEqual(res.returncode, 0, f"Reverse dry-run failed for {patch_name}: {res.stdout}\n{res.stderr}")


class MenuDpadBaselineParsingTests(unittest.TestCase):
    PERF_LINE = (
        "11-22 15:00:01.250 12345 12400 I borderlands: [perf-baseline] "
        "interval_s=1 frames=72 vblanks=72 presents=71 frame_p50_ms=16.667 "
        "frame_p99_ms=33.333 frame_1pct_low_fps=30.000 input_events=0 "
        "input_to_present_p50_ms=0.000 input_to_present_p99_ms=0.000 "
        "input_to_present_max_ms=0.000\n")
    INPUT_LINE = (
        "11-22 15:00:03.250 12345 12400 I borderlands: [perf-baseline] "
        "interval_s=1 frames=60 vblanks=60 presents=60 frame_p50_ms=16.700 "
        "frame_p99_ms=40.100 input_events=2 input_to_present_p50_ms=21.500 "
        "input_to_present_p99_ms=38.250 input_to_present_max_ms=44.000\n")
    NON_INPUT_TAGGED_LINE = (
        "[perf-baseline] no_fragment_color_pipeline vs=00000001 ps=00000002\n")

    def setUp(self):
        import menu_dpad_baseline as mdb
        self.mdb = mdb

    def test_perf_regex_captures_payload_after_tag(self):
        match = self.mdb.PERF_RE.search(self.PERF_LINE)
        self.assertIsNotNone(match)
        self.assertTrue(match.group(1).startswith("interval_s=1 frames=72 "))
        self.assertFalse(match.group(1).endswith("\n"))

    def test_perf_regex_rejects_untagged_or_unspaced_lines(self):
        for line in ("perf-baseline interval_s=1 frames=1\n",
                     "[perf] frames=1\n",
                     "[perf-baseline]frames=1\n"):
            with self.subTest(line=line):
                self.assertIsNone(self.mdb.PERF_RE.search(line))

    def test_parse_kv_splits_on_first_equals_and_skips_bare_tokens(self):
        self.assertEqual(
            self.mdb.parse_kv("a=1 bare b=x=y c="),
            {"a": "1", "b": "x=y", "c": ""})

    def test_perf_line_numeric_fields_parse_from_kv(self):
        payload = self.mdb.PERF_RE.search(self.INPUT_LINE).group(1)
        kv = self.mdb.parse_kv(payload)
        self.assertEqual(int(kv["frames"]), 60)
        self.assertEqual(int(kv["input_events"]), 2)
        self.assertEqual(float(kv["frame_p99_ms"]), 40.1)
        self.assertEqual(kv["input_to_present_p50_ms"], "21.500")

    def test_patch_toml_replaces_overridden_keys_and_keeps_other_lines(self):
        original = ("# header\n"
                    "# perf_baseline = true\n"
                    "bl_intro_frameskip = false\n"
                    "perf_baseline = false\n"
                    "perf_baseline_interval_s = 5\n"
                    "  perf_baseline_extra = 9\n")
        patched = self.mdb.patch_toml(
            original, ["bl_intro_frameskip= true", "perf_baseline=false"])
        self.assertEqual(
            patched,
            "# header\n"
            "# perf_baseline = true\n"
            "  perf_baseline_extra = 9\n"
            "bl_intro_frameskip = true\n"
            "perf_baseline = false\n"
            "perf_baseline_interval_s = 1\n")

    def test_patch_toml_defaults_when_original_missing_or_empty(self):
        expected = "perf_baseline = true\nperf_baseline_interval_s = 1\n"
        self.assertEqual(self.mdb.patch_toml(None), expected)
        self.assertEqual(self.mdb.patch_toml(""), expected)

    def test_dpad_coordinates_match_documented_layout(self):
        # Layout comment: x = 0.113*W and y-centre = 0.38*H on a 3200x1440 screen.
        self.assertEqual(self.mdb.DPAD_X, round(0.113 * 3200))
        self.assertGreater(self.mdb.DPAD_DOWN_Y, self.mdb.DPAD_UP_Y)
        self.assertEqual((self.mdb.DPAD_DOWN_Y + self.mdb.DPAD_UP_Y) // 2,
                         round(0.38 * 1440))

    def test_main_collects_perf_intervals_and_restores_device_config(self):
        device_toml = "bl_intro_frameskip = false\nperf_baseline = false\n"
        with tempfile.TemporaryDirectory(prefix="menu-dpad-test-") as tmp:
            tmp_path = Path(tmp)
            out = tmp_path / "out"
            log_source = tmp_path / "device_log.txt"
            log_source.write_text(
                self.PERF_LINE + "unrelated line\n" + self.INPUT_LINE
                + self.NON_INPUT_TAGGED_LINE, encoding="utf-8")
            fake = FakeDeviceAdb(
                toml=device_toml,
                toml_path=self.mdb.TOML_PATH,
                device_log_path="/fake/device/borderlands_1.log",
                local_log_source=log_source)
            screencap = mock.Mock()
            screencap.return_value.save = lambda path: Path(path).write_bytes(b"png")
            stdout = io.StringIO()
            argv = ["menu_dpad_baseline.py", "--out", str(out),
                    "--serial", "SERIAL", "--samples", "2", "--interval", "0"]
            with mock.patch.object(self.mdb, "adb", fake), \
                    mock.patch.object(self.mdb.subprocess, "run",
                                      return_value=subprocess.CompletedProcess([], 0)), \
                    mock.patch.object(self.mdb.time, "sleep"), \
                    mock.patch.object(self.mdb.title_watch, "screencap", screencap), \
                    mock.patch.object(sys, "argv", argv), \
                    contextlib.redirect_stdout(stdout):
                rc = self.mdb.main()

            self.assertEqual(rc, 0, stdout.getvalue())
            # The patched TOML is pushed before the run, and the original is pushed back in finally.
            self.assertEqual(fake.pushed[0],
                             "bl_intro_frameskip = false\n"
                             "perf_baseline = true\n"
                             "perf_baseline_interval_s = 1\n")
            self.assertEqual(fake.pushed[-1], device_toml)
            self.assertEqual(fake.toml, device_toml)
            self.assertIn(("shell", "am", "force-stop", self.mdb.PKG), fake.commands)

            lines = (out / "perf_baseline.txt").read_text().splitlines()
            self.assertEqual(len(lines), 3)
            self.assertIn("'input_events': '2'", lines[1])
            self.assertTrue((out / "borderlands_1.log").is_file())
            text = stdout.getvalue()
            self.assertIn("Collected 3 perf-baseline intervals (1 with input)", text)
            self.assertIn("in2pres_p50=21.500ms", text)
            self.assertIn("== Restored borderlands.toml ==", text)

    def test_main_refuses_to_run_without_readable_device_toml(self):
        with tempfile.TemporaryDirectory(prefix="menu-dpad-test-") as tmp:
            fake = FakeDeviceAdb(toml=None, toml_path=self.mdb.TOML_PATH,
                                 device_log_path="", local_log_source=Path(tmp))
            stderr = io.StringIO()
            argv = ["menu_dpad_baseline.py", "--out", str(Path(tmp) / "out"),
                    "--serial", "SERIAL"]
            with mock.patch.object(self.mdb, "adb", fake), \
                    mock.patch.object(sys, "argv", argv), \
                    contextlib.redirect_stderr(stderr):
                rc = self.mdb.main()
            self.assertEqual(rc, 1)
            self.assertIn("could not read device borderlands.toml", stderr.getvalue())
            self.assertEqual(fake.pushed, [])


class FakeDeviceAdb:
    """In-process stand-in for menu_dpad_baseline.adb; never touches a device."""

    def __init__(self, toml, toml_path, device_log_path, local_log_source):
        self.toml = toml
        self.toml_path = toml_path
        self.device_log_path = device_log_path
        self.local_log_source = Path(local_log_source)
        self.commands = []
        self.pushed = []

    def __call__(self, serial, *args, check=True, timeout=20):
        self.commands.append(args)
        rc, stdout = 0, ""
        if args == ("shell", "cat", self.toml_path):
            if self.toml is None:
                rc = 1
            else:
                stdout = self.toml
        elif args[:1] == ("shell",) and len(args) > 1 and args[1].startswith("ls -t"):
            stdout = self.device_log_path + "\n"
        elif args[:1] == ("pull",):
            shutil.copyfile(self.local_log_source, args[2])
        elif args[:1] == ("push",):
            text = Path(args[1]).read_text()
            self.pushed.append(text)
            self.toml = text
        if check and rc != 0:
            raise subprocess.CalledProcessError(rc, args)
        return subprocess.CompletedProcess(args, rc, stdout=stdout, stderr="")


SPLIT_SCRIPT = REPO_ROOT / "android" / "split_registry.py"
SETFUNCTION_RE = re.compile(r"^\s*registrar->SetFunction\(.*\);$", re.MULTILINE)


def synthetic_register_cpp(count):
    calls = "\n".join(
        f"  registrar->SetFunction(0x{0x82000000 + i * 0x10:08X}, sub_{i:04X});"
        for i in range(count))
    return ('#include "borderlands_init.h"\n\n'
            "void borderlands_RegisterFunctions(rex::runtime::IModuleRegistrar* registrar) {\n"
            + calls + "\n}\n")


class SplitRegistryTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="split-registry-test-")
        self.addCleanup(self.temp.cleanup)
        self.dir = Path(self.temp.name)
        self.register = self.dir / "borderlands_register.cpp"

    def run_split(self, path=None):
        return subprocess.run(
            [sys.executable, "-B", str(SPLIT_SCRIPT), str(path or self.register)],
            capture_output=True, text=True, check=False, timeout=30)

    def part_path(self, index):
        return self.dir / f"borderlands_register_part{index}.cpp"

    def test_splits_calls_round_robin_into_eight_chunks(self):
        self.register.write_text(synthetic_register_cpp(20))
        original_calls = SETFUNCTION_RE.findall(self.register.read_text())
        completed = self.run_split()
        self.assertEqual(completed.returncode, 0, completed.stderr)
        self.assertIn("20 registrations -> 8 chunks", completed.stdout)

        chunk_calls = []
        for index in range(8):
            calls = SETFUNCTION_RE.findall(self.part_path(index).read_text())
            chunk_calls.append([c.strip() for c in calls])
        self.assertEqual([len(c) for c in chunk_calls], [3, 3, 3, 3, 2, 2, 2, 2])
        # Every original call lands in exactly one chunk, with nothing duplicated or dropped.
        combined = Counter(c for chunk in chunk_calls for c in chunk)
        self.assertEqual(combined, Counter(c.strip() for c in original_calls))
        # Round-robin: chunk i holds calls[i::8].
        self.assertEqual(chunk_calls[0][0], original_calls[0].strip())
        self.assertEqual(chunk_calls[1][0], original_calls[1].strip())
        self.assertEqual(chunk_calls[0][1], original_calls[8].strip())

    def test_each_chunk_is_a_balanced_translation_unit_with_includes(self):
        self.register.write_text(synthetic_register_cpp(20))
        self.assertEqual(self.run_split().returncode, 0)
        for index in range(8):
            with self.subTest(part=index):
                text = self.part_path(index).read_text()
                self.assertIn('#include "borderlands_init.h"', text)
                self.assertIn("#include <rex/system/function_dispatcher.h>", text)
                self.assertIn(
                    f"void borderlands_RegisterFunctions_part{index}("
                    "rex::runtime::IModuleRegistrar* registrar) {", text)
                self.assertEqual(text.count("{"), text.count("}"))
                self.assertTrue(text.endswith("}\n"))

    def test_entry_point_declares_and_calls_every_chunk_in_order(self):
        self.register.write_text(synthetic_register_cpp(20))
        self.assertEqual(self.run_split().returncode, 0)
        main_text = self.register.read_text()
        self.assertEqual(SETFUNCTION_RE.findall(main_text), [])
        self.assertIn("void borderlands_RegisterFunctions(rex::runtime::IModuleRegistrar* registrar) {",
                      main_text)
        positions = []
        for index in range(8):
            self.assertIn(
                f"void borderlands_RegisterFunctions_part{index}("
                "rex::runtime::IModuleRegistrar* registrar);", main_text)
            positions.append(main_text.index(
                f"  borderlands_RegisterFunctions_part{index}(registrar);"))
        self.assertEqual(positions, sorted(positions))
        self.assertEqual(main_text.count("}"), main_text.count("{"))

    def test_fewer_calls_than_chunks_yields_valid_empty_chunks(self):
        self.register.write_text(synthetic_register_cpp(3))
        completed = self.run_split()
        self.assertEqual(completed.returncode, 0, completed.stderr)
        sizes = [len(SETFUNCTION_RE.findall(self.part_path(i).read_text()))
                 for i in range(8)]
        self.assertEqual(sizes, [1, 1, 1, 0, 0, 0, 0, 0])
        for index in range(8):
            text = self.part_path(index).read_text()
            self.assertEqual(text.count("{"), text.count("}"))

    def test_rerun_removes_stale_chunks_and_leaves_unrelated_files(self):
        self.register.write_text(synthetic_register_cpp(20))
        stale = self.dir / "borderlands_register_part99.cpp"
        stale.write_text("// stale\n")
        unrelated = self.dir / "keep_me.cpp"
        unrelated.write_text("// keep\n")
        self.assertEqual(self.run_split().returncode, 0)
        self.assertFalse(stale.exists())
        self.assertTrue(unrelated.exists())

    def test_repeated_runs_are_byte_identical(self):
        # Codegen regenerates the single-file source before each split, so
        # restore the same source between runs rather than re-splitting output.
        source = synthetic_register_cpp(20)
        self.register.write_text(source)
        self.assertEqual(self.run_split().returncode, 0)
        first = {p.name: p.read_bytes() for p in sorted(self.dir.glob("*.cpp"))}
        self.register.write_text(source)
        self.assertEqual(self.run_split().returncode, 0)
        second = {p.name: p.read_bytes() for p in sorted(self.dir.glob("*.cpp"))}
        self.assertEqual(first, second)

    def test_file_without_registrations_fails_without_touching_disk(self):
        source = "void f() {}\n"
        self.register.write_text(source)
        completed = self.run_split()
        self.assertEqual(completed.returncode, 1)
        self.assertIn("no SetFunction calls", completed.stderr)
        self.assertEqual(self.register.read_text(), source)
        self.assertEqual(sorted(p.name for p in self.dir.glob("*.cpp")),
                         ["borderlands_register.cpp"])


class AndroidConfigInvariantTests(unittest.TestCase):
    def manifest(self):
        return tomllib.loads(
            (REPO_ROOT / "borderlands_goty_manifest.toml").read_text(encoding="utf-8"))

    def test_manifest_entry_names_match_their_addresses(self):
        funcs = self.manifest()["entrypoint"]["functions"]
        mismatched = [(addr, entry["name"]) for addr, entry in funcs.items()
                      if entry["name"] != "sub_" + addr[2:].upper()]
        self.assertEqual(mismatched, [])

    def test_manifest_excludes_null_heap_and_garbage_addresses(self):
        # AGENTS.md: never register 0x0, 0x94... heap pointers, or 0x417A95A5.
        funcs = self.manifest()["entrypoint"]["functions"]
        forbidden = {"0x00000000", "0x417A95A5"}
        for addr in funcs:
            with self.subTest(addr=addr):
                self.assertNotIn(addr.upper(), {f.upper() for f in forbidden})
                self.assertFalse(addr.upper().startswith("0X94"))

    def test_manifest_includes_resolve_and_exclude_bulk_gap_dumps(self):
        includes = self.manifest()["entrypoint"]["includes"]
        self.assertTrue(includes)
        for name in includes:
            with self.subTest(include=name):
                self.assertTrue((REPO_ROOT / name).is_file(), f"missing include {name}")
                self.assertNotRegex(name, r"functions_gaps_goty_(all|final)\.toml$")

    def test_patch_readme_references_only_existing_patch_files(self):
        patches_dir = REPO_ROOT / "android" / "patches"
        readme = (patches_dir / "README.md").read_text(encoding="utf-8")
        referenced = set(re.findall(r"\b\d\d-[A-Za-z0-9_.-]+\.patch\b", readme))
        self.assertTrue(referenced)
        missing = sorted(n for n in referenced if not (patches_dir / n).is_file())
        self.assertEqual(missing, [])


SRC_DIR = REPO_ROOT / "src"
ANDROID_CMAKE = REPO_ROOT / "android" / "app" / "src" / "main" / "cpp" / "CMakeLists.txt"
CVARS_HEADER = SRC_DIR / "borderlands_cvars.h"
CVARS_SOURCE = SRC_DIR / "borderlands_cvars.cpp"


def load_register_closure():
    # tools/ is not a package, so load register_closure.py by path. Importing it
    # has no side effects: main() only runs under __main__.
    spec = importlib.util.spec_from_file_location(
        "register_closure", REPO_TOOLS / "register_closure.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class AndroidSrcCMakeWiringTests(unittest.TestCase):
    # Matches the "${BL_ROOT}/src/<file>.cpp" entries of add_library(main ...).
    CMAKE_SRC_RE = re.compile(r"\$\{BL_ROOT\}/src/([A-Za-z0-9_]+\.cpp)")

    def setUp(self):
        text = ANDROID_CMAKE.read_text(encoding="utf-8")
        self.referenced = self.CMAKE_SRC_RE.findall(text)
        self.on_disk = sorted(p.name for p in SRC_DIR.glob("*.cpp"))

    def test_cmake_references_src_cpp_files(self):
        self.assertTrue(self.referenced)

    def test_every_src_cpp_is_built_into_android_libmain(self):
        # No src/*.cpp is desktop-only today: crash_dump.cpp's _WIN32 blocks are
        # compiled out on Android, not excluded from the target. If a desktop-only
        # file is added, exclude it here by name with a reason.
        self.assertTrue(self.on_disk)
        self.assertEqual(sorted(set(self.on_disk) - set(self.referenced)), [])

    def test_every_cmake_src_reference_exists_on_disk(self):
        self.assertEqual(sorted(set(self.referenced) - set(self.on_disk)), [])

    def test_no_src_cpp_is_listed_twice(self):
        duplicates = sorted({n for n in self.referenced if self.referenced.count(n) > 1})
        self.assertEqual(duplicates, [])


class CvarHeaderSourceParityTests(unittest.TestCase):
    # Anchored to line start so commented-out or prose mentions are ignored.
    DECLARE_RE = re.compile(r"^\s*REXCVAR_DECLARE\(\s*\w+\s*,\s*(\w+)\s*\)", re.M)
    DEFINE_RE = re.compile(r"^\s*REXCVAR_DEFINE_\w+\(\s*(\w+)\s*,", re.M)

    def setUp(self):
        self.declared = self.DECLARE_RE.findall(CVARS_HEADER.read_text(encoding="utf-8"))
        self.defined = self.DEFINE_RE.findall(CVARS_SOURCE.read_text(encoding="utf-8"))

    def test_declared_and_defined_cvar_names_match(self):
        self.assertTrue(self.declared)
        self.assertEqual(set(self.declared), set(self.defined))

    def test_no_cvar_is_declared_or_defined_twice(self):
        self.assertEqual(len(self.declared), len(set(self.declared)))
        self.assertEqual(len(self.defined), len(set(self.defined)))


class RegisterClosureOfflineTests(unittest.TestCase):
    def setUp(self):
        self.rc = load_register_closure()
        self.dir = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.manifest = self.dir / "borderlands_goty_manifest.toml"
        self.pe = self.dir / "default_image.pe"
        self.log = self.dir / "run.log"
        for name, value in (("ROOT", self.dir), ("MANIFEST", self.manifest),
                            ("PE_IMAGE", self.pe)):
            patcher = mock.patch.object(self.rc, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def write_pe(self, size):
        # Zeroed image: no native tables, vtables, or tail branches to find.
        self.pe.write_bytes(b"\x00" * size)

    def run_main(self, *args):
        out, err = io.StringIO(), io.StringIO()
        argv = ["register_closure.py", *args]
        with mock.patch.object(sys, "argv", argv), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = self.rc.main()
        return rc, out.getvalue(), err.getvalue()

    def test_parse_missing_from_log_dedupes_in_first_seen_order(self):
        self.log.write_text(
            "boot ok\n"
            "MISSING_FUNC 0x8234ABCD caller=0x82340000\n"
            "MISSING_FUNC 0x82340030\n"
            "retry MISSING_FUNC 0x8234abcd\n"
            "MISSING_FUNC 0x82340030\n"
            "unrelated FATAL line\n",
            encoding="utf-8")
        self.assertEqual(self.rc.parse_missing_from_log(self.log),
                         [0x8234ABCD, 0x82340030])

    def test_load_registered_unions_manifest_gap_tomls_and_register_sources(self):
        self.manifest.write_text(
            self.rc.ANCHOR + '\n[entrypoint.functions.0x82340030]\nname = "sub_82340030"\n',
            encoding="utf-8")
        (self.dir / "functions_gaps_goty.toml").write_text(
            '[functions.0x82350000]\nname = "sub_82350000"\n', encoding="utf-8")
        register_dir = self.dir / "generated" / "default"
        register_dir.mkdir(parents=True)
        (register_dir / "borderlands_register_part0.cpp").write_text(
            "  SetFunction(0x82360000, nullptr);\n", encoding="utf-8")
        self.assertEqual(self.rc.load_registered(),
                         {0x823AC800, 0x82340030, 0x82350000, 0x82360000})

    def test_apply_writes_sub_named_entries_deduped_across_addr_and_log(self):
        self.manifest.write_text(self.rc.ANCHOR, encoding="utf-8")
        self.write_pe(0x8234ABCD - 0x82000000 + 16)
        self.log.write_text("MISSING_FUNC 0x8234ABCD\nMISSING_FUNC 0x82340030\n",
                            encoding="utf-8")
        rc, out, _ = self.run_main("--addr", "0x8234abcd", "--log", str(self.log),
                                   "--no-vtable", "--no-exec-class", "--apply",
                                   "--comment", "unit test")
        self.assertEqual(rc, 0)
        self.assertIn("total to add: 2", out)
        text = self.manifest.read_text(encoding="utf-8")
        self.assertIn("# unit test\n", text)
        funcs = tomllib.loads(text)["entrypoint"]["functions"]
        self.assertEqual(set(funcs), {"0x823AC800", "0x82340030", "0x8234ABCD"})
        for addr in ("0x8234ABCD", "0x82340030"):
            with self.subTest(addr=addr):
                self.assertEqual(funcs[addr]["name"], "sub_" + addr[2:])

    def test_apply_refuses_to_write_when_anchor_is_missing(self):
        original = '[entrypoint.functions.0x82340030]\nname = "sub_82340030"\n'
        self.manifest.write_text(original, encoding="utf-8")
        self.write_pe(0x8234ABCD - 0x82000000 + 16)
        rc, _, err = self.run_main("--addr", "0x8234ABCD", "--no-vtable",
                                   "--no-exec-class", "--apply")
        self.assertEqual(rc, 1)
        self.assertIn("anchor missing", err)
        self.assertEqual(self.manifest.read_text(encoding="utf-8"), original)

    def test_seed_outside_code_range_is_rejected_without_writing(self):
        self.manifest.write_text(self.rc.ANCHOR, encoding="utf-8")
        self.write_pe(64)
        rc, _, err = self.run_main("--addr", "0x82000100", "--no-vtable",
                                   "--no-exec-class", "--apply")
        self.assertEqual(rc, 1)
        self.assertIn("outside code range", err)
        self.assertEqual(self.manifest.read_text(encoding="utf-8"), self.rc.ANCHOR)

    def test_missing_pe_image_is_an_error_not_a_crash(self):
        self.manifest.write_text(self.rc.ANCHOR, encoding="utf-8")
        rc, _, err = self.run_main("--addr", "0x8234ABCD", "--apply")
        self.assertEqual(rc, 1)
        self.assertIn("missing", err)
        self.assertEqual(self.manifest.read_text(encoding="utf-8"), self.rc.ANCHOR)


if __name__ == "__main__":
    unittest.main()
