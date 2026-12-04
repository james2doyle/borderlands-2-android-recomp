#!/usr/bin/env python3
"""Offline integration tests for the Android shell gameplay harness."""

import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile
import time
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
            ],
            "32-vulkan-pipeline-cache-save-debounce.patch": [
                "std::chrono::seconds(5)",
                "ShutdownShaderStorage();",
            ],
            "33-vulkan-nonblocking-readback-fif2-paint-thread.patch": [
                "REXCVAR_DEFINE_BOOL(gpu_readback_nonblocking, true",
                "REXCVAR_DEFINE_INT32(vulkan_max_frames_in_flight, 2",
                "#define REX_PRESENT_HILO_PROPIO_DEFAULT true",
                "dcb_exec_ns",
            ],
            "34-vulkan-atalho-all-depth.patch": [
                "REXCVAR_DEFINE_BOOL(gpu_atalho_all_depth, true",
                "REXCVAR_GET(gpu_atalho_all_depth)",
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
            self.assertIn("REXCVAR_DEFINE_BOOL(gpu_readback_nonblocking, true", cp_cpp)
            self.assertIn("REXCVAR_DEFINE_INT32(gpu_readback_max_bytes, 1048576", cp_cpp)
            self.assertIn("REXCVAR_DEFINE_INT32(vulkan_max_frames_in_flight, 2", cp_cpp)
            pres_cpp = (sdk_dir / "src/ui/presenter.cpp").read_text(encoding="utf-8")
            self.assertIn("#define REX_PRESENT_HILO_PROPIO_DEFAULT true", pres_cpp)
            rt_cpp = (sdk_dir / "src/graphics/vulkan/render_target_cache.cpp").read_text(encoding="utf-8")
            self.assertIn("REXCVAR_DEFINE_BOOL(gpu_atalho_all_depth, true", rt_cpp)
            for patch_name in (
                "32-vulkan-pipeline-cache-save-debounce.patch",
                "33-vulkan-nonblocking-readback-fif2-paint-thread.patch",
                "34-vulkan-atalho-all-depth.patch",
            ):
                res = subprocess.run(
                    ["patch", "-d", str(sdk_dir), "-p1", "-R", "--dry-run"],
                    input=(patches_dir / patch_name).read_text(encoding="utf-8"),
                    text=True,
                    capture_output=True,
                    check=False,
                )
                self.assertEqual(res.returncode, 0, f"Reverse dry-run failed for {patch_name}: {res.stdout}\n{res.stderr}")


if __name__ == "__main__":
    unittest.main()
