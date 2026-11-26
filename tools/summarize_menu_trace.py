#!/usr/bin/env python3
"""Summarize the Perfetto side of a tools/menu_profile.py capture."""

from __future__ import annotations

import argparse
import csv
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys


def _csv_rows(text: str) -> list[dict[str, str]]:
    return list(csv.DictReader(io.StringIO(text)))


def _number(value: str | None):
    if value is None or value == "":
        return None
    try:
        return int(value)
    except ValueError:
        try:
            return float(value)
        except ValueError:
            return value


def _typed(rows: list[dict[str, str]]) -> list[dict]:
    return [{key: _number(value) for key, value in row.items()} for row in rows]


def build_queries(pid: int, duration_s: float) -> dict[str, str]:
    window_ns = int(duration_s * 1_000_000_000)
    bounds = (
        "WITH b AS (SELECT start_ts, start_ts + "
        f"{window_ns} AS win_end FROM trace_bounds)"
    )
    sched_clipped = "MIN(s.ts + s.dur, b.win_end) - MAX(s.ts, b.start_ts)"
    state_clipped = "MIN(ts.ts + ts.dur, b.win_end) - MAX(ts.ts, b.start_ts)"
    return {
        "trace_bounds": "SELECT start_ts, end_ts, (end_ts - start_ts) / 1e9 AS duration_s FROM trace_bounds",
        "app_cpu": bounds + f"""
            SELECT SUM({sched_clipped}) / 1e9 AS app_cpu_s,
                   SUM({sched_clipped}) / 1e9 / {duration_s:.6f} * 100.0 AS app_core_pct
            FROM sched s JOIN thread t USING(utid) JOIN process p USING(upid), b
            WHERE p.pid = {pid} AND s.ts < b.win_end AND s.ts + s.dur > b.start_ts
        """,
        "system_cpu": bounds + f"""
            SELECT SUM(CASE WHEN p.pid = 0 THEN 0 ELSE {sched_clipped} END) / 1e9 AS non_idle_cpu_s,
                   SUM(CASE WHEN p.pid = 0 THEN 0 ELSE {sched_clipped} END) / 1e9
                     / {duration_s:.6f} / 8.0 * 100.0 AS non_idle_8core_pct
            FROM sched s JOIN thread t USING(utid) JOIN process p USING(upid), b
            WHERE s.ts < b.win_end AND s.ts + s.dur > b.start_ts
        """,
        "thread_cpu": bounds + f"""
            SELECT t.tid, COALESCE(NULLIF(t.name, ''), '') AS thread_name,
                   SUM({sched_clipped}) / 1e9 AS cpu_s,
                   SUM({sched_clipped}) / 1e9 / {duration_s:.6f} * 100.0 AS one_core_pct
            FROM sched s JOIN thread t USING(utid) JOIN process p USING(upid), b
            WHERE p.pid = {pid} AND s.ts < b.win_end AND s.ts + s.dur > b.start_ts
            GROUP BY t.utid, t.tid, t.name
            ORDER BY cpu_s DESC
            LIMIT 20
        """,
        "thread_states": bounds + f"""
            SELECT t.tid, COALESCE(NULLIF(t.name, ''), '') AS thread_name,
                   ts.state, SUM({state_clipped}) / 1e9 AS state_s
            FROM thread_state ts JOIN thread t USING(utid) JOIN process p USING(upid), b
            WHERE p.pid = {pid} AND t.tid IN (
                SELECT tid FROM (
                    SELECT t2.tid, SUM(MIN(s2.ts + s2.dur, b2.win_end) - MAX(s2.ts, b2.start_ts)) AS cpu_ns
                    FROM sched s2 JOIN thread t2 USING(utid) JOIN process p2 USING(upid), b b2
                    WHERE p2.pid = {pid} AND s2.ts < b2.win_end AND s2.ts + s2.dur > b2.start_ts
                    GROUP BY t2.tid ORDER BY cpu_ns DESC LIMIT 3
                )
            )
            AND ts.ts < b.win_end AND ts.ts + ts.dur > b.start_ts
            GROUP BY t.tid, t.name, ts.state
            ORDER BY t.tid, state_s DESC
        """,
        "leaf_symbols": "INCLUDE PERFETTO MODULE stacks.cpu_profiling;" + bounds + f"""
            SELECT s.tid, COALESCE(f.name, '') AS name,
                   COALESCE(m.name, '') AS mapping, COUNT(*) AS samples
            FROM cpu_profiling_samples s
            JOIN stack_profile_callsite c ON s.callsite_id = c.id
            JOIN stack_profile_frame f ON c.frame_id = f.id
            LEFT JOIN stack_profile_mapping m ON f.mapping = m.id, b
            WHERE s.ts >= b.start_ts AND s.ts < b.win_end
            GROUP BY s.tid, f.name, m.name
            ORDER BY samples DESC
            LIMIT 100
        """,
        "heap_dumps": bounds + f"""
            SELECT h.ts, SUM(a.size) AS unreleased_bytes,
                   SUM(a.count) AS unreleased_count, COUNT(*) AS allocation_rows
            FROM heap_profile_allocation a
            JOIN heap_profile h ON a.ts = h.ts
            JOIN process p ON a.upid = p.upid, b
            WHERE p.pid = {pid} AND h.ts >= b.start_ts AND h.ts < b.win_end
            GROUP BY h.ts
            ORDER BY h.ts
        """,
        "gpu_memory": "INCLUDE PERFETTO MODULE android.gpu.memory;" + bounds + f"""
            SELECT COUNT(*) AS rows, MIN(g.gpu_memory) AS min_bytes,
                   MAX(g.gpu_memory) AS max_bytes
            FROM android_gpu_memory_per_process g
            JOIN process p USING(upid), b
            WHERE p.pid = {pid} AND g.ts < b.win_end AND g.ts + g.dur > b.start_ts
        """,
        "trace_stats": """
            SELECT name, SUM(value) AS value FROM stats
            WHERE name IN (
                'ftrace_setup_errors', 'heapprofd_unwind_time_us',
                'traced_buf_bytes_written', 'traced_buf_buffer_size'
            )
            GROUP BY name ORDER BY name
        """,
    }


def run_query(trace_processor: str, trace_path: Path, sql: str) -> list[dict]:
    try:
        result = subprocess.run(
            [trace_processor, "query", "--format", "csv", "--max-rows", "0",
             str(trace_path), sql],
            check=True, capture_output=True, text=True, timeout=180,
        )
    except subprocess.CalledProcessError as exc:
        raise RuntimeError(exc.stderr.strip() or f"trace processor returned {exc.returncode}") from exc
    return _typed(_csv_rows(result.stdout))


def build_summary(run_dir: Path, trace_processor: str) -> dict:
    capture = json.loads((run_dir / "capture_result.json").read_text(encoding="utf-8"))
    trace_path = run_dir / "menu-profile.perfetto-trace"
    if not trace_path.is_file():
        raise RuntimeError(f"missing trace: {trace_path}")
    queries = build_queries(int(capture["pid"]), float(capture["duration_s"]))
    results = {name: run_query(trace_processor, trace_path, sql)
               for name, sql in queries.items()}
    return {
        "trace_processor": trace_processor,
        "pid": int(capture["pid"]),
        "duration_s": float(capture["duration_s"]),
        "trace": capture["trace"],
        "results": results,
    }


def render_markdown(summary: dict) -> str:
    results = summary["results"]
    app = results["app_cpu"][0] if results["app_cpu"] else {}
    system = results["system_cpu"][0] if results["system_cpu"] else {}
    gpu = results["gpu_memory"][0] if results["gpu_memory"] else {}
    lines = [
        "# Perfetto MAIN MENU summary",
        "",
        f"- PID `{summary['pid']}`, requested window `{summary['duration_s']:.0f}s`.",
        f"- App CPU: `{app.get('app_cpu_s', 0):.2f}s` "
        f"({app.get('app_core_pct', 0):.2f}% of one core).",
        f"- System non-idle CPU: `{system.get('non_idle_8core_pct', 0):.2f}%` of eight cores.",
        f"- GPU-memory counter: `{gpu.get('min_bytes')}` .. `{gpu.get('max_bytes')}` bytes.",
        "",
        "## Hottest threads",
        "",
        "| TID | Name | CPU s | One-core % |",
        "| --- | --- | --- | --- |",
    ]
    for row in results["thread_cpu"][:10]:
        lines.append(
            f"| {row['tid']} | {row['thread_name'] or '(unnamed)'} | "
            f"{row['cpu_s']:.2f} | {row['one_core_pct']:.1f} |"
        )
    lines += [
        "",
        "## Leaf callstack samples",
        "",
        "| TID | Symbol | Mapping | Samples |",
        "| --- | --- | --- | --- |",
    ]
    for row in results["leaf_symbols"][:20]:
        mapping = Path(row["mapping"]).name if row["mapping"] else ""
        lines.append(
            f"| {row['tid']} | {row['name'] or '(unknown)'} | {mapping} | {row['samples']} |"
        )
    lines += [
        "", "## Native heap profile", "",
        "| Dump offset s | Unreleased bytes | Unreleased count |",
        "| --- | --- | --- |",
    ]
    trace_start = results["trace_bounds"][0]["start_ts"] if results["trace_bounds"] else 0
    for row in results["heap_dumps"]:
        lines.append(
            f"| {(row['ts'] - trace_start) / 1e9:.1f} | "
            f"{row['unreleased_bytes']} | {row['unreleased_count']} |"
        )
    lines += ["", "## Trace stats", "", "| Stat | Value |", "| --- | --- |"]
    for row in results["trace_stats"]:
        lines.append(f"| {row['name']} | {row['value']} |")
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument(
        "--trace-processor",
        default=os.environ.get("TRACE_PROCESSOR") or shutil.which("trace_processor"),
        help="trace_processor_shell/trace_processor executable",
    )
    args = parser.parse_args()
    if not args.trace_processor:
        parser.error("trace processor not found; pass --trace-processor")
    summary = build_summary(args.run_dir, args.trace_processor)
    json_path = args.run_dir / "menu_trace_summary.json"
    markdown_path = args.run_dir / "menu_trace_summary.md"
    json_path.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    markdown_path.write_text(render_markdown(summary), encoding="utf-8")
    print(render_markdown(summary))
    return 0


if __name__ == "__main__":
    sys.exit(main())
