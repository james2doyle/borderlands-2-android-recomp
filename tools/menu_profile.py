#!/usr/bin/env python3
"""Capture a verified Android BL2 MAIN MENU profile without changing guest CVARs.

Preflight validates the exact Perfetto configuration with a one-second trace and
never boots or stops the app. Without --cvar/--value, capture expects an
already-running MAIN MENU, verifies it twice with the existing screenshot
classifier, records 30 seconds of telemetry plus CPU/native-heap/GPU/scheduler
tracing, and restores the original borderlands.toml byte-for-byte.

With --cvar/--value, the effective override TOML is written, verified on-device,
the app is force-stopped and cold-started, and tools/title_watch.py is used to
reach MAIN MENU before capture begins. The original TOML is restored and the app
is stopped on success and on every failure path.
"""

from __future__ import annotations

import argparse
import base64
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile
import time
import tomllib

from PIL import Image

import android_cvar
import gameplay_watch


DEFAULT_PACKAGE = "com.borderlands.recomp"
DEFAULT_HOME = "/sdcard/Android/data/com.borderlands.recomp/files/home"
DEFAULT_TOML = f"{DEFAULT_HOME}/borderlands.toml"
REMOTE_CONFIG_DIR = "/data/misc/perfetto-configs"
REMOTE_TRACE_DIR = "/data/misc/perfetto-traces"
MARKERS = (
    "__STATUS__", "__STATM__", "__SMAPS_ROLLUP__", "__IO__", "__THREADS__",
    "__PROC_STAT__", "__GPU__", "__CPU_FREQ__", "__THERMAL_ZONES__", "__BATTERY__",
)

PROC_SCRIPT = r'''
pid="$1"
echo '__STATUS__'
cat "/proc/$pid/status" 2>/dev/null
echo '__STATM__'
cat "/proc/$pid/statm" 2>/dev/null
echo '__SMAPS_ROLLUP__'
cat "/proc/$pid/smaps_rollup" 2>/dev/null
echo '__IO__'
cat "/proc/$pid/io" 2>/dev/null
echo '__THREADS__'
for t in /proc/"$pid"/task/*; do
  [ -r "$t/stat" ] || continue
  printf '%s|' "${t##*/}"
  cat "$t/stat" 2>/dev/null
done
echo '__PROC_STAT__'
cat /proc/stat
echo '__GPU__'
for f in /sys/class/kgsl/kgsl-3d0/gpuclk /sys/class/kgsl/kgsl-3d0/devfreq/gpu_load /sys/class/kgsl/kgsl-3d0/devfreq/cur_freq /sys/class/kgsl/kgsl-3d0/devfreq/max_freq /sys/class/kgsl/kgsl-3d0/devfreq/min_freq; do
  [ -r "$f" ] || continue
  printf '%s|' "$f"
  cat "$f" 2>/dev/null
done
echo '__CPU_FREQ__'
for p in /sys/devices/system/cpu/cpufreq/policy*; do
  [ -r "$p/scaling_cur_freq" ] || continue
  printf '%s|' "${p##*/}"
  cat "$p/scaling_cur_freq" 2>/dev/null
done
echo '__THERMAL_ZONES__'
for z in /sys/class/thermal/thermal_zone*; do
  [ -r "$z/temp" ] || continue
  ztype=$(cat "$z/type" 2>/dev/null)
  ztemp=$(cat "$z/temp" 2>/dev/null)
  printf '%s|%s|%s\n' "${z##*/}" "$ztype" "$ztemp"
done
echo '__BATTERY__'
dumpsys battery
'''


def adb_command(args: argparse.Namespace, *command: str) -> list[str]:
    result = [args.adb]
    if args.serial:
        result += ["-s", args.serial]
    return result + list(command)


def run_adb(args: argparse.Namespace, *command: str, timeout: float = 30.0,
            check: bool = True) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        adb_command(args, *command), check=check, capture_output=True,
        text=True, errors="replace", timeout=timeout,
    )


def remote(args: argparse.Namespace, script: str, timeout: float = 30.0,
           check: bool = True) -> subprocess.CompletedProcess[str]:
    return run_adb(args, "shell", script, timeout=timeout, check=check)


def pidof(args: argparse.Namespace) -> str:
    result = run_adb(args, "shell", "pidof", args.package, timeout=10, check=False)
    if result.returncode not in (0, 1):
        raise RuntimeError(result.stderr.strip() or "pidof failed")
    values = result.stdout.strip().split()
    return values[0] if values else ""


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def build_perfetto_config(duration_ms: int, package: str) -> str:
    if not 1000 <= duration_ms <= 600000:
        raise ValueError("duration_ms must be in 1000..600000")
    if not re.fullmatch(r"[A-Za-z0-9_.]+", package):
        raise ValueError("invalid package name")
    buffer_kb = 16384 if duration_ms <= 2000 else 131072
    return f'''duration_ms: {duration_ms}
unique_session_name: "borderlands-main-menu-profile"
buffers {{
  size_kb: {buffer_kb}
  fill_policy: RING_BUFFER
}}
data_sources {{
  config {{
    name: "linux.ftrace"
    ftrace_config {{
      ftrace_events: "sched/sched_switch"
      ftrace_events: "sched/sched_waking"
      ftrace_events: "sched/sched_process_exit"
      ftrace_events: "power/cpu_frequency"
      ftrace_events: "power/cpu_idle"
      atrace_categories: "gfx"
      atrace_categories: "input"
      atrace_categories: "view"
      atrace_categories: "wm"
      atrace_categories: "am"
      atrace_categories: "sm"
      atrace_categories: "audio"
      atrace_categories: "video"
      atrace_categories: "res"
      atrace_categories: "dalvik"
      atrace_categories: "binder_driver"
      atrace_categories: "power"
      atrace_apps: "{package}"
      buffer_size_kb: 8192
    }}
  }}
}}
data_sources {{
  config {{
    name: "linux.process_stats"
    process_stats_config {{
      scan_all_processes_on_start: true
      proc_stats_poll_ms: 1000
    }}
  }}
}}
data_sources {{
  config {{
    name: "linux.sys_stats"
    sys_stats_config {{
      stat_period_ms: 1000
      meminfo_period_ms: 1000
      vmstat_period_ms: 1000
      cpufreq_period_ms: 1000
    }}
  }}
}}
data_sources {{
  config {{
    name: "linux.perf"
    perf_event_config {{
      timebase {{
        counter: SW_CPU_CLOCK
        frequency: 100
        timestamp_clock: PERF_CLOCK_MONOTONIC
      }}
      callstack_sampling {{
        scope {{
          target_cmdline: "{package}"
        }}
        kernel_frames: true
      }}
    }}
  }}
}}
data_sources {{
  config {{
    name: "android.heapprofd"
    heapprofd_config {{
      sampling_interval_bytes: 4096
      process_cmdline: "{package}"
      continuous_dump_config {{
        dump_interval_ms: 10000
      }}
    }}
  }}
}}
data_sources {{
  config {{
    name: "android.gpu.memory"
  }}
}}
data_sources {{
  config {{
    name: "android.surfaceflinger.frametimeline"
  }}
}}
'''


def _section(text: str, name: str) -> str:
    start = text.index(name) + len(name)
    ends = [text.find(marker, start) for marker in MARKERS if text.find(marker, start) >= 0]
    end = min(ends) if ends else len(text)
    return text[start:end].strip()


def _kb_values(text: str) -> dict[str, int]:
    values = {}
    for line in text.splitlines():
        match = re.match(r"([^:]+):\s+(\d+)(?:\s+kB)?", line)
        if match:
            values[match.group(1).strip()] = int(match.group(2))
    return values


def _parse_battery(text: str) -> dict[str, float]:
    result = {}
    for line in text.splitlines():
        match = re.match(r"\s*([^:]+):\s+(-?\d+(?:\.\d+)?)", line)
        if match:
            result[match.group(1).strip().lower().replace(" ", "_")] = float(match.group(2))
    return result


def parse_sample_text(text: str) -> dict:
    status = _kb_values(_section(text, "__STATUS__"))
    smaps = _kb_values(_section(text, "__SMAPS_ROLLUP__"))
    io_values = _kb_values(_section(text, "__IO__"))
    statm = [int(value) for value in _section(text, "__STATM__").split()]
    threads = []
    for line in _section(text, "__THREADS__").splitlines():
        if "|" not in line or "(" not in line or ")" not in line:
            continue
        tid_text, rest = line.split("|", 1)
        before, after = rest.rsplit(")", 1)
        fields = after.split()
        if len(fields) < 13:
            continue
        threads.append({
            "tid": int(tid_text), "name": before.split("(", 1)[1], "state": fields[0],
            "utime": int(fields[11]), "stime": int(fields[12]),
        })
    cpu_line = _section(text, "__PROC_STAT__").splitlines()[0].split()
    cpu_jiffies = [int(value) for value in cpu_line[1:]]
    gpu = {}
    for line in _section(text, "__GPU__").splitlines():
        if "|" in line:
            key, value = line.split("|", 1)
            try:
                gpu[key] = int(value.strip())
            except ValueError:
                pass
    cpu_freq = {}
    for line in _section(text, "__CPU_FREQ__").splitlines():
        if "|" in line:
            key, value = line.split("|", 1)
            try:
                cpu_freq[key] = int(value.strip())
            except ValueError:
                pass
    thermal = []
    thermal_lines = _section(text, "__THERMAL_ZONES__").splitlines()
    index = 0
    while index < len(thermal_lines):
        parts = thermal_lines[index].split("|")
        if len(parts) == 3:
            zone, zone_type, temp = parts
        elif len(parts) == 2 and index + 1 < len(thermal_lines):
            zone, zone_type = parts
            temp = thermal_lines[index + 1].lstrip("|")
            index += 1
        else:
            index += 1
            continue
        try:
            thermal.append({
                "zone": zone, "type": zone_type, "temp_c": int(temp) / 1000.0,
            })
        except ValueError:
            pass
        index += 1
    return {
        "status": status, "smaps": smaps, "io": io_values, "statm_pages": statm,
        "threads": threads, "cpu_jiffies": cpu_jiffies, "gpu": gpu,
        "cpu_freq_khz": cpu_freq, "thermal": thermal,
        "battery": _parse_battery(_section(text, "__BATTERY__")),
    }


def compute_cpu_deltas(samples: list[dict]) -> list[dict]:
    """Compute per-interval CPU time from Linux USER_HZ=100 thread counters."""
    hz = 100.0
    deltas = []
    for old, new in zip(samples, samples[1:]):
        dt = new["elapsed_s"] - old["elapsed_s"]
        if dt <= 0:
            raise ValueError("sample elapsed times must increase")
        old_threads = {thread["tid"]: thread for thread in old["threads"]}
        thread_rows = []
        for thread in new["threads"]:
            previous = old_threads.get(thread["tid"])
            if not previous:
                continue
            ticks = (thread["utime"] + thread["stime"]
                     - previous["utime"] - previous["stime"])
            thread_rows.append({
                "tid": thread["tid"], "name": thread["name"],
                "cpu_ms": ticks * 1000.0 / hz,
                "one_core_pct": ticks / hz / dt * 100.0,
            })
        thread_rows.sort(key=lambda row: row["cpu_ms"], reverse=True)
        old_cpu, new_cpu = old["cpu_jiffies"], new["cpu_jiffies"]
        if len(old_cpu) >= 8 and len(new_cpu) >= 8:
            changes = [after - before for before, after in zip(old_cpu, new_cpu)]
            total = sum(changes)
            idle = changes[3] + changes[4]
            system_busy_pct = (total - idle) / total * 100.0 if total else 0.0
        else:
            system_busy_pct = 0.0
        deltas.append({
            "from_s": old["elapsed_s"], "to_s": new["elapsed_s"], "dt_s": dt,
            "system_busy_pct": system_busy_pct,
            "process_cpu_ms": sum(row["cpu_ms"] for row in thread_rows),
            "process_one_core_pct": sum(row["one_core_pct"] for row in thread_rows),
            "top_threads": thread_rows[:20],
        })
    return deltas


def parse_meminfo(text: str) -> dict:
    result = {}
    match = re.search(r"TOTAL PSS:\s+(\d+)\s+TOTAL RSS:\s+(\d+)\s+TOTAL SWAP PSS:\s+(\d+)", text)
    if match:
        result.update(total_pss_kb=int(match.group(1)), total_rss_kb=int(match.group(2)),
                      total_swap_pss_kb=int(match.group(3)))
    summary = text.split("App Summary", 1)[-1].split("Objects", 1)[0]
    categories = {}
    for line in summary.splitlines():
        match = re.match(r"\s*([^:]+):\s+(\d+)(?:\s+(\d+))?", line)
        if match:
            categories[match.group(1).strip()] = {
                "pss_kb": int(match.group(2)),
                "rss_kb": int(match.group(3)) if match.group(3) else None,
            }
    result["app_summary"] = categories
    for name in ("Native Heap", "Dalvik Heap", "Ashmem", "Gfx dev", "EGL mtrack", "GL mtrack", ".so mmap"):
        match = re.search(
            r"^\s*" + re.escape(name) + r"\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)",
            text, re.M,
        )
        if match:
            result[name] = {
                "pss_kb": int(match.group(1)), "private_dirty_kb": int(match.group(2)),
                "private_clean_kb": int(match.group(3)), "swap_pss_kb": int(match.group(4)),
                "rss_kb": int(match.group(5)),
            }
    return result


def parse_gfxinfo(text: str) -> dict:
    result = {}
    patterns = {
        "frames": r"Total frames rendered:\s+(\d+)",
        "janky": r"Janky frames:\s+(\d+)",
        "janky_pct": r"Janky frames:\s+\d+\s+\(([\d.]+)%\)",
        "p50_ms": r"50th percentile:\s+(\d+)ms",
        "p90_ms": r"90th percentile:\s+(\d+)ms",
        "p99_ms": r"99th percentile:\s+(\d+)ms",
        "gpu_p50_ms": r"50th gpu percentile:\s+(\d+)ms",
        "gpu_p90_ms": r"90th gpu percentile:\s+(\d+)ms",
        "gpu_p99_ms": r"99th gpu percentile:\s+(\d+)ms",
        "graphic_buffer_kb": r"Total allocated by GraphicBufferAllocator \(estimate\):\s+([\d.]+) KB",
    }
    for key, pattern in patterns.items():
        match = re.search(pattern, text)
        if match:
            result[key] = float(match.group(1))
    return result


def parse_gpu_service(text: str, pid: int) -> int | None:
    match = re.search(rf"Proc {pid} total:\s+(\d+)", text)
    return int(match.group(1)) if match else None


def parse_fps_log(text: str, start: datetime | None, end: datetime | None) -> list[dict]:
    rows = []
    pattern = re.compile(
        r"fps:\s*([\d.]+)\s*\((\d+) frames in ([\d.]+) s,\s*([\d.]+) ms average,\s*"
        r"worst ([\d.]+) ms, CPU do processador de comandos\s*([\d.-]+) ms por quadro\)"
    )
    for line in text.splitlines():
        match = pattern.search(line)
        if not match:
            continue
        year = start.year if start else datetime.now().year
        try:
            stamp = datetime.strptime(f"{year}-{line[:18]}", "%Y-%m-%d %H:%M:%S.%f")
        except ValueError:
            continue
        if start and stamp < start:
            continue
        if end and stamp > end:
            continue
        rows.append({
            "timestamp": stamp.isoformat(), "fps": float(match.group(1)),
            "frames": int(match.group(2)), "window_s": float(match.group(3)),
            "mean_ms": float(match.group(4)), "worst_ms": float(match.group(5)),
            "command_cpu_ms": float(match.group(6)),
        })
    return rows


def _remote_profile_paths() -> tuple[str, str]:
    suffix = f"{os.getpid()}-{time.time_ns()}"
    return (
        f"{REMOTE_CONFIG_DIR}/borderlands-menu-profile-{suffix}.pbtxt",
        f"{REMOTE_TRACE_DIR}/borderlands-menu-profile-{suffix}.pb",
    )


def _run_trace_smoke(args: argparse.Namespace) -> tuple[int, int, str]:
    config = build_perfetto_config(1000, args.package)
    config_remote, trace_remote = _remote_profile_paths()
    with tempfile.TemporaryDirectory(prefix="menu-profile-preflight-") as temporary:
        root = Path(temporary)
        config_path = root / "trace.pbtxt"
        trace_path = root / "trace.pb"
        config_path.write_text(config, encoding="utf-8")
        try:
            run_adb(args, "push", str(config_path), config_remote, timeout=30)
            remote(args, f"chmod 644 {shlex.quote(config_remote)}", timeout=10)
            remote(args, f"rm -f {shlex.quote(trace_remote)}", timeout=10, check=False)
            result = run_adb(
                args, "shell", "perfetto", "--txt", "-c", config_remote,
                "-o", trace_remote, timeout=30, check=False,
            )
            if result.returncode == 0:
                run_adb(args, "pull", trace_remote, str(trace_path), timeout=30)
            size = trace_path.stat().st_size if trace_path.exists() else 0
            error = result.stderr.strip()
        finally:
            remote(
                args,
                f"rm -f {shlex.quote(config_remote)} {shlex.quote(trace_remote)}",
                timeout=10, check=False,
            )
    return result.returncode, size, error


def preflight(args: argparse.Namespace) -> dict:
    result = {"ok": False, "package": args.package, "serial": args.serial}
    try:
        state = run_adb(args, "get-state", timeout=10).stdout.strip()
        if state != "device":
            raise RuntimeError(f"ADB state is {state!r}")
        perfetto = remote(args, "command -v perfetto", timeout=10).stdout.strip()
        remote(args, "command -v dumpsys", timeout=10)
        remote(args, f"test -f {shlex.quote(args.toml)}", timeout=10)
        with tempfile.TemporaryDirectory(prefix="menu-profile-config-") as temporary:
            config_path = Path(temporary) / "borderlands.toml"
            run_adb(args, "pull", args.toml, str(config_path), timeout=30)
            config_hash = sha256_file(config_path)
            config = tomllib.loads(config_path.read_text(encoding="utf-8"))
        trace_rc, trace_bytes, trace_error = _run_trace_smoke(args)
        if trace_rc != 0:
            raise RuntimeError(trace_error or f"Perfetto preflight returned {trace_rc}")
        if trace_bytes <= 0:
            raise RuntimeError("Perfetto produced an empty trace")
        result.update({
            "ok": True, "perfetto": perfetto, "toml_sha256": config_hash,
            "trace_bytes": trace_bytes,
            "gpu_command_wait_untimed": config.get("gpu_command_wait_untimed", False),
            "perf_baseline": config.get("perf_baseline", False),
        })
    except (OSError, subprocess.SubprocessError, RuntimeError, ValueError,
            tomllib.TOMLDecodeError) as exc:
        result["error"] = str(exc)
    return result


def _ensure_fresh_out(path: Path) -> None:
    if path.exists():
        if not path.is_dir():
            raise RuntimeError(f"output path is not a directory: {path}")
        if any(path.iterdir()):
            raise RuntimeError(f"output directory must be empty: {path}")
    else:
        path.mkdir(parents=True)


def _screencap(args: argparse.Namespace, path: Path) -> None:
    result = subprocess.run(
        adb_command(args, "exec-out", "screencap", "-p"),
        check=True, capture_output=True, timeout=30,
    )
    path.write_bytes(result.stdout)


def _observe_menu(path: Path) -> dict:
    with Image.open(path) as image:
        observation = gameplay_watch.observe(image.convert("RGB"))
    return {
        "state": observation.state,
        "features": observation.features.__dict__,
    }


def _verify_menu(args: argparse.Namespace, out: Path, pid: str,
                 timeout: float | None = None) -> list[dict]:
    observations = []
    consecutive = 0
    menu_timeout = timeout if timeout is not None else args.menu_timeout
    deadline = time.monotonic() + menu_timeout
    index = 0
    while time.monotonic() < deadline:
        if pidof(args) != pid:
            raise RuntimeError("app exited or restarted during menu verification")
        path = out / f"menu_check_{index:02d}.png"
        _screencap(args, path)
        current = _observe_menu(path)
        current["elapsed_s"] = round(menu_timeout - (deadline - time.monotonic()), 3)
        observations.append(current)
        consecutive = consecutive + 1 if current["state"] == "main_menu" else 0
        if consecutive >= 2:
            (out / "menu_before_profile.png").write_bytes(path.read_bytes())
            return observations
        index += 1
        time.sleep(1.2)
    last = observations[-1]["state"] if observations else "no screenshot"
    raise RuntimeError(f"MAIN MENU was not verified twice; last state={last}")


def _cold_start_and_reach(args: argparse.Namespace, out: Path,
                          result: dict) -> None:
    """Force-stop, cold-start, and run the verified title-card watcher."""
    run_adb(args, "shell", "am", "force-stop", args.package, timeout=30)
    run_adb(
        args, "shell", "am", "start", "-W", "-n",
        f"{args.package}/.BorderlandsActivity",
        timeout=60,
    )

    watch_dir = out / "watch"
    watch_dir.mkdir(parents=True, exist_ok=True)
    log_path = out / "title_watch.log"
    command = [
        sys.executable, "-B",
        str(Path(__file__).resolve().parent / "title_watch.py"),
        "--out", str(watch_dir),
        "--package", args.package,
        "--max-seconds", str(args.title_watch_seconds),
    ]
    if args.serial:
        command += ["--serial", args.serial]
    result["title_watch"] = {"command": command, "returncode": None,
                             "log": str(log_path)}
    try:
        with log_path.open("w", encoding="utf-8") as stream:
            completed = subprocess.run(
                command,
                stdout=stream,
                stderr=subprocess.STDOUT,
                timeout=args.title_watch_seconds + 60,
                check=False,
            )
    except (OSError, subprocess.SubprocessError) as exc:
        raise RuntimeError(f"title watcher failed to start: {exc}") from exc
    result["title_watch"]["returncode"] = completed.returncode
    if completed.returncode != 0:
        tail = "\n".join(
            log_path.read_text(encoding="utf-8", errors="replace").splitlines()[-20:]
        )
        raise RuntimeError(
            f"title watcher exited {completed.returncode}; see {log_path}\n{tail}"
        )


def _dump(args: argparse.Namespace, out: Path, name: str, command: str,
          optional: bool = False) -> None:
    try:
        result = remote(args, command, timeout=60)
        (out / name).write_text(result.stdout, encoding="utf-8")
    except (OSError, subprocess.SubprocessError) as exc:
        if not optional:
            raise
        (out / name).write_text(f"unavailable: {exc}\n", encoding="utf-8")


def _sample(args: argparse.Namespace, out: Path, index: int, elapsed: float,
            pid: str, heavy: bool) -> dict:
    if pidof(args) != pid:
        raise RuntimeError(f"app exited or restarted at sample {index}")
    encoded = base64.b64encode(PROC_SCRIPT.encode("utf-8")).decode("ascii")
    result = remote(args, f"echo {encoded} | base64 -d | sh -s -- {pid}", timeout=60)
    path = out / "telemetry" / f"sample_{index:02d}.txt"
    path.write_text(result.stdout, encoding="utf-8")
    record = {
        "index": index, "elapsed_s": round(elapsed, 3), "unix_s": time.time(),
        "pid": pid, "telemetry_file": str(path),
    }
    if heavy:
        _dump(args, out, f"meminfo_{index:02d}.txt", f"dumpsys meminfo {args.package}")
        _dump(args, out, f"gfxinfo_{index:02d}.txt", f"dumpsys gfxinfo {args.package}")
    return record


def _restore_config(args: argparse.Namespace, out: Path, before_hash: str) -> dict:
    restored = out / "config.restored.toml"
    run_adb(args, "push", str(out / "config.before.toml"), args.toml, timeout=30)
    run_adb(args, "pull", args.toml, str(restored), timeout=30)
    restored_hash = sha256_file(restored)
    if restored_hash != before_hash:
        raise RuntimeError(
            f"restored TOML hash differs: expected {before_hash}, got {restored_hash}"
        )
    return {"config_restore_ok": True, "config_restored_sha256": restored_hash}


def next_sample_target(target_s: float, interval_s: float, duration_s: float,
                       elapsed_s: float) -> float:
    next_target = min(duration_s, target_s + interval_s)
    if next_target <= elapsed_s:
        # Never catch up missed slots after a slow dump; keep the final boundary
        # anchored to the requested duration instead.
        next_target = min(duration_s, elapsed_s + interval_s)
    return next_target


def validate_override(cvar: str | None, value: str | None) -> tuple[str, str] | None:
    if not cvar and not value:
        return None
    if not cvar or not value:
        raise ValueError("--cvar and --value must be supplied together")
    return android_cvar.parse_assignment(f"{cvar}={value}")


def _apply_override_config(args: argparse.Namespace, out: Path,
                           before_text: str, override: tuple[str, str],
                           result: dict) -> None:
    effective = out / "config.effective.toml"
    effective.write_text(
        android_cvar.update(
            before_text, [f"{override[0]}={override[1]}"]
        ),
        encoding="utf-8",
    )
    run_adb(args, "push", str(effective), args.toml, timeout=30)
    device_config = out / "config.device.toml"
    run_adb(args, "pull", args.toml, str(device_config), timeout=30)
    effective_hash = sha256_file(effective)
    if sha256_file(device_config) != effective_hash:
        raise RuntimeError("on-device TOML differs from the effective override config")
    result["config_effective_sha256"] = effective_hash


def capture(args: argparse.Namespace) -> int:
    try:
        override = validate_override(args.cvar, args.value)
    except ValueError as exc:
        print(str(exc), file=sys.stderr)
        return 2
    if not 5 <= args.duration <= 300:
        print("duration must be in 5..300 seconds", file=sys.stderr)
        return 2
    if not 1 <= args.sample_interval <= args.duration:
        print("sample interval must be in 1..duration seconds", file=sys.stderr)
        return 2
    out = Path(args.out)
    try:
        _ensure_fresh_out(out)
    except RuntimeError as exc:
        print(str(exc), file=sys.stderr)
        return 2

    check = preflight(args)
    (out / "preflight.json").write_text(json.dumps(check, indent=2) + "\n", encoding="utf-8")
    if not check["ok"]:
        print(f"preflight failed: {check.get('error')}", file=sys.stderr)
        return 2

    pid = pidof(args)
    if not override and not pid:
        print("app is not running; reach and verify MAIN MENU first", file=sys.stderr)
        return 2

    result = {
        "package": args.package, "serial": args.serial, "pid": pid,
        "duration_s": args.duration, "sample_interval_s": args.sample_interval,
        "config_before_sha256": check["toml_sha256"], "samples": [],
        "override": {"cvar": override[0], "value": override[1]} if override else None,
        "menu_observations": [], "trace": {}, "cleanup": {},
    }
    perf = None
    config_remote = ""
    trace_remote = ""
    owns_session = False
    before_hash = check["toml_sha256"]
    try:
        run_adb(args, "pull", args.toml, str(out / "config.before.toml"), timeout=30)
        before_hash = sha256_file(out / "config.before.toml")
        if before_hash != check["toml_sha256"]:
            raise RuntimeError("TOML changed between preflight and capture")
        if override:
            owns_session = True
            _apply_override_config(
                args, out,
                (out / "config.before.toml").read_text(encoding="utf-8"),
                override, result,
            )
            result["cold_boot"] = {"forced_stop": True, "launch": True,
                                   "menu_verified": False}
            _cold_start_and_reach(args, out, result)
            pid = pidof(args)
            if not pid:
                raise RuntimeError("app did not start during the cold boot")
            result["pid"] = pid
            result["cold_boot"]["pid"] = pid
        else:
            result["cold_boot"] = {"forced_stop": False, "launch": False,
                                   "menu_verified": False}
        result["menu_observations"] = _verify_menu(
            args, out, pid,
            max(args.menu_timeout, 120.0) if override else args.menu_timeout,
        )
        result["cold_boot"]["menu_verified"] = True
        (out / "telemetry").mkdir()
        _dump(args, out, "pre_meminfo.txt", f"dumpsys meminfo {args.package}")
        _dump(args, out, "pre_gfxinfo.txt", f"dumpsys gfxinfo {args.package}")
        _dump(args, out, "pre_thermalservice.txt", "dumpsys thermalservice", optional=True)
        _dump(args, out, "pre_gpu_service.txt", "dumpsys gpu", optional=True)

        trace_duration_ms = int((args.duration + 10) * 1000)
        config_path = out / "perfetto-menu.pbtxt"
        config_path.write_text(build_perfetto_config(trace_duration_ms, args.package), encoding="utf-8")
        trace_path = out / "menu-profile.perfetto-trace"
        config_remote, trace_remote = _remote_profile_paths()
        run_adb(args, "push", str(config_path), config_remote, timeout=30)
        remote(args, f"chmod 644 {shlex.quote(config_remote)}", timeout=10)
        remote(args, f"rm -f {shlex.quote(trace_remote)}", timeout=10, check=False)
        with (out / "perfetto-command.log").open("wb") as command_log:
            perf = subprocess.Popen(
                adb_command(
                    args, "shell", "perfetto", "--txt", "-c", config_remote,
                    "-o", trace_remote,
                ),
                stdout=command_log, stderr=subprocess.STDOUT,
            )
        time.sleep(1.0)
        if perf.poll() is not None:
            raise RuntimeError(
                f"Perfetto exited early ({perf.returncode}); see {out / 'perfetto-command.log'}"
            )
        _dump(args, out, "perfetto-session-start.txt", "perfetto --query", optional=True)
        start = time.monotonic()
        result["trace"]["start_unix_s"] = time.time()
        result["trace"]["device_start_date"] = remote(
            args, "date '+%Y-%m-%d %H:%M:%S.000'", timeout=10
        ).stdout.strip()
        result["trace"]["configured_duration_ms"] = trace_duration_ms
        target_s = 0.0
        index = 0
        window_elapsed_s = 0.0
        while True:
            delay = start + target_s - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            elapsed = time.monotonic() - start
            midpoint = abs(target_s - args.duration / 2.0) <= args.sample_interval
            final = target_s >= args.duration
            window_elapsed_s = elapsed
            result["samples"].append(
                _sample(args, out, index, elapsed, pid, heavy=(midpoint or final))
            )
            if final:
                break
            index += 1
            target_s = next_sample_target(
                target_s, args.sample_interval, args.duration,
                time.monotonic() - start,
            )
        _screencap(args, out / "menu_after_profile.png")
        after = _observe_menu(out / "menu_after_profile.png")
        result["menu_after"] = after
        result["trace"]["telemetry_elapsed_s"] = window_elapsed_s
        result["trace"]["device_end_date"] = remote(
            args, "date '+%Y-%m-%d %H:%M:%S.000'", timeout=10
        ).stdout.strip()
        _dump(args, out, "post_thermalservice.txt", "dumpsys thermalservice", optional=True)
        _dump(args, out, "post_gpu_service.txt", "dumpsys gpu", optional=True)
        returncode = perf.wait(timeout=args.duration + 40)
        result["trace"]["returncode"] = returncode
        if returncode != 0:
            raise RuntimeError(f"Perfetto returned {returncode}")
        run_adb(args, "pull", trace_remote, str(trace_path), timeout=120)
        result["trace"]["bytes"] = trace_path.stat().st_size
        result["trace"]["sha256"] = sha256_file(trace_path)
        if result["trace"]["bytes"] <= 0:
            raise RuntimeError("Perfetto trace is empty")
        result["trace"]["status"] = "captured"
        if after["state"] != "main_menu":
            raise RuntimeError(f"menu changed during capture; final state={after['state']}")
    except Exception as exc:
        result["error"] = f"{type(exc).__name__}: {exc}"
        if perf is not None and perf.poll() is None:
            try:
                perf.wait(timeout=args.duration + 40)
                result["trace"]["returncode_after_error_wait"] = perf.returncode
                result["trace"]["status"] = "partial"
            except Exception as cleanup_exc:
                result["trace"]["cleanup_error"] = str(cleanup_exc)
        if perf is not None and trace_remote:
            try:
                run_adb(
                    args, "pull", trace_remote,
                    str(out / "menu-profile.partial.perfetto-trace"),
                    timeout=120, check=False,
                )
            except Exception as cleanup_exc:
                result["trace"]["partial_pull_error"] = str(cleanup_exc)
    finally:
        if config_remote or trace_remote:
            remote(
                args,
                f"rm -f {shlex.quote(config_remote)} {shlex.quote(trace_remote)}",
                timeout=10, check=False,
            )
        if owns_session:
            try:
                run_adb(args, "shell", "am", "force-stop", args.package, timeout=30)
                result["cleanup"]["app_stopped"] = not pidof(args)
            except Exception as exc:
                result["cleanup"]["app_stop_error"] = str(exc)
            try:
                with (out / "logcat.txt").open("wb") as output:
                    subprocess.run(
                        adb_command(args, "logcat", "-d", "-v", "threadtime"),
                        check=True, stdout=output, stderr=subprocess.PIPE, timeout=120,
                    )
            except Exception as exc:
                result["cleanup"]["logcat_error"] = str(exc)
            try:
                result["cleanup"].update(_restore_config(args, out, before_hash))
            except Exception as exc:
                result["cleanup"]["config_restore_error"] = str(exc)
        result["finished_unix_s"] = time.time()
        (out / "capture_result.json").write_text(
            json.dumps(result, indent=2) + "\n", encoding="utf-8"
        )
    print(json.dumps(result, indent=2))
    if result.get("error"):
        return 2
    if owns_session and not result["cleanup"].get("config_restore_ok"):
        return 3
    return 0


def add_common(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--serial", default=os.environ.get("ADB_SERIAL"))
    parser.add_argument("--adb", default=os.environ.get("ADB", "adb"))
    parser.add_argument("--package", default=DEFAULT_PACKAGE)
    parser.add_argument("--toml", default=DEFAULT_TOML)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)
    preflight_parser = subparsers.add_parser("preflight", help="validate tracing without booting the app")
    add_common(preflight_parser)
    capture_parser = subparsers.add_parser("capture", help="profile an already-running verified MAIN MENU")
    add_common(capture_parser)
    capture_parser.add_argument("--out", required=True)
    capture_parser.add_argument("--duration", type=float, default=30.0)
    capture_parser.add_argument("--sample-interval", type=float, default=5.0)
    capture_parser.add_argument("--menu-timeout", type=float, default=15.0)
    capture_parser.add_argument("--title-watch-seconds", type=float, default=240.0,
                                help="title_watch.py cold-boot budget for --cvar captures")
    capture_parser.add_argument("--cvar", help="single runtime CVAR override for this capture")
    capture_parser.add_argument("--value", help="typed TOML value for --cvar")
    args = parser.parse_args()
    if args.command == "preflight":
        result = preflight(args)
        print(json.dumps(result, indent=2))
        return 0 if result["ok"] else 2
    if args.menu_timeout <= 0 or args.title_watch_seconds <= 0:
        parser.error("--menu-timeout and --title-watch-seconds must be positive")
    return capture(args)


if __name__ == "__main__":
    sys.exit(main())
