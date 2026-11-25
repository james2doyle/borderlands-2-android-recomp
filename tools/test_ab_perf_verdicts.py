#!/usr/bin/env python3
"""Offline tests for A/B performance and cross-arm image verdicts."""

import json
from pathlib import Path
import tempfile
import unittest

from PIL import Image, ImageDraw

from ab_perf_verdicts import (
    compare_images,
    evaluate_campaign,
    paired_metric,
    parse_fps_log,
    read_run_performance,
)


FPS_LINES = """\
11-24 18:00:00.000  100  200 I fps: 99.9 (10 frames in 0.1 s, 1000.0 ms average, worst 1000.0 ms, CPU do processador de comandos 900.0 ms por quadro)
11-24 18:00:05.000  100  200 I [borderlands][state] hud_ready hud=408B0600
11-24 18:00:10.000  100  200 I fps: 50.0 (250 frames in 5.0 s, 20.0 ms average, worst 30.0 ms, CPU do processador de comandos 8.0 ms por quadro)
11-24 18:00:15.000  100  200 I fps: 40.0 (200 frames in 5.0 s, 25.0 ms average, worst 35.0 ms, CPU do processador de comandos 10.0 ms por quadro)
11-24 18:00:20.000  100  200 I fps: 50.0 (250 frames in 5.0 s, 20.0 ms average, worst 28.0 ms, CPU do processador de comandos 6.0 ms por quadro)
"""


class PerformanceVerdictTests(unittest.TestCase):
    def test_fps_parser_uses_post_hud_samples_and_skips_warmup(self):
        result = parse_fps_log(FPS_LINES, warmup_samples=1)
        self.assertEqual(result["status"], "ok")
        self.assertEqual(result["sample_count"], 2)
        self.assertEqual(result["frames"], 450)
        self.assertEqual(result["seconds"], 10.0)
        self.assertAlmostEqual(result["fps"], 45.0)
        self.assertAlmostEqual(result["mean_frame_ms"], 1000.0 / 45.0)
        self.assertAlmostEqual(result["mean_command_cpu_ms"], 3500.0 / 450.0)
        self.assertEqual(result["max_window_worst_ms"], 35.0)

    def test_fps_parser_requires_hud_marker_and_enough_samples(self):
        self.assertEqual(parse_fps_log("fps: 50.0 (250 frames in 5.0 s, 20.0 ms average, worst 30.0 ms, CPU do processador de comandos 8.0 ms por quadro)\n")["status"],
                         "inconclusive")
        marker = "[borderlands][state] hud_ready\n"
        one = "fps: 50.0 (250 frames in 5.0 s, 20.0 ms average, worst 30.0 ms, CPU do processador de comandos 8.0 ms por quadro)\n"
        self.assertEqual(parse_fps_log(marker + one, warmup_samples=0)["status"], "inconclusive")

    def test_zero_duration_fps_sample_is_ignored(self):
        text = ("[borderlands][state] hud_ready\n"
                "fps: 0.0 (0 frames in 0.0 s, 0.0 ms average, worst 0.0 ms, CPU do processador de comandos 0.0 ms por quadro)\n"
                "fps: 50.0 (250 frames in 5.0 s, 20.0 ms average, worst 30.0 ms, CPU do processador de comandos 8.0 ms por quadro)\n"
                "fps: 50.0 (250 frames in 5.0 s, 20.0 ms average, worst 30.0 ms, CPU do processador de comandos 8.0 ms por quadro)\n")
        result = parse_fps_log(text, warmup_samples=0)
        self.assertEqual(result["status"], "ok")
        self.assertEqual(result["sample_count"], 2)

    def test_read_run_performance_uses_manifest_logs_only(self):
        with tempfile.TemporaryDirectory() as temporary:
            run = Path(temporary)
            logs = run / "logs"
            logs.mkdir()
            (logs / "manifest.json").write_text(json.dumps({
                "stems": [{"output": "current.log"}],
            }), encoding="utf-8")
            (logs / "current.log").write_text(FPS_LINES, encoding="utf-8")
            (logs / "stale.log").write_text(FPS_LINES.replace("40.0", "1.0"),
                                             encoding="utf-8")
            result = read_run_performance(run, warmup_samples=1)
            self.assertEqual(result["status"], "ok")
            self.assertEqual(result["sample_count"], 2)

    def test_paired_metric_compares_within_pairs_not_role_averages(self):
        pairs = [
            {"pair": 1, "control": {"frame": 10.0}, "treatment": {"frame": 10.5}},
            {"pair": 2, "control": {"frame": 100.0}, "treatment": {"frame": 90.0}},
        ]
        result = paired_metric(pairs, "frame", guardrail_pct=5.0)
        self.assertEqual(result["status"], "no_regression")
        self.assertEqual(result["deltas_pct"], [5.0, -10.0])
        self.assertEqual(result["median_delta_pct"], -2.5)

    def test_paired_metric_guardrails_and_missing_data(self):
        pairs = [
            {"pair": 1, "control": {"frame": 10.0}, "treatment": {"frame": 10.6}},
            {"pair": 2, "control": {"frame": 10.0}, "treatment": {"frame": 10.6}},
        ]
        self.assertEqual(paired_metric(pairs, "frame", 5.0)["status"], "regressed")
        pairs[1]["treatment"]["frame"] = None
        self.assertEqual(paired_metric(pairs, "frame", 5.0)["status"], "inconclusive")


class ImageVerdictTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)

    def tearDown(self):
        self.temporary.cleanup()

    def image(self, name, color, width=64, height=64):
        path = self.root / name
        Image.new("RGB", (width, height), color).save(path)
        return path

    def test_identical_images_pass(self):
        control = self.image("control.png", (20, 40, 60))
        treatment = self.image("treatment.png", (20, 40, 60))
        result = compare_images(control, treatment)
        self.assertEqual(result["status"], "pass")
        self.assertEqual(result["mean_absolute_error"], 0.0)
        self.assertEqual(result["dhash_distance"], 0)

    def test_large_visual_change_fails(self):
        control = self.image("control.png", (0, 0, 0))
        treatment = self.image("treatment.png", (255, 255, 255))
        result = compare_images(control, treatment)
        self.assertEqual(result["status"], "fail")
        self.assertGreaterEqual(result["mean_absolute_error"], 200.0)

    def test_size_mismatch_is_not_an_image_pass(self):
        control = self.image("control.png", (0, 0, 0))
        treatment = self.image("treatment.png", (0, 0, 0), width=65)
        result = compare_images(control, treatment)
        self.assertEqual(result["status"], "fail")
        self.assertIn("dimensions", result["reason"])

    def test_missing_image_is_inconclusive(self):
        control = self.image("control.png", (0, 0, 0))
        result = compare_images(control, self.root / "missing.png")
        self.assertEqual(result["status"], "inconclusive")


class CampaignVerdictTests(unittest.TestCase):
    def records(self, frame=20.0, cpu=8.0, classification="passed"):
        records = []
        for pair, roles in ((1, ("control", "treatment")),
                            (2, ("treatment", "control"))):
            for role in roles:
                value = frame if role == "control" else frame
                records.append({
                    "pair": pair,
                    "role": role,
                    "classification": classification,
                    "performance": {
                        "status": "ok",
                        "mean_frame_ms": value,
                        "mean_command_cpu_ms": cpu,
                        "max_window_worst_ms": 30.0,
                    },
                })
        return records

    def test_campaign_passes_only_with_correctness_metrics_and_images(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            records = self.records()
            for record in records:
                run = root / "pair_{}".format(record["pair"]) / record["role"]
                run.mkdir(parents=True)
                Image.new("RGB", (64, 64), (10, 20, 30)).save(run / "confirm_char.png")
                record["run_dir"] = str(run)
            result = evaluate_campaign(records, target="gameplay-hud", config_ok=True)
            self.assertEqual(result["screen"]["status"], "pass")
            self.assertEqual(result["screen"]["recommendation"], "keep_default_off")

    def test_animated_gameplay_frame_is_diagnostic_not_a_hard_gate(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            records = self.records()
            for index, record in enumerate(records):
                run = root / "pair_{}".format(record["pair"]) / record["role"]
                run.mkdir(parents=True)
                Image.new("RGB", (64, 64), (10, 20, 30)).save(run / "confirm_char.png")
                color = (10, 20, 30) if record["role"] == "control" else (30, 40, 50)
                Image.new("RGB", (64, 64), color).save(run / "gp_150s.png")
                record["run_dir"] = str(run)
            policy = {
                "required_by_target": {"gameplay-hud": ["confirm_char.png"]},
                "diagnostic_by_target": {"gameplay-hud": ["gp_150s.png"]},
            }
            result = evaluate_campaign(records, target="gameplay-hud", config_ok=True,
                                       image_policy=policy)
            self.assertEqual(result["images"]["status"], "pass")
            self.assertEqual(result["images"]["diagnostics"][0]["status"], "fail")
            self.assertEqual(result["screen"]["status"], "pass")

    def test_correctness_failure_rejects_even_when_metrics_are_good(self):
        result = evaluate_campaign(self.records(classification="crash"),
                                   target="gameplay-hud", config_ok=True)
        self.assertEqual(result["screen"]["status"], "reject")
        self.assertEqual(result["screen"]["recommendation"], "reject")

    def test_performance_regression_rejects(self):
        records = self.records()
        for record in records:
            if record["role"] == "treatment":
                record["performance"]["mean_frame_ms"] = 24.0
        result = evaluate_campaign(records, target="gameplay-hud", config_ok=True)
        self.assertEqual(result["performance"]["status"], "regressed")
        self.assertEqual(result["screen"]["status"], "reject")

    def test_incomplete_campaign_is_inconclusive_not_an_experiment_rejection(self):
        records = self.records()[:3]
        result = evaluate_campaign(records, target="gameplay-hud", config_ok=True)
        self.assertEqual(result["correctness"]["status"], "inconclusive")
        self.assertEqual(result["screen"]["status"], "inconclusive")

    def test_missing_images_or_metrics_are_inconclusive(self):
        result = evaluate_campaign(self.records(), target="gameplay-hud", config_ok=True)
        self.assertEqual(result["images"]["status"], "inconclusive")
        self.assertEqual(result["screen"]["status"], "inconclusive")
        records = self.records()
        for record in records:
            record["performance"] = {"status": "inconclusive"}
        result = evaluate_campaign(records, target="gameplay-hud", config_ok=True)
        self.assertEqual(result["performance"]["status"], "inconclusive")
        self.assertEqual(result["screen"]["status"], "inconclusive")


if __name__ == "__main__":
    unittest.main()
