#!/usr/bin/env python3
"""Offline tests for the Android MAIN MENU profiling tool."""

from contextlib import redirect_stdout
from datetime import datetime
import io
import json
import os
from pathlib import Path
import stat
import subprocess
import tempfile
import unittest
from unittest import mock

import menu_profile as menu_profile_module
from menu_profile import (
    build_perfetto_config,
    compute_cpu_deltas,
    next_sample_target,
    parse_fps_log,
    parse_gfxinfo,
    parse_gpu_service,
    parse_meminfo,
    parse_sample_text,
    preflight,
    validate_override,
)
from summarize_menu_profile import build_summary, render_markdown


SAMPLE_TEXT = """__STATUS__
Name:\tcom.borderlands.recomp
VmRSS:\t200000 kB
VmHWM:\t210000 kB
VmSize:\t900000 kB
Threads:\t42
__STATM__
50000 30000 10000 1000 0 49000 0
__SMAPS_ROLLUP__
Rss: 200000 kB
Pss: 180000 kB
Pss_Anon: 120000 kB
Pss_File: 50000 kB
Pss_Shmem: 10000 kB
Private_Dirty: 100000 kB
SwapPss: 0 kB
__IO__
rchar: 1000
wchar: 2000
__THREADS__
13930|13930 (rex.main) S 1 2 3 4 5 6 7 8 9 10 100 20 0 0
13931|13930 (gpu) R 1 2 3 4 5 6 7 8 9 10 50 10 0 0
__PROC_STAT__
cpu 100 0 50 800 0 0 0 0 0 0
cpu0 100 0 50 800 0 0 0 0 0 0
__GPU__
/sys/class/kgsl/kgsl-3d0/gpuclk|600000000
__CPU_FREQ__
policy0|1800000
__THERMAL_ZONES__
thermal_zone0|cpu-0-0-us
|31000
__BATTERY__
temperature: 260
level: 50
status: 2
"""

MEMINFO_TEXT = """Applications Memory Usage (in Kilobytes):
** MEMINFO in pid 13930 [com.borderlands.recomp] **
  Native Heap   100000    90000      100       0   100000   200000   180000    20000
       TOTAL  500000   450000    20000       0   510000
  App Summary
           Java Heap:      10000       20000
         Native Heap:      90000      100000
              Graphics:     300000      300000
  TOTAL PSS:  500000            TOTAL RSS:  510000       TOTAL SWAP PSS:      0
"""

GFXINFO_TEXT = """Total frames rendered: 120
Janky frames: 3 (2.50%)
50th percentile: 20ms
90th percentile: 40ms
99th percentile: 60ms
50th gpu percentile: 7ms
90th gpu percentile: 9ms
99th gpu percentile: 12ms
Total allocated by GraphicBufferAllocator (estimate): 126800.00 KB
"""

GPU_SERVICE_TEXT = """Memory snapshot for GPU 0:
Global total: 999999
Proc 13930 total: 1252634624
Proc 1 total: 1000
"""

FPS_LOG = """11-25 17:00:00.000 1 1 I NFSMW-rex: fps: 10.0 (50 frames in 5.0 s, 100.0 ms average, worst 150.0 ms, CPU do processador de comandos 20.0 ms por quadro)
11-25 17:00:05.000 1 1 I NFSMW-rex: fps: 12.0 (60 frames in 5.0 s, 83.3 ms average, worst 101.0 ms, CPU do processador de comandos 19.0 ms por quadro)
11-25 17:00:10.000 1 1 I NFSMW-rex: fps: 99.0 (99 frames in 1.0 s, 10.0 ms average, worst 20.0 ms, CPU do processador de comandos 1.0 ms por quadro)
"""

FAKE_ADB = r'''#!/usr/bin/env python3
import os
from pathlib import Path
import shutil
import sys

root = Path(os.environ["FAKE_DEVICE_ROOT"])
args = sys.argv[1:]
if args[:1] == ["-s"]:
    args = args[2:]
with (root / "calls.txt").open("a") as stream:
    stream.write(" ".join(args) + "\n")
if args == ["get-state"]:
    print("device")
    raise SystemExit(0)
if args[:2] == ["shell", "command"] or (len(args) == 2 and args[0] == "shell" and args[1].startswith("command ")):
    print("/system/bin/perfetto")
    raise SystemExit(0)
if args[:2] == ["shell", "test"] or (len(args) == 2 and args[0] == "shell" and args[1].startswith("test ")):
    raise SystemExit(0)
if args and args[0] == "push":
    shutil.copyfile(args[1], root / "pushed-config")
    raise SystemExit(0)
if args[:2] == ["shell", "chmod"] or args[:2] == ["shell", "rm"] or (len(args) == 2 and args[0] == "shell" and (args[1].startswith("chmod ") or args[1].startswith("rm "))):
    raise SystemExit(0)
if args[:2] == ["shell", "perfetto"]:
    if os.environ.get("FAKE_PERFETTO_FAIL") == "1":
        print("trace setup failed", file=sys.stderr)
        raise SystemExit(1)
    (root / "device-trace").write_bytes(b"PERFETTO-TRACE-DATA" * 64)
    raise SystemExit(0)
if args and args[0] == "pull":
    if args[1].endswith("borderlands.toml"):
        shutil.copyfile(root / "borderlands.toml", args[2])
    else:
        shutil.copyfile(root / "device-trace", args[2])
    raise SystemExit(0)
raise SystemExit(2)
'''


class MenuProfileParserTests(unittest.TestCase):
    def test_cvar_override_requires_a_name_and_value(self):
        self.assertIsNone(validate_override(None, None))
        self.assertEqual(validate_override("bl_workqueue_kick", "false"),
                         ("bl_workqueue_kick", "false"))
        with self.assertRaises(ValueError):
            validate_override("bl_workqueue_kick", None)
        with self.assertRaises(ValueError):
            validate_override(None, "false")

    def test_perfetto_config_uses_requested_duration_and_app(self):
        config = build_perfetto_config(35000, "com.borderlands.recomp")
        self.assertIn("duration_ms: 35000", config)
        self.assertIn('target_cmdline: "com.borderlands.recomp"', config)
        self.assertIn('process_cmdline: "com.borderlands.recomp"', config)
        for source in (
            "linux.ftrace", "linux.process_stats", "linux.sys_stats", "linux.perf",
            "android.heapprofd", "android.gpu.memory",
            "android.surfaceflinger.frametimeline",
        ):
            self.assertIn(f'name: "{source}"', config)
        self.assertNotIn("/" + "home/", config)
        self.assertNotIn("/tmp/", config)
        self.assertNotIn("cpuidle_period_ms", config)

    def test_sample_parser_extracts_memory_cpu_gpu_and_thermal(self):
        sample = parse_sample_text(SAMPLE_TEXT)
        self.assertEqual(sample["status"]["VmRSS"], 200000)
        self.assertEqual(sample["smaps"]["Pss"], 180000)
        self.assertEqual(sample["threads"][0]["name"], "rex.main")
        self.assertEqual(sample["threads"][0]["utime"], 100)
        self.assertEqual(sample["gpu"]["/sys/class/kgsl/kgsl-3d0/gpuclk"], 600000000)
        self.assertEqual(sample["thermal"][0]["temp_c"], 31.0)
        self.assertEqual(sample["battery"]["temperature"], 260.0)

    def test_fps_parser_honors_capture_window(self):
        start = datetime.fromisoformat("2026-11-25 17:00:00.000")
        end = datetime.fromisoformat("2026-11-25 17:00:08.000")
        rows = parse_fps_log(FPS_LOG, start, end)
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[1]["fps"], 12.0)
        self.assertEqual(rows[1]["command_cpu_ms"], 19.0)

    def test_slow_samples_skip_missed_slots_without_losing_final_boundary(self):
        self.assertEqual(next_sample_target(0.0, 5.0, 30.0, 10.0), 15.0)
        self.assertEqual(next_sample_target(15.0, 5.0, 30.0, 25.0), 30.0)
        self.assertEqual(next_sample_target(0.0, 5.0, 30.0, 0.0), 5.0)
        self.assertEqual(next_sample_target(25.0, 5.0, 30.0, 25.0), 30.0)

    def test_cpu_deltas_use_thread_and_system_counters(self):
        first = parse_sample_text(SAMPLE_TEXT)
        first["elapsed_s"] = 0.0
        second_text = SAMPLE_TEXT.replace("10 100 20", "10 150 20").replace(
            "10 50 10", "10 70 10"
        ).replace("cpu 100 0 50 800", "cpu 150 0 50 800").replace(
            "cpu0 100 0 50 800", "cpu0 150 0 50 800"
        )
        second = parse_sample_text(second_text)
        second["elapsed_s"] = 5.0
        rows = compute_cpu_deltas([first, second])
        self.assertEqual(len(rows), 1)
        self.assertAlmostEqual(rows[0]["process_cpu_ms"], 700.0)
        self.assertAlmostEqual(rows[0]["process_one_core_pct"], 14.0)
        self.assertAlmostEqual(rows[0]["system_busy_pct"], 100.0)
        self.assertEqual(rows[0]["top_threads"][0]["name"], "rex.main")

    def test_android_dump_parsers(self):
        mem = parse_meminfo(MEMINFO_TEXT)
        self.assertEqual(mem["total_pss_kb"], 500000)
        self.assertEqual(mem["app_summary"]["Graphics"]["pss_kb"], 300000)
        gfx = parse_gfxinfo(GFXINFO_TEXT)
        self.assertEqual(gfx["frames"], 120)
        self.assertEqual(gfx["p99_ms"], 60)
        self.assertEqual(gfx["graphic_buffer_kb"], 126800.0)
        gpu = parse_gpu_service(GPU_SERVICE_TEXT, 13930)
        self.assertEqual(gpu, 1252634624)


class MenuProfileCaptureTests(unittest.TestCase):
    def test_capture_without_override_keeps_already_running_session(self):
        with tempfile.TemporaryDirectory(prefix="menu-profile-capture-") as temporary:
            root = Path(temporary)
            out = root / "run"
            original = "gpu_command_wait_untimed = false\n"
            config_path = root / "original.toml"
            config_path.write_text(original)
            expected_hash = menu_profile_module.sha256_file(config_path)
            state = {"running": True, "config": original, "calls": []}

            args = mock.Mock()
            args.out = str(out)
            args.duration = 5.0
            args.sample_interval = 5.0
            args.menu_timeout = 15.0
            args.title_watch_seconds = 240.0
            args.cvar = None
            args.value = None
            args.serial = "30c1f958"
            args.adb = "adb"
            args.package = "com.borderlands.recomp"
            args.toml = (
                "/sdcard/Android/data/com.borderlands.recomp/files/home"
                "/borderlands.toml"
            )

            def fake_pidof(_args):
                return "13930" if state["running"] else ""

            def fake_run_adb(_args, *command, timeout=30.0, check=True):
                state["calls"].append(" ".join(command))
                if command and command[0] == "push":
                    source = Path(command[1])
                    if len(command) >= 3 and command[2] == args.toml:
                        state["config"] = source.read_text()
                if command and command[0] == "pull":
                    destination = Path(command[2])
                    if command[1] == args.toml:
                        destination.write_text(state["config"])
                    else:
                        destination.write_bytes(b"PERFETTO-TRACE-DATA" * 64)
                if command[:2] == ("shell", "am") and command[2:3] == ("force-stop",):
                    state["running"] = False
                stdout = ""
                if command[:2] == ("shell", "date"):
                    stdout = "2026-11-25 17:00:00.000\n"
                return subprocess.CompletedProcess(list(command), 0, stdout, "")

            def fake_sample(_args, _out, index, elapsed, pid, heavy):
                return {"index": index, "elapsed_s": elapsed, "pid": pid,
                        "telemetry_file": str(_out / "telemetry" / f"sample_{index:02d}.txt")}

            def fake_dump(_args, run, name, command, optional=False):
                (run / name).write_text("fake\n")

            def fake_screencap(_args, path):
                path.write_bytes(b"fake-png")

            class FakePerfetto:
                def poll(self):
                    return None

                def wait(self, timeout=None):
                    return 0

            with mock.patch.multiple(
                menu_profile_module,
                preflight=mock.Mock(return_value={
                    "ok": True, "toml_sha256": expected_hash,
                    "gpu_command_wait_untimed": False, "perf_baseline": False,
                }),
                pidof=fake_pidof,
                run_adb=fake_run_adb,
                _verify_menu=mock.Mock(return_value=[{"state": "main_menu"}] * 2),
                _sample=fake_sample,
                _dump=fake_dump,
                _screencap=fake_screencap,
                _observe_menu=mock.Mock(return_value={"state": "main_menu", "features": {}}),
            ), mock.patch.object(
                menu_profile_module.subprocess, "Popen", return_value=FakePerfetto()
            ), mock.patch.object(
                menu_profile_module.subprocess, "run",
                return_value=subprocess.CompletedProcess([], 0, b"", b""),
            ), mock.patch.object(menu_profile_module.time, "sleep"), redirect_stdout(io.StringIO()):
                returncode = menu_profile_module.capture(args)

            result = json.loads((out / "capture_result.json").read_text())
            self.assertEqual(returncode, 0, result)
            self.assertEqual(result["trace"]["status"], "captured")
            self.assertEqual(len(result["samples"]), 2)
            self.assertEqual(result["pid"], "13930")
            self.assertFalse(result["cold_boot"]["forced_stop"])
            self.assertTrue(result["cold_boot"]["menu_verified"])
            self.assertEqual(result["cleanup"], {})


class MenuProfileColdBootTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="menu-profile-coldboot-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.out = self.root / "run"
        self.original = "gpu_command_wait_untimed = false\n"
        self.config_path = self.root / "original.toml"
        self.config_path.write_text(self.original)
        self.original_hash = menu_profile_module.sha256_file(self.config_path)
        self.state = {
            "running": False,
            "config": self.original,
            "calls": [],
            "config_applied": False,
            "cold_start": False,
            "title_watch_seen": None,
            "menu_verified": False,
            "restored_config": None,
        }
        self.args = mock.Mock()
        self.args.out = str(self.out)
        self.args.duration = 5.0
        self.args.sample_interval = 5.0
        self.args.menu_timeout = 15.0
        self.args.title_watch_seconds = 240.0
        self.args.cvar = "bl_d3d9_ring_poll_yield"
        self.args.value = "true"
        self.args.serial = "30c1f958"
        self.args.adb = "adb"
        self.args.package = "com.borderlands.recomp"
        self.args.toml = (
            "/sdcard/Android/data/com.borderlands.recomp/files/home"
            "/borderlands.toml"
        )

    def _fake_pidof(self, _args):
        return "13930" if self.state["running"] else ""

    def _fake_run_adb(self, _args, *command, timeout=30.0, check=True):
        state = self.state
        state["calls"].append(" ".join(command))
        stdout = ""
        if command and command[0] == "get-state":
            stdout = "device\n"
        elif command[:2] == ("shell", "date"):
            stdout = "2026-11-25 17:00:00.000\n"
        if command and command[0] == "push" and len(command) >= 3:
            if command[2] == self.args.toml:
                source = Path(command[1])
                if source.is_file():
                    state["config"] = source.read_text()
                    if source.name == "config.effective.toml":
                        state["config_applied"] = True
                        state["config_write_index"] = len(state["calls"]) - 1
                    if source.name == "config.before.toml":
                        state["restored_config"] = source.read_text()
        if command and command[0] == "pull":
            destination = Path(command[2])
            if command[1] == self.args.toml:
                destination.write_text(state["config"])
            else:
                destination.write_bytes(b"PERFETTO-TRACE-DATA" * 64)
        if command[:2] == ("shell", "am") and command[2:3] == ("force-stop",):
            state["running"] = False
        if command[:2] == ("shell", "am") and command[2:3] == ("start",):
            state["running"] = True
            state["cold_start"] = True
            state["am_start_index"] = len(state["calls"]) - 1
        return subprocess.CompletedProcess(list(command), 0, stdout, "")

    def _fake_subprocess_run(self, command, **kwargs):
        state = self.state
        text = " ".join(str(part) for part in command)
        if "title_watch.py" in text:
            state["title_watch_seen"] = state["config_applied"]
            state["title_watch_index"] = len(state["calls"])
            state["calls"].append("title_watch.py")
            return subprocess.CompletedProcess(command, 0, "", "")
        if "logcat" in text:
            return subprocess.CompletedProcess(command, 0, b"", b"")
        return subprocess.CompletedProcess(command, 0, b"", b"")

    def _fake_screencap(self, _args, path):
        self.state["menu_verified"] = True
        if "screencap_index" not in self.state:
            self.state["screencap_index"] = len(self.state["calls"])
        path.write_bytes(b"fake-png")

    def test_override_push_precedes_cold_boot_and_menu_verification(self):
        def fake_sample(_args, _out, index, elapsed, pid, heavy):
            return {"index": index, "elapsed_s": elapsed, "pid": pid,
                    "telemetry_file": str(_out / "telemetry" / f"sample_{index:02d}.txt")}

        def fake_dump(_args, run, name, command, optional=False):
            (run / name).write_text("fake\n")

        def fake_observe_menu(path):
            return {"state": "main_menu", "features": {}}

        class FakePerfetto:
            def poll(self):
                return None

            def wait(self, timeout=None):
                return 0

        with mock.patch.multiple(
            menu_profile_module,
            pidof=self._fake_pidof,
            run_adb=self._fake_run_adb,
            _screencap=self._fake_screencap,
            _sample=fake_sample,
            _dump=fake_dump,
            _observe_menu=fake_observe_menu,
        ), mock.patch.object(
            menu_profile_module.subprocess, "run", side_effect=self._fake_subprocess_run
        ), mock.patch.object(
            menu_profile_module.subprocess, "Popen", return_value=FakePerfetto()
        ), mock.patch.object(menu_profile_module.time, "sleep"), redirect_stdout(io.StringIO()):
            returncode = menu_profile_module.capture(self.args)

        state = self.state
        result = json.loads((self.out / "capture_result.json").read_text())
        self.assertEqual(returncode, 0, result)
        self.assertTrue(state["config_applied"])
        self.assertTrue(state["cold_start"])
        self.assertTrue(state["title_watch_seen"])
        self.assertTrue(state["menu_verified"])
        self.assertLess(state["config_write_index"], state["am_start_index"])
        self.assertLess(state["am_start_index"], state["title_watch_index"])
        self.assertLess(state["title_watch_index"], state["screencap_index"])

        result = json.loads((self.out / "capture_result.json").read_text())
        self.assertEqual(result["pid"], "13930")
        self.assertEqual(result["override"], {
            "cvar": "bl_d3d9_ring_poll_yield", "value": "true",
        })
        self.assertTrue(result["cold_boot"]["menu_verified"])
        self.assertTrue(result["cleanup"]["app_stopped"])
        self.assertTrue(result["cleanup"]["config_restore_ok"])
        self.assertEqual(state["config"], self.original)
        self.assertEqual(state["restored_config"], self.original)
        effective = (self.out / "config.effective.toml").read_text()
        self.assertIn("bl_d3d9_ring_poll_yield = true", effective)
        self.assertEqual((self.out / "config.device.toml").read_text(), effective)
        self.assertTrue((self.out / "title_watch.log").is_file())

    def test_menu_verification_failure_restores_override_and_stops_app(self):
        def fake_sample(_args, _out, index, elapsed, pid, heavy):
            return {"index": index, "elapsed_s": elapsed, "pid": pid,
                    "telemetry_file": str(_out / "telemetry" / f"sample_{index:02d}.txt")}

        def fake_dump(_args, run, name, command, optional=False):
            (run / name).write_text("fake\n")

        def fail_menu(path):
            raise RuntimeError("menu verification failed")

        class FakePerfetto:
            def poll(self):
                return None

            def wait(self, timeout=None):
                return 0

        with mock.patch.multiple(
            menu_profile_module,
            pidof=self._fake_pidof,
            run_adb=self._fake_run_adb,
            _screencap=self._fake_screencap,
            _sample=fake_sample,
            _dump=fake_dump,
            _observe_menu=fail_menu,
        ), mock.patch.object(
            menu_profile_module.subprocess, "run", side_effect=self._fake_subprocess_run
        ), mock.patch.object(
            menu_profile_module.subprocess, "Popen", return_value=FakePerfetto()
        ), mock.patch.object(menu_profile_module.time, "sleep"), redirect_stdout(io.StringIO()):
            returncode = menu_profile_module.capture(self.args)

        result = json.loads((self.out / "capture_result.json").read_text())
        self.assertEqual(returncode, 2)
        self.assertIn("menu verification failed", result["error"])
        self.assertTrue(result["cleanup"]["config_restore_ok"])
        self.assertTrue(result["cleanup"]["app_stopped"])
        self.assertEqual(self.state["config"], self.original)
        self.assertEqual(self.state["restored_config"], self.original)


class MenuProfileSummaryTests(unittest.TestCase):
    def test_summary_builds_from_capture_artifacts(self):
        with tempfile.TemporaryDirectory(prefix="menu-profile-summary-") as temporary:
            run = Path(temporary)
            (run / "telemetry").mkdir()
            no_smaps = SAMPLE_TEXT.replace("Pss: 180000 kB\n", "")
            (run / "telemetry" / "sample_00.txt").write_text(no_smaps)
            (run / "telemetry" / "sample_01.txt").write_text(no_smaps)
            (run / "pre_meminfo.txt").write_text(MEMINFO_TEXT)
            (run / "meminfo_01.txt").write_text(MEMINFO_TEXT)
            (run / "pre_gfxinfo.txt").write_text(GFXINFO_TEXT)
            (run / "gfxinfo_01.txt").write_text(GFXINFO_TEXT)
            (run / "pre_gpu_service.txt").write_text(GPU_SERVICE_TEXT)
            (run / "post_gpu_service.txt").write_text(GPU_SERVICE_TEXT)
            (run / "logcat.txt").write_text(FPS_LOG)
            capture = {
                "pid": "13930", "package": "com.borderlands.recomp",
                "duration_s": 5.0, "sample_interval_s": 5.0,
                "config_before_sha256": "a" * 64,
                "samples": [
                    {"index": 0, "elapsed_s": 0.0, "unix_s": 1.0, "pid": "13930"},
                    {"index": 1, "elapsed_s": 5.0, "unix_s": 6.0, "pid": "13930"},
                ],
                "menu_observations": [{"state": "main_menu"}, {"state": "main_menu"}],
                "menu_after": {"state": "main_menu"},
                "trace": {
                    "status": "captured", "bytes": 4096,
                    "device_start_date": "2026-11-25 17:00:00.000",
                    "device_end_date": "2026-11-25 17:00:08.000",
                },
                "cleanup": {"config_restore_ok": True, "app_stopped": True},
            }
            (run / "capture_result.json").write_text(json.dumps(capture))
            summary = build_summary(run)
            self.assertEqual(summary["memory"]["smaps_rollup_kb"]["Pss"]["first_kb"], 500000)
            self.assertEqual(summary["memory"]["smaps_rollup_kb"]["Pss"]["source"], "dumpsys meminfo")
            self.assertEqual(summary["graphics"]["fps_mean"], 11.0)
            self.assertFalse(any(row["severity"] == "high" for row in summary["findings"]))
            self.assertIn("Android MAIN MENU profile", render_markdown(summary))


class MenuProfilePreflightTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="menu-profile-test-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.device = self.root / "device"
        self.device.mkdir()
        (self.device / "borderlands.toml").write_text("gpu_command_wait_untimed = false\n")
        self.bin = self.root / "bin"
        self.bin.mkdir()
        adb = self.bin / "adb"
        adb.write_text(FAKE_ADB)
        adb.chmod(adb.stat().st_mode | stat.S_IXUSR)
        self.env = os.environ.copy()
        self.env.update({
            "PATH": str(self.bin) + os.pathsep + self.env["PATH"],
            "FAKE_DEVICE_ROOT": str(self.device),
        })

    def run_preflight(self, extra_env=None):
        env = self.env.copy()
        if extra_env:
            env.update(extra_env)
        args = mock.Mock()
        args.serial = "30c1f958"
        args.package = "com.borderlands.recomp"
        args.adb = "adb"
        args.toml = (
            "/sdcard/Android/data/com.borderlands.recomp/files/home"
            "/borderlands.toml"
        )
        with mock.patch.dict(os.environ, env, clear=True):
            return preflight(args)

    def test_preflight_traces_without_booting_app(self):
        result = self.run_preflight()
        self.assertTrue(result["ok"], result)
        self.assertGreater(result["trace_bytes"], 0)
        calls = (self.device / "calls.txt").read_text()
        self.assertIn("shell perfetto --txt -c /data/misc/perfetto-configs/", calls)
        self.assertNotIn("am start", calls)
        self.assertNotIn("force-stop", calls)

    def test_preflight_reports_trace_setup_failure(self):
        result = self.run_preflight({"FAKE_PERFETTO_FAIL": "1"})
        self.assertFalse(result["ok"])
        self.assertIn("trace setup failed", result["error"])


if __name__ == "__main__":
    unittest.main()
