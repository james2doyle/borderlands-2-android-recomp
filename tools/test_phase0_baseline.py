#!/usr/bin/env python3
"""Offline tests for Phase 0 baseline log and framestats parsing."""

import json
from pathlib import Path
import tempfile
import unittest

from phase0_baseline import (
    build_report,
    parse_audio,
    parse_framestats,
    parse_perf_baseline,
    summarize_perf_baseline,
)


BASELINE_LINE = (
    "[perf-baseline] interval_s=5 frames=300 vblanks=300 presents=300 "
    "frame_p50_ms=16.000 frame_p99_ms=20.000 frame_1pct_low_fps=50.000 "
    "descriptor_update_calls=1200 descriptor_writes=6000 texture_descriptor_writes=4000 "
    "sampler_descriptor_writes=1000 upload_system_bytes=30000 upload_float_bytes=90000 "
    "upload_bool_loop_bytes=60000 upload_fetch_bytes=120000 pipeline_creates=4 "
    "pipeline_creates_sync=1 pipeline_creates_async=3 shader_translations=2 "
    "shader_translations_gpu=1 shader_module_creates=2 no_fragment_color_pipelines=0 "
    "texture_evictions=3 texture_evicted_bytes=4096 shader_storage_records_loaded=100 "
    "pipeline_storage_records_loaded=999 shader_translations_needed=2 input_events=5 "
    "input_to_present_p50_ms=18.000 input_to_present_p99_ms=25.000 "
    "input_to_present_max_ms=30.000"
)


class BaselineParserTests(unittest.TestCase):
    def test_perf_baseline_key_values_and_per_frame_summary(self):
        samples = parse_perf_baseline(BASELINE_LINE)
        self.assertEqual(len(samples), 1)
        self.assertEqual(samples[0]["frames"], 300)
        summary = summarize_perf_baseline(samples)
        self.assertEqual(summary["frames"], 300)
        self.assertEqual(summary["descriptor_update_calls_per_frame"], 4.0)
        self.assertEqual(summary["texture_descriptor_writes_per_frame"], 4000.0 / 300.0)
        self.assertEqual(summary["upload_float_bytes_per_frame"], 300.0)
        self.assertEqual(summary["upload_bool_loop_bytes_per_frame"], 200.0)
        self.assertEqual(summary["upload_fetch_bytes_per_frame"], 400.0)
        self.assertEqual(summary["shader_storage_records_loaded"], 100)

    def test_startup_window_is_split_from_steady_state(self):
        startup = parse_perf_baseline(BASELINE_LINE.replace("frames=300", "frames=1"))[0]
        steady_line = BASELINE_LINE.replace("pipeline_creates=4", "pipeline_creates=0").replace(
            "shader_translations=2", "shader_translations=0").replace(
            "shader_module_creates=2", "shader_module_creates=0")
        steady = parse_perf_baseline(steady_line)[0]
        summary = summarize_perf_baseline([startup, steady])
        self.assertEqual(summary["startup_sample_count"], 1)
        self.assertEqual(summary["steady_state"]["frames"], 300)
        self.assertEqual(summary["steady_state"]["frame_p50_ms_median"], 16.0)

    def test_pipeline_preload_window_is_not_steady_state(self):
        preload = parse_perf_baseline(BASELINE_LINE)[0]
        steady_line = BASELINE_LINE.replace("pipeline_creates=4", "pipeline_creates=0").replace(
            "shader_translations=2", "shader_translations=0").replace(
            "shader_module_creates=2", "shader_module_creates=0")
        steady = parse_perf_baseline(steady_line)[0]
        summary = summarize_perf_baseline([preload, steady])
        self.assertEqual(summary["startup_sample_count"], 1)
        self.assertEqual(summary["steady_state"]["sample_count"], 1)
        self.assertEqual(summary["steady_state"]["pipeline_creates"], 0)

    def test_audio_parser_uses_existing_sdl_reports(self):
        text = (
            "[audio] audio endpoint 'Speaker': 2 ch, 48000 Hz, format 0x0001; submitting 2 ch; 2048 frames per device buffer\n"
            "[audio] SDL en 10 s: 100 tramas con datos y 2 de silencio por falta de tramas; 480 llamadas (hueco maximo 42.5 ms, hasta 2048 tramas de una vez)\n"
            "[audio] produccion en 10 s: bomba 100 liberaciones (3 rechazadas, semaforo lleno; retraso maximo 12.0 ms), 90 callbacks del juego (5.0 ms, maximo 8.0 ms), 100 tramas entregadas (hueco maximo 9.5 ms)\n"
        )
        result = parse_audio(text)
        self.assertEqual(result["device_buffer_frames"], 2048)
        self.assertEqual(result["sdl_callback_max_gap_ms"], 42.5)
        self.assertEqual(result["silent_frames"], 2)
        self.assertEqual(result["pump_rejected"], 3)

    def test_framestats_input_to_present(self):
        text = """---PROFILEDATA---
Flags,FrameTimelineVsyncId,IntendedVsync,Vsync,InputEventId,HandleInputStart,AnimationStart,PerformTraversalsStart,DrawStart,FrameDeadline,FrameInterval,FrameStartTime,SyncQueued,SyncStart,IssueDrawCommandsStart,SwapBuffers,FrameCompleted,DequeueBufferDuration,QueueBufferDuration,GpuCompleted,SwapBuffersCompleted,DisplayPresentTime,CommandSubmissionCompleted,
1,1,1000,1000,7,2000000,2001000,2002000,2003000,3000000,16666,1000,2100000,2200000,2300000,2400000,2500000,1,1,2400000,2450000,20000000,2400000,
0,2,2000,2000,0,0,0,0,0,4000000,16666,1000,0,0,0,0,0,1,1,0,0,0,0,
---PROFILEDATA---
"""
        result = parse_framestats(text)
        self.assertEqual(result["count"], 1)
        self.assertAlmostEqual(result["p50_ms"], 18.0)
        self.assertAlmostEqual(result["max_ms"], 18.0)

    def test_build_report_records_input_probes_and_raw_samples(self):
        with tempfile.TemporaryDirectory() as temporary:
            run = Path(temporary)
            logs = run / "logs"
            logs.mkdir()
            (logs / "manifest.json").write_text(json.dumps({
                "stems": [{"output": "current.log"}],
            }), encoding="utf-8")
            (logs / "current.log").write_text(BASELINE_LINE + "\n", encoding="utf-8")
            (run / "run_result.json").write_text(json.dumps({"status": "passed"}),
                                                 encoding="utf-8")
            (run / "class_result.json").write_text(json.dumps({
                "events": [{"event": "probe_input", "pose": "main_menu"}],
            }), encoding="utf-8")
            (run / "final_result.json").write_text(json.dumps({
                "events": [{"event": "probe_input", "pose": "gameplay_hud"}],
            }), encoding="utf-8")
            report = build_report(run)
            self.assertEqual(report["input_probes"], ["main_menu", "gameplay_hud"])
            self.assertEqual(report["input_to_present"]["source"], "perf_baseline")
            self.assertEqual(report["input_to_present"]["input_events"], 5)
            self.assertEqual(len(report["baseline_samples"]), 1)
            self.assertEqual(report["baseline_samples"][0]["frames"], 300)

    def test_build_report_reads_only_manifest_logs(self):
        with tempfile.TemporaryDirectory() as temporary:
            run = Path(temporary)
            logs = run / "logs"
            logs.mkdir()
            (logs / "manifest.json").write_text(json.dumps({
                "stems": [{"output": "current.log"}],
            }), encoding="utf-8")
            (logs / "current.log").write_text(BASELINE_LINE + "\n", encoding="utf-8")
            (logs / "stale.log").write_text(BASELINE_LINE.replace("frames=300", "frames=1") + "\n",
                                             encoding="utf-8")
            (run / "run_result.json").write_text(json.dumps({
                "status": "passed", "milestones": ["gameplay_hud"],
            }), encoding="utf-8")
            report = build_report(run)
            self.assertEqual(report["run"]["status"], "passed")
            self.assertEqual(report["baseline"]["frames"], 300)


if __name__ == "__main__":
    unittest.main()
