#!/usr/bin/env python3
"""Summarize a tools/menu_profile.py capture into JSON and Markdown evidence."""

from __future__ import annotations

import argparse
from datetime import datetime, timedelta
import json
from pathlib import Path
import re
import statistics
import sys

from menu_profile import (
    compute_cpu_deltas,
    parse_fps_log,
    parse_gfxinfo,
    parse_gpu_service,
    parse_meminfo,
    parse_sample_text,
)


SEVERITY_ORDER = {"high": 0, "medium": 1, "info": 2}
FATAL_RE = re.compile(
    r"FATAL|MISSING_FUNC|unregistered function|VK_ERROR_DEVICE_LOST|"
    r"Fatal signal|SIGABRT|SIGSEGV|(?:PRIMARY|INDIRECT) RINGBUFFER: Failed|"
    r"overflow \(read count"
)


def _delta_pct(new: float, old: float) -> float:
    return (new / old - 1.0) * 100.0 if old else 0.0


def _finding(severity: str, area: str, message: str, evidence: dict) -> dict:
    return {"severity": severity, "area": area, "message": message, "evidence": evidence}


def _read(path: Path, default: str = "") -> str:
    return path.read_text(encoding="utf-8", errors="replace") if path.is_file() else default


def build_summary(run_dir: Path) -> dict:
    run_dir = Path(run_dir)
    capture = json.loads((run_dir / "capture_result.json").read_text(encoding="utf-8"))
    samples = []
    selected_items = []
    for item in capture["samples"]:
        if item["elapsed_s"] <= capture["duration_s"]:
            selected_items.append(item)
        elif not selected_items or selected_items[-1]["elapsed_s"] < capture["duration_s"]:
            selected_items.append(item)
            break
        else:
            break
    for item in selected_items:
        path = run_dir / "telemetry" / f"sample_{item['index']:02d}.txt"
        parsed = parse_sample_text(path.read_text(encoding="utf-8", errors="replace"))
        parsed.update({key: item[key] for key in ("index", "elapsed_s", "unix_s", "pid")})
        samples.append(parsed)
    if not samples:
        raise RuntimeError("capture has no telemetry samples")

    first, last = samples[0], samples[-1]
    final_index = last["index"]
    sample_by_index = {sample["index"]: sample for sample in samples}
    cpu_deltas = compute_cpu_deltas(samples)
    memory_fields = (
        "Pss", "Pss_Anon", "Pss_File", "Pss_Shmem", "Private_Clean", "Private_Dirty",
        "Shared_Clean", "Shared_Dirty", "Swap", "SwapPss",
    )
    memory = {
        field: {
            "first_kb": first["smaps"].get(field),
            "last_kb": last["smaps"].get(field),
            "delta_kb": last["smaps"].get(field, 0) - first["smaps"].get(field, 0),
        }
        for field in memory_fields
    }
    status_fields = ("VmRSS", "VmHWM", "VmSize", "VmSwap", "RssAnon", "RssFile", "RssShmem")
    status = {
        field: {"first_kb": first["status"].get(field), "last_kb": last["status"].get(field)}
        for field in status_fields
    }
    status["Threads"] = {
        "first": first["status"].get("Threads"), "last": last["status"].get("Threads"),
        "delta": last["status"].get("Threads", 0) - first["status"].get("Threads", 0),
    }
    io_fields = ("rchar", "wchar", "syscr", "syscw", "read_bytes", "write_bytes")
    io_summary = {
        field: {
            "first": first["io"].get(field), "last": last["io"].get(field),
            "delta": last["io"].get(field, 0) - first["io"].get(field, 0),
        }
        for field in io_fields
    }

    thread_totals = {}
    for interval in cpu_deltas:
        for row in interval["top_threads"]:
            key = (row["tid"], row["name"])
            total = thread_totals.setdefault(key, {"tid": row["tid"], "name": row["name"],
                                                   "cpu_ms": 0.0, "one_core_pct_sum": 0.0,
                                                   "intervals": 0})
            total["cpu_ms"] += row["cpu_ms"]
            total["one_core_pct_sum"] += row["one_core_pct"]
            total["intervals"] += 1
    top_threads = sorted(thread_totals.values(), key=lambda row: row["cpu_ms"], reverse=True)
    for row in top_threads:
        row["mean_one_core_pct"] = row.pop("one_core_pct_sum") / row["intervals"]

    thermal_types = {}
    for sample in samples:
        for zone in sample["thermal"]:
            thermal_types.setdefault(zone["type"], []).append(zone["temp_c"])
    thermal_summary = {
        name: {"min_c": min(values), "max_c": max(values), "last_c": values[-1]}
        for name, values in thermal_types.items()
    }
    battery_temps = [sample["battery"].get("temperature", 0) / 10.0 for sample in samples]

    def latest_dump(stem: str) -> tuple[Path | None, int | None]:
        for candidate in range(final_index, -1, -1):
            path = run_dir / f"{stem}_{candidate:02d}.txt"
            if path.is_file():
                return path, candidate
        return None, None

    mem_post_path, mem_post_index = latest_dump("meminfo")
    gfx_post_path, gfx_post_index = latest_dump("gfxinfo")
    mem_pre = parse_meminfo(_read(run_dir / "pre_meminfo.txt"))
    mem_post = parse_meminfo(_read(mem_post_path) if mem_post_path else "")
    if memory["Pss"]["first_kb"] is None:
        first_pss = mem_pre.get("total_pss_kb")
        last_pss = mem_post.get("total_pss_kb")
        if first_pss is not None and last_pss is not None:
            memory["Pss"] = {
                "first_kb": first_pss, "last_kb": last_pss,
                "delta_kb": last_pss - first_pss, "source": "dumpsys meminfo",
            }
    gfx_pre = parse_gfxinfo(_read(run_dir / "pre_gfxinfo.txt"))
    gfx_post = parse_gfxinfo(_read(gfx_post_path) if gfx_post_path else "")
    gpu_pre = parse_gpu_service(_read(run_dir / "pre_gpu_service.txt"), int(capture["pid"]))
    gpu_post = parse_gpu_service(_read(run_dir / "post_gpu_service.txt"), int(capture["pid"]))
    gpu_delta = None if gpu_pre is None or gpu_post is None else gpu_post - gpu_pre
    gpu_delta_pct = None if gpu_pre is None or gpu_post is None else _delta_pct(gpu_post, gpu_pre)

    start = datetime.fromisoformat(capture["trace"]["device_start_date"])
    end = start + timedelta(seconds=capture["duration_s"])
    logcat_text = _read(run_dir / "logcat.txt")
    fps = parse_fps_log(logcat_text, start, end)
    fatal_lines = []
    for line in logcat_text.splitlines():
        if not FATAL_RE.search(line):
            continue
        try:
            stamp = datetime.strptime(
                f"{start.year}-{line[:18]}", "%Y-%m-%d %H:%M:%S.%f"
            )
        except ValueError:
            continue
        if start <= stamp <= end:
            fatal_lines.append(line)

    summary = {
        "capture": {
            "pid": capture["pid"], "package": capture["package"],
            "duration_s": capture["duration_s"], "sample_interval_s": capture["sample_interval_s"],
            "config_sha256": capture["config_before_sha256"], "trace": capture["trace"],
            "cleanup": capture["cleanup"], "error": capture.get("error"),
            "menu_before_states": [row["state"] for row in capture["menu_observations"]],
            "menu_after": capture.get("menu_after"),
            "analysis_window": {
                "requested_s": capture["duration_s"],
                "first_sample_s": first["elapsed_s"],
                "last_sample_s": last["elapsed_s"],
                "sample_count": len(samples),
                "raw_collector_elapsed_s": capture["trace"].get("telemetry_elapsed_s"),
            },
        },
        "memory": {
            "smaps_rollup_kb": memory, "status": status, "io": io_summary,
            "meminfo_pre": mem_pre, "meminfo_post": mem_post,
            "meminfo_post_sample_s": (
                sample_by_index[mem_post_index]["elapsed_s"] if mem_post_index is not None else None
            ),
            "gpu_service": {
                "pre_bytes": gpu_pre, "post_bytes": gpu_post,
                "delta_bytes": gpu_delta, "delta_pct": gpu_delta_pct,
            },
        },
        "cpu": {
            "system_busy_pct_mean": statistics.mean(row["system_busy_pct"] for row in cpu_deltas),
            "system_busy_pct_max": max(row["system_busy_pct"] for row in cpu_deltas),
            "process_cpu_ms_total": sum(row["process_cpu_ms"] for row in cpu_deltas),
            "process_one_core_pct_mean": statistics.mean(
                row["process_one_core_pct"] for row in cpu_deltas),
            "process_one_core_pct_max": max(row["process_one_core_pct"] for row in cpu_deltas),
            "top_threads": top_threads[:20], "intervals": cpu_deltas,
        },
        "thermal": {
            "battery_temp_c": {"min": min(battery_temps), "max": max(battery_temps),
                               "last": battery_temps[-1]},
            "zones": thermal_summary,
        },
        "graphics": {
            "gfxinfo_pre": gfx_pre, "gfxinfo_post": gfx_post,
            "gfxinfo_post_sample_s": (
                sample_by_index[gfx_post_index]["elapsed_s"] if gfx_post_index is not None else None
            ),
            "fps_windows": fps, "fps_window_count": len(fps),
            "fps_mean": statistics.mean(row["fps"] for row in fps) if fps else None,
            "frame_ms_mean": statistics.mean(row["mean_ms"] for row in fps) if fps else None,
            "frame_ms_worst_max": max((row["worst_ms"] for row in fps), default=None),
            "command_cpu_ms_mean": statistics.mean(
                row["command_cpu_ms"] for row in fps) if fps else None,
        },
        "log_health": {
            "fatal_marker_count": len(fatal_lines),
            "fatal_marker_samples": fatal_lines[:20],
        },
        "raw_samples": samples,
    }

    findings = []
    if capture.get("error"):
        findings.append(_finding("high", "capture", capture["error"], {}))
    if capture["trace"].get("status") != "captured":
        findings.append(_finding("high", "trace", "Perfetto trace was not captured cleanly.",
                                 capture["trace"]))
    if not capture["cleanup"].get("config_restore_ok"):
        findings.append(_finding("high", "cleanup", "Device TOML restoration was not verified.",
                                 capture["cleanup"]))
    if not capture["cleanup"].get("app_stopped"):
        findings.append(_finding("high", "cleanup", "App shutdown was not verified.",
                                 capture["cleanup"]))
    if capture.get("menu_after", {}).get("state") != "main_menu":
        findings.append(_finding("high", "screen", "MAIN MENU was not present at capture end.",
                                 capture.get("menu_after")))
    if fatal_lines:
        findings.append(_finding("high", "stability", f"{len(fatal_lines)} fatal/device-loss/overflow markers found.",
                                 {"samples": fatal_lines[:20]}))
    else:
        findings.append(_finding("info", "stability", "No fatal, device-loss, missing-function, or ring-overflow markers.",
                                 {}))

    raw_elapsed = capture["trace"].get("telemetry_elapsed_s") or 0.0
    if raw_elapsed > capture["duration_s"] + 1.0:
        findings.append(_finding(
            "info", "collector",
            "Raw telemetry overran the requested window; this report uses only the requested first window.",
            {"requested_s": capture["duration_s"], "raw_elapsed_s": raw_elapsed,
             "analyzed_last_sample_s": last["elapsed_s"]},
        ))
    pss_delta_kb = memory["Pss"]["delta_kb"] or 0
    pss_delta_pct = _delta_pct(memory["Pss"]["last_kb"] or 0, memory["Pss"]["first_kb"] or 0)
    if memory["Pss"]["first_kb"] is not None and (
        pss_delta_kb > 65536 or pss_delta_pct > 5.0
    ):
        findings.append(_finding("medium", "memory", "PSS grew materially during the idle-menu window.",
                                 {"delta_kb": pss_delta_kb, "delta_pct": pss_delta_pct}))
    if gpu_delta is not None and (gpu_delta > 64 * 1024**2 or (gpu_delta_pct or 0) > 5.0):
        findings.append(_finding("medium", "memory", "GPU allocation grew materially during the idle-menu window.",
                                 {"delta_bytes": gpu_delta, "delta_pct": gpu_delta_pct}))
    total_pss_kb = mem_pre.get("total_pss_kb") or memory["Pss"]["first_kb"] or 0
    if total_pss_kb > 1536 * 1024:
        findings.append(_finding("medium", "memory", "Absolute MAIN MENU PSS is above 1.5 GiB.",
                                 {"total_pss_kb": total_pss_kb}))
    if gpu_pre is not None and gpu_pre > 1024 * 1024**2:
        findings.append(_finding("medium", "memory", "Absolute app GPU allocation is above 1 GiB.",
                                 {"gpu_bytes": gpu_pre}))
    if status["Threads"]["delta"] > 8:
        findings.append(_finding("medium", "threads", "Thread count grew by more than eight.",
                                 status["Threads"]))
    if summary["cpu"]["system_busy_pct_mean"] > 90.0:
        findings.append(_finding("medium", "cpu", "System-wide CPU remained above 90% busy on average.",
                                 {"mean_pct": summary["cpu"]["system_busy_pct_mean"]}))
    if summary["cpu"]["process_one_core_pct_mean"] > 100.0:
        findings.append(_finding("medium", "cpu", "The app averaged more than one full CPU core.",
                                 {"mean_one_core_pct": summary["cpu"]["process_one_core_pct_mean"]}))
    if max(battery_temps) >= 40.0:
        findings.append(_finding("medium", "thermal", "Battery temperature reached 40 C or higher.",
                                 {"max_c": max(battery_temps)}))
    if fps and summary["graphics"]["fps_mean"] < 20.0:
        findings.append(_finding("info", "cadence", "MAIN MENU cadence averaged below 20 fps.",
                                 {"mean_fps": summary["graphics"]["fps_mean"]}))
    if fps and (summary["graphics"]["command_cpu_ms_mean"] or 0) >= 15.0:
        findings.append(_finding("info", "cpu", "Command-processor CPU averaged at least 15 ms per frame.",
                                 {"mean_ms": summary["graphics"]["command_cpu_ms_mean"]}))
    findings.sort(key=lambda row: SEVERITY_ORDER[row["severity"]])
    summary["findings"] = findings
    return summary


def _format_mib_kb(value: float | None) -> str:
    return "n/a" if value is None else f"{value / 1024:.1f}"


def render_markdown(summary: dict) -> str:
    capture = summary["capture"]
    memory = summary["memory"]
    cpu = summary["cpu"]
    graphics = summary["graphics"]
    thermal = summary["thermal"]
    gpu = memory["gpu_service"]
    lines = [
        "# Android MAIN MENU profile",
        "",
        f"- PID `{capture['pid']}`, window `{capture['duration_s']:.0f}s`, samples `{len(summary['raw_samples'])}`.",
        f"- Config SHA-256 `{capture['config_sha256']}`.",
        f"- Trace: `{capture['trace'].get('status', 'missing')}`, "
        f"{capture['trace'].get('bytes', 0) / 1024**2:.1f} MiB.",
        "",
        "## Findings",
        "",
    ]
    if summary["findings"]:
        lines += ["| Severity | Area | Finding |", "| --- | --- | --- |"]
        for row in summary["findings"]:
            message = row["message"].replace("|", "\\|")
            lines.append(f"| {row['severity']} | {row['area']} | {message} |")
    else:
        lines.append("No screened findings.")
    lines += [
        "",
        "## Key metrics",
        "",
        "| Metric | Value |",
        "| --- | --- |",
        f"| PSS start / end | {_format_mib_kb(memory['smaps_rollup_kb']['Pss']['first_kb'])} / "
        f"{_format_mib_kb(memory['smaps_rollup_kb']['Pss']['last_kb'])} MiB |",
        f"| PSS delta | {_format_mib_kb(memory['smaps_rollup_kb']['Pss']['delta_kb'])} MiB |",
        f"| GPU allocation start / end | {gpu['pre_bytes'] / 1024**2 if gpu['pre_bytes'] else 0:.1f} / "
        f"{gpu['post_bytes'] / 1024**2 if gpu['post_bytes'] else 0:.1f} MiB |",
        f"| GPU delta | {gpu['delta_bytes'] / 1024**2:+.1f} MiB |" if gpu["delta_bytes"] is not None
        else "| GPU delta | unavailable |",
        f"| Threads start / end | {memory['status']['Threads']['first']} / {memory['status']['Threads']['last']} |",
        f"| App CPU, mean one-core | {cpu['process_one_core_pct_mean']:.1f}% |",
        f"| System CPU, mean busy | {cpu['system_busy_pct_mean']:.1f}% |",
        f"| Battery temperature max | {thermal['battery_temp_c']['max']:.1f} C |",
        f"| Menu FPS mean | {graphics['fps_mean']:.2f} |" if graphics["fps_mean"] is not None
        else "| Menu FPS mean | unavailable |",
        f"| Frame-time worst window | {graphics['frame_ms_worst_max']:.1f} ms |"
        if graphics["frame_ms_worst_max"] is not None else "| Frame-time worst window | unavailable |",
        f"| Command CPU mean | {graphics['command_cpu_ms_mean']:.2f} ms/frame |"
        if graphics["command_cpu_ms_mean"] is not None else "| Command CPU mean | unavailable |",
        f"| Fatal/device-loss markers | {summary['log_health']['fatal_marker_count']} |",
        "",
    ]
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run_dir", type=Path)
    parser.add_argument("--json", action="store_true", help="print JSON instead of Markdown")
    args = parser.parse_args()
    summary = build_summary(args.run_dir)
    json_path = args.run_dir / "menu_profile_summary.json"
    markdown_path = args.run_dir / "menu_profile_summary.md"
    json_path.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    markdown_path.write_text(render_markdown(summary), encoding="utf-8")
    print(json.dumps(summary, indent=2) if args.json else render_markdown(summary))
    return 0


if __name__ == "__main__":
    sys.exit(main())
