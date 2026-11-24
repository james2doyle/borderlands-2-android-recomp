#!/usr/bin/env python3
"""Summarize bounded Vulkan pipeline-pressure logs from an ABBA campaign."""
from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import asdict, dataclass, field
from pathlib import Path

CONFIG_RE = re.compile(
    r"\[pipeline-pressure\] configured_threads=(-?\d+) effective_threads=(\d+) logical_cpus=(\d+)"
)
STORED_RE = re.compile(
    r"\[pipeline-pressure\] stored_pipelines=(\d+) created=(\d+) threads=(\d+) elapsed_ms=([0-9.]+)"
)
QUEUED_RE = re.compile(
    r"\[pipeline-pressure\] queued vs=[0-9A-Fa-f]+ ps=[0-9A-Fa-f]+ depth=(\d+) busy=(\d+)"
)
COMPILED_RE = re.compile(
    r"\[pipeline-pressure\] compiled thread=(\d+) vs=[0-9A-Fa-f]+ ps=[0-9A-Fa-f]+ "
    r"elapsed_ms=([0-9.]+) created=(true|false) depth_after_pop=(\d+)"
)


@dataclass
class PressureStats:
    configured_threads: int | None = None
    effective_threads: int | None = None
    logical_cpus: int | None = None
    stored_pipelines: int | None = None
    stored_created: int | None = None
    stored_threads: int | None = None
    stored_elapsed_ms: float | None = None
    queued_samples: int = 0
    max_queue_depth: int = 0
    max_busy_threads: int = 0
    compiled_samples: int = 0
    compiled_created: int = 0
    max_compile_ms: float = 0.0
    max_depth_after_pop: int = 0
    compile_threads: set[int] = field(default_factory=set)
    device_lost_lines: int = 0

    def merge(self, other: "PressureStats") -> None:
        for name in (
            "configured_threads", "effective_threads", "logical_cpus",
            "stored_pipelines", "stored_created", "stored_threads",
        ):
            value = getattr(other, name)
            if value is not None:
                setattr(self, name, value)
        if other.stored_elapsed_ms is not None:
            self.stored_elapsed_ms = other.stored_elapsed_ms
        self.queued_samples += other.queued_samples
        self.max_queue_depth = max(self.max_queue_depth, other.max_queue_depth)
        self.max_busy_threads = max(self.max_busy_threads, other.max_busy_threads)
        self.compiled_samples += other.compiled_samples
        self.compiled_created += other.compiled_created
        self.max_compile_ms = max(self.max_compile_ms, other.max_compile_ms)
        self.max_depth_after_pop = max(self.max_depth_after_pop, other.max_depth_after_pop)
        self.compile_threads.update(other.compile_threads)
        self.device_lost_lines += other.device_lost_lines

    def to_dict(self) -> dict:
        data = asdict(self)
        data["compile_threads"] = sorted(self.compile_threads)
        return data


def parse_pressure_log(text: str, seen: set[str] | None = None) -> PressureStats:
    stats = PressureStats()
    seen = seen if seen is not None else set()
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if "[pipeline-pressure]" not in line and "VK_ERROR_DEVICE_LOST" not in line:
            continue
        if line in seen:
            continue
        seen.add(line)
        if "VK_ERROR_DEVICE_LOST" in line:
            stats.device_lost_lines += 1
            continue
        if match := CONFIG_RE.search(line):
            stats.configured_threads = int(match.group(1))
            stats.effective_threads = int(match.group(2))
            stats.logical_cpus = int(match.group(3))
        elif match := STORED_RE.search(line):
            stats.stored_pipelines = int(match.group(1))
            stats.stored_created = int(match.group(2))
            stats.stored_threads = int(match.group(3))
            stats.stored_elapsed_ms = float(match.group(4))
        elif match := QUEUED_RE.search(line):
            stats.queued_samples += 1
            stats.max_queue_depth = max(stats.max_queue_depth, int(match.group(1)))
            stats.max_busy_threads = max(stats.max_busy_threads, int(match.group(2)))
        elif match := COMPILED_RE.search(line):
            stats.compiled_samples += 1
            stats.compiled_created += int(match.group(3) == "true")
            stats.max_compile_ms = max(stats.max_compile_ms, float(match.group(2)))
            stats.max_depth_after_pop = max(stats.max_depth_after_pop, int(match.group(4)))
            stats.compile_threads.add(int(match.group(1)))
    return stats


def _run_stats(run_dir: Path) -> PressureStats:
    combined = PressureStats()
    seen: set[str] = set()
    for path in sorted(run_dir.rglob("*")):
        if not path.is_file() or path.suffix not in {".log", ".txt", ".jsonl"}:
            continue
        try:
            with path.open("r", encoding="utf-8", errors="replace") as stream:
                for line in stream:
                    combined.merge(parse_pressure_log(line, seen))
        except OSError:
            continue
    return combined


def summarize_campaign(campaign_dir: Path) -> dict:
    campaign_dir = campaign_dir.resolve()
    summary_path = campaign_dir / "summary.json"
    records = json.loads(summary_path.read_text(encoding="utf-8"))["records"]
    roles: dict[str, dict] = {}
    runs = []
    for record in records:
        role = record["role"]
        run_dir = Path(record["run_dir"])
        if not run_dir.is_absolute():
            run_dir = campaign_dir / run_dir
        stats = _run_stats(run_dir).to_dict()
        item = {
            "pair": record.get("pair"),
            "role": role,
            "classification": record.get("classification"),
            "run_dir": str(run_dir),
            **stats,
        }
        runs.append(item)
        group = roles.setdefault(role, {
            "runs": 0,
            "classifications": {},
            "configured_threads": [],
            "effective_threads": [],
            "stored_elapsed_ms": [],
            "max_queue_depth": 0,
            "max_busy_threads": 0,
            "max_compile_ms": 0.0,
            "compiled_samples": 0,
            "device_lost_lines": 0,
            "device_lost_runs": 0,
        })
        group["runs"] += 1
        classification = str(record.get("classification", "unknown"))
        group["classifications"][classification] = group["classifications"].get(classification, 0) + 1
        for name in ("configured_threads", "effective_threads", "stored_elapsed_ms"):
            if stats[name] is not None:
                group[name].append(stats[name])
        for name in ("max_queue_depth", "max_busy_threads", "max_compile_ms",
                     "compiled_samples", "device_lost_lines"):
            group[name] = max(group[name], stats[name]) if name.startswith("max_") else group[name] + stats[name]
        group["device_lost_runs"] += int(stats["device_lost_lines"] > 0)
    return {"campaign_dir": str(campaign_dir), "roles": roles, "runs": runs}


def _text_summary(summary: dict) -> str:
    lines = ["pipeline-pressure A/B summary"]
    for role in ("control", "treatment"):
        group = summary["roles"].get(role)
        if group is None:
            continue
        lines.append(
            f"{role}: runs={group['runs']} classifications={json.dumps(group['classifications'], sort_keys=True)} "
            f"configured={group['configured_threads']} effective={group['effective_threads']}"
        )
        lines.append(
            f"  stored_elapsed_ms={group['stored_elapsed_ms']} max_queue_depth={group['max_queue_depth']} "
            f"max_busy_threads={group['max_busy_threads']} max_compile_ms={group['max_compile_ms']:.2f} "
            f"compiled_samples={group['compiled_samples']} device_lost_runs={group['device_lost_runs']} "
            f"device_lost_lines={group['device_lost_lines']}"
        )
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("campaign_dir", type=Path)
    parser.add_argument("--json", action="store_true", help="emit JSON instead of text")
    args = parser.parse_args(argv)
    try:
        summary = summarize_campaign(args.campaign_dir)
    except (OSError, ValueError, KeyError, json.JSONDecodeError) as error:
        print(f"pipeline-pressure summary: error: {error}", file=sys.stderr)
        return 1
    if args.json:
        json.dump(summary, sys.stdout, indent=2, sort_keys=True)
        sys.stdout.write("\n")
    else:
        sys.stdout.write(_text_summary(summary))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
