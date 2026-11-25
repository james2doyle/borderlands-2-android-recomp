#!/usr/bin/env python3
"""Summarize Android Phase 0 baseline evidence from a gameplay run directory."""

from __future__ import annotations

import argparse
import csv
import hashlib
import io
import json
from pathlib import Path
import re
import statistics
import sys
import tomllib

from run_log_verify import discover_logs
from summarize_pipeline_pressure import PressureStats, parse_pressure_log


COUNTER_FIELDS = (
    "frames", "vblanks", "presents", "descriptor_update_calls", "descriptor_writes",
    "texture_descriptor_writes", "sampler_descriptor_writes", "upload_system_bytes",
    "upload_float_bytes", "upload_bool_loop_bytes", "upload_fetch_bytes", "pipeline_creates",
    "pipeline_creates_sync", "pipeline_creates_async", "shader_translations",
    "shader_translations_gpu", "shader_module_creates", "no_fragment_color_pipelines",
    "texture_evictions", "texture_evicted_bytes", "input_events",
)
GAUGE_FIELDS = (
    "shader_storage_records_loaded", "pipeline_storage_records_loaded",
    "shader_translations_needed",
)
PER_FRAME_FIELDS = (
    "descriptor_update_calls", "descriptor_writes", "texture_descriptor_writes",
    "sampler_descriptor_writes", "upload_system_bytes", "upload_float_bytes",
    "upload_bool_loop_bytes", "upload_fetch_bytes",
)


def _number(value: str):
    try:
        return int(value)
    except ValueError:
        try:
            return float(value)
        except ValueError:
            return value


def parse_perf_baseline(text: str) -> list[dict]:
    samples = []
    for line in text.splitlines():
        if "[perf-baseline]" not in line:
            continue
        values = {key: _number(value) for key, value in
                  re.findall(r"([A-Za-z_][A-Za-z0-9_]*)=([^\s]+)", line)}
        timestamp = re.match(r"\[(\d{4}-\d{2}-\d{2} [^\]]+)\]", line)
        if timestamp:
            values["timestamp"] = timestamp.group(1)
        if "frames" in values and "presents" in values:
            samples.append(values)
    return samples


def _summarize_samples(samples: list[dict]) -> dict:
    summary = {field: 0 for field in COUNTER_FIELDS + GAUGE_FIELDS}
    for field in GAUGE_FIELDS:
        summary[field] = max((sample.get(field, 0) for sample in samples), default=0)
    for field in COUNTER_FIELDS:
        summary[field] = sum(sample.get(field, 0) for sample in samples)
    denominator = summary["presents"] or summary["frames"] or 0
    for field in PER_FRAME_FIELDS:
        summary[field + "_per_frame"] = summary[field] / denominator if denominator else 0.0
    summary["upload_total_bytes"] = sum(summary[field] for field in (
        "upload_system_bytes", "upload_float_bytes", "upload_bool_loop_bytes",
        "upload_fetch_bytes"))
    summary["upload_total_bytes_per_frame"] = (
        summary["upload_total_bytes"] / denominator if denominator else 0.0)
    for field in ("frame_p50_ms", "frame_p99_ms", "frame_1pct_low_fps",
                  "input_to_present_p50_ms", "input_to_present_p99_ms",
                  "input_to_present_max_ms"):
        values = [sample[field] for sample in samples if field in sample]
        summary[field + "_median"] = statistics.median(values) if values else 0.0
        summary[field + "_max"] = max(values, default=0.0)
    summary["frame_1pct_low_fps_min"] = min(
        (sample["frame_1pct_low_fps"] for sample in samples
         if sample.get("frame_1pct_low_fps", 0) > 0), default=0.0)
    summary["sample_count"] = len(samples)
    return summary


def summarize_perf_baseline(samples: list[dict]) -> dict:
    summary = _summarize_samples(samples)
    steady = [sample for sample in samples
              if sample.get("frames", 0) >= 10
              and sample.get("pipeline_creates", 0) == 0
              and sample.get("shader_translations", 0) == 0
              and sample.get("shader_module_creates", 0) == 0]
    summary["startup_sample_count"] = len(samples) - len(steady)
    summary["steady_state"] = _summarize_samples(steady)
    return summary


def parse_audio(text: str) -> dict:
    result = {
        "device_buffer_frames": 0,
        "sdl_callback_max_gap_ms": 0.0,
        "game_callback_max_gap_ms": 0.0,
        "silent_frames": 0,
        "pump_rejected": 0,
        "sdl_callbacks": 0,
        "game_callbacks": 0,
    }
    for line in text.splitlines():
        if "audio endpoint" in line:
            match = re.search(r"(\d+) frames per device buffer", line)
            if match:
                result["device_buffer_frames"] = int(match.group(1))
        if "SDL en 10 s:" in line:
            match = re.search(r"(\d+) tramas con datos y (\d+) de silencio", line)
            if match:
                result["silent_frames"] += int(match.group(2))
            match = re.search(r"(\d+) llamadas \(hueco maximo ([0-9.]+) ms", line)
            if match:
                result["sdl_callbacks"] += int(match.group(1))
                result["sdl_callback_max_gap_ms"] = max(
                    result["sdl_callback_max_gap_ms"], float(match.group(2)))
        if "produccion en 10 s:" in line:
            match = re.search(r"\((\d+) rechazadas", line)
            if match:
                result["pump_rejected"] += int(match.group(1))
            match = re.search(r"(\d+) callbacks del juego .*hueco maximo ([0-9.]+) ms", line)
            if match:
                result["game_callbacks"] += int(match.group(1))
                result["game_callback_max_gap_ms"] = max(
                    result["game_callback_max_gap_ms"], float(match.group(2)))
    return result


def parse_framestats(text: str) -> dict:
    if "---PROFILEDATA---" not in text:
        return {"count": 0, "p50_ms": 0.0, "p99_ms": 0.0, "max_ms": 0.0}
    profile = text.split("---PROFILEDATA---", 1)[1]
    lines = [line for line in profile.splitlines() if line.strip()]
    if not lines:
        return {"count": 0, "p50_ms": 0.0, "p99_ms": 0.0, "max_ms": 0.0}
    rows = csv.reader(io.StringIO("\n".join(lines)))
    header = next(rows)
    index = {name: position for position, name in enumerate(header)}
    latencies = []
    for row in rows:
        def value(name):
            position = index.get(name)
            return int(row[position]) if position is not None and position < len(row) else 0
        if value("InputEventId") == 0:
            continue
        start = value("HandleInputStart")
        present = value("DisplayPresentTime")
        if start > 0 and present > start:
            latencies.append((present - start) / 1e6)
    latencies.sort()
    if not latencies:
        return {"count": 0, "p50_ms": 0.0, "p99_ms": 0.0, "max_ms": 0.0}
    return {
        "count": len(latencies),
        "p50_ms": statistics.median(latencies),
        "p99_ms": latencies[min(len(latencies) - 1, int(len(latencies) * 0.99))],
        "max_ms": latencies[-1],
    }


def summarize_input_to_present(samples: list[dict]) -> dict:
    windows = [sample for sample in samples
               if sample.get("input_events", 0) > 0
               and sample.get("input_to_present_max_ms", 0) > 0]
    return {
        "source": "perf_baseline",
        "input_events": sum(sample["input_events"] for sample in windows),
        "window_count": len(windows),
        "p50_ms": statistics.median(
            sample["input_to_present_p50_ms"] for sample in windows) if windows else 0.0,
        "p99_ms": max((sample["input_to_present_p99_ms"] for sample in windows), default=0.0),
        "max_ms": max((sample["input_to_present_max_ms"] for sample in windows), default=0.0),
    }


def parse_input_probes(run_dir: Path) -> list[str]:
    probes = []
    for name in ("class_result.json", "final_result.json", "gameplay_result.json"):
        path = run_dir / name
        if not path.is_file():
            continue
        try:
            result = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError):
            continue
        for event in result.get("events", []):
            if event.get("event") == "probe_input" and event.get("pose") not in probes:
                probes.append(event["pose"])
    return probes


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def build_report(run_dir: Path, metadata: dict | None = None) -> dict:
    run_dir = Path(run_dir)
    logs = discover_logs(run_dir / "logs") or discover_logs(run_dir)
    text = "\n".join(path.read_text(encoding="utf-8", errors="replace") for path in logs)
    pressure = PressureStats()
    seen = set()
    for line in text.splitlines():
        pressure.merge(parse_pressure_log(line, seen))
    result_path = run_dir / "run_result.json"
    result = json.loads(result_path.read_text(encoding="utf-8")) if result_path.is_file() else {}
    images = {}
    for path in sorted(run_dir.glob("*.png")):
        images[path.name] = {"sha256": _sha256(path), "bytes": path.stat().st_size}
    framestats_path = run_dir / "framestats.txt"
    config_path = run_dir / "config.effective.toml"
    driver_env_path = run_dir / "driver.env"
    baseline_samples = parse_perf_baseline(text)
    return {
        "metadata": metadata or {},
        "run": {
            "status": result.get("status"),
            "milestones": result.get("milestones", []),
            "pid": result.get("pid"),
            "config_sha256": result.get("config_sha256"),
        },
        "config": tomllib.loads(config_path.read_text(encoding="utf-8"))
        if config_path.is_file() else {},
        "driver_env": driver_env_path.read_text(encoding="utf-8", errors="replace")
        if driver_env_path.is_file() else "",
        "baseline": summarize_perf_baseline(baseline_samples),
        "baseline_samples": baseline_samples,
        "input_probes": parse_input_probes(run_dir),
        "pipeline_pressure": pressure.to_dict(),
        "audio": parse_audio(text),
        "input_to_present": summarize_input_to_present(baseline_samples),
        "android_framestats": parse_framestats(
            framestats_path.read_text(encoding="utf-8", errors="replace")
            if framestats_path.is_file() else ""),
        "images": images,
        "logs": [str(path) for path in logs],
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("--metadata", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args(argv)
    try:
        metadata = json.loads(args.metadata.read_text(encoding="utf-8")) if args.metadata else {}
        report = build_report(args.run_dir, metadata)
        output = args.out or args.run_dir / "phase0.json"
        output.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n",
                          encoding="utf-8")
    except (OSError, ValueError, json.JSONDecodeError, tomllib.TOMLDecodeError) as exc:
        print("phase0 baseline: error: {}".format(exc), file=sys.stderr)
        return 2
    print(json.dumps({
        "status": report["run"]["status"],
        "baseline_samples": report["baseline"]["sample_count"],
        "no_fragment_color_pipelines": report["baseline"]["no_fragment_color_pipelines"],
        "input_to_present_count": report["input_to_present"]["input_events"],
        "output": str(output),
    }, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
