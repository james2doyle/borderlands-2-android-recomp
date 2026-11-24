#!/usr/bin/env python3
"""Offline tests for pipeline-pressure A/B log summarization."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from summarize_pipeline_pressure import (  # noqa: E402
    PressureStats,
    parse_pressure_log,
    summarize_campaign,
)


class PipelinePressureSummaryTests(unittest.TestCase):
    def test_parse_pressure_metrics_and_device_loss(self) -> None:
        text = "\n".join([
            "[pipeline-pressure] configured_threads=-1 effective_threads=6 logical_cpus=8",
            "[pipeline-pressure] stored_pipelines=120 created=120 threads=6 elapsed_ms=450.50",
            "[pipeline-pressure] queued vs=1111111111111111 ps=2222222222222222 depth=4 busy=3",
            "[pipeline-pressure] compiled thread=2 vs=1111111111111111 ps=2222222222222222 elapsed_ms=12.25 created=true depth_after_pop=2",
            "VK_ERROR_DEVICE_LOST",
            "",
        ])

        stats = parse_pressure_log(text)

        self.assertIsInstance(stats, PressureStats)
        self.assertEqual(stats.configured_threads, -1)
        self.assertEqual(stats.effective_threads, 6)
        self.assertEqual(stats.logical_cpus, 8)
        self.assertEqual(stats.stored_pipelines, 120)
        self.assertEqual(stats.stored_created, 120)
        self.assertEqual(stats.stored_threads, 6)
        self.assertAlmostEqual(stats.stored_elapsed_ms, 450.50)
        self.assertEqual(stats.queued_samples, 1)
        self.assertEqual(stats.max_queue_depth, 4)
        self.assertEqual(stats.max_busy_threads, 3)
        self.assertEqual(stats.compiled_samples, 1)
        self.assertAlmostEqual(stats.max_compile_ms, 12.25)
        self.assertEqual(stats.compile_threads, {2})
        self.assertEqual(stats.device_lost_lines, 1)

    def test_duplicate_lines_are_counted_once(self) -> None:
        line = "[pipeline-pressure] queued vs=1111111111111111 ps=2222222222222222 depth=4 busy=3"
        stats = parse_pressure_log(line + "\n" + line + "\n")
        self.assertEqual(stats.queued_samples, 1)

    def test_campaign_groups_roles_and_preserves_classification(self) -> None:
        with tempfile.TemporaryDirectory(prefix="bl2-pressure-summary-") as temp:
            root = Path(temp)
            records = []
            for role, threads in (("control", -1), ("treatment", 1)):
                run_dir = root / "pair_001" / role
                logs = run_dir / "logs"
                logs.mkdir(parents=True)
                (logs / "borderlands.log").write_text(
                    f"[pipeline-pressure] configured_threads={threads} effective_threads={6 if threads < 0 else 1} logical_cpus=8\n"
                    f"[pipeline-pressure] stored_pipelines=10 created=10 threads={6 if threads < 0 else 1} elapsed_ms={100 if threads < 0 else 50}\n",
                    encoding="utf-8",
                )
                records.append({
                    "pair": 1,
                    "role": role,
                    "run_dir": str(run_dir.relative_to(root)),
                    "classification": "passed",
                })
            (root / "summary.json").write_text(json.dumps({"records": records}), encoding="utf-8")

            summary = summarize_campaign(root)

            self.assertEqual(summary["roles"]["control"]["runs"], 1)
            self.assertEqual(summary["roles"]["control"]["configured_threads"], [-1])
            self.assertEqual(summary["roles"]["control"]["stored_elapsed_ms"], [100.0])
            self.assertEqual(summary["roles"]["treatment"]["configured_threads"], [1])
            self.assertEqual(summary["roles"]["treatment"]["stored_elapsed_ms"], [50.0])
            self.assertEqual(summary["roles"]["treatment"]["classifications"], {"passed": 1})


if __name__ == "__main__":
    unittest.main()
