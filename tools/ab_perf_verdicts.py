#!/usr/bin/env python3
"""Performance and cross-arm image verdicts for Android A/B campaigns."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import statistics
import sys
from typing import Any

from PIL import Image, ImageChops, ImageStat

from run_log_verify import discover_logs
from summarize_pipeline_pressure import PressureStats, parse_pressure_log


FPS_RE = re.compile(
    r"fps:\s*(?P<fps>[0-9.]+)\s*\((?P<frames>\d+) frames in "
    r"(?P<seconds>[0-9.]+) s,\s*(?P<average_ms>[0-9.]+) ms average, "
    r"worst (?P<worst_ms>[0-9.]+) ms, CPU do processador de comandos "
    r"(?P<cpu_ms>-?[0-9.]+) ms por quadro\)"
)
HUD_READY_RE = re.compile(r"\[borderlands\]\[state\]\s+hud_ready\b")

DEFAULT_PERFORMANCE_POLICY = {
    "primary_metric": "mean_frame_ms",
    "guardrails_pct": {
        "mean_frame_ms": 5.0,
        "mean_command_cpu_ms": 5.0,
        "max_window_worst_ms": 10.0,
    },
    "noise_band_pct": 5.0,
    "warmup_samples": 1,
    "min_samples": 2,
}
DEFAULT_IMAGE_POLICY = {
    "required_by_target": {
        "post-confirm": ["confirm_char.png"],
        "gameplay-hud": ["confirm_char.png"],
    },
    "optional": [],
    "diagnostic_by_target": {},
    "comparison_size": 128,
    "max_mean_absolute_error": 12.0,
    "max_rmse": 24.0,
    "max_dhash_distance": 8,
}


def _finite_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def parse_fps_log(text: str, warmup_samples: int = 1,
                  min_samples: int = 2) -> dict:
    """Parse stable post-HUD FPS windows, excluding the first warmup window."""
    if warmup_samples < 0 or min_samples < 1:
        raise ValueError("warmup_samples must be nonnegative and min_samples positive")
    hud_seen = False
    post_hud = []
    for raw_line in text.splitlines():
        if HUD_READY_RE.search(raw_line):
            hud_seen = True
            continue
        if not hud_seen:
            continue
        match = FPS_RE.search(raw_line)
        if match:
            sample = {key: float(value) for key, value in match.groupdict().items()}
            if sample["frames"] > 0 and sample["seconds"] > 0:
                post_hud.append(sample)
    samples = post_hud[warmup_samples:]
    if len(samples) < min_samples:
        return {
            "status": "inconclusive",
            "reason": ("need at least {} post-HUD samples after {} warmup samples; found {}"
                       .format(min_samples, warmup_samples, len(samples))),
            "sample_count": len(samples),
            "samples": samples,
        }
    frames = sum(sample["frames"] for sample in samples)
    seconds = sum(sample["seconds"] for sample in samples)
    cpu_samples = [sample for sample in samples if sample["cpu_ms"] >= 0.0]
    cpu_frame_count = sum(sample["frames"] for sample in cpu_samples)
    mean_cpu = (sum(sample["cpu_ms"] * sample["frames"] for sample in cpu_samples) /
                cpu_frame_count if cpu_frame_count else None)
    return {
        "status": "ok",
        "sample_count": len(samples),
        "frames": frames,
        "seconds": seconds,
        "fps": frames / seconds,
        "mean_frame_ms": seconds * 1000.0 / frames,
        "mean_command_cpu_ms": mean_cpu,
        "max_window_worst_ms": max(sample["worst_ms"] for sample in samples),
        "samples": samples,
    }


def read_run_performance(run_dir: Path, warmup_samples: int = 1,
                         min_samples: int = 2) -> dict:
    run_dir = Path(run_dir)
    logs = discover_logs(run_dir / "logs")
    if not logs:
        logs = discover_logs(run_dir)
    chunks = []
    pressure = PressureStats()
    seen_pressure_lines: set[str] = set()
    for path in logs:
        try:
            with path.open("r", encoding="utf-8", errors="replace") as stream:
                for line in stream:
                    chunks.append(line)
                    pressure.merge(parse_pressure_log(line, seen_pressure_lines))
        except OSError:
            continue
    result = parse_fps_log("".join(chunks), warmup_samples, min_samples)
    result["pipeline_pressure"] = pressure.to_dict()
    result["log_files"] = [str(path) for path in logs]
    return result


def paired_metric(pairs: list[dict], metric: str, guardrail_pct: float,
                  noise_band_pct: float = 5.0) -> dict:
    """Compare treatment/control within each pair; lower values are better."""
    if len(pairs) < 2:
        return {"status": "inconclusive", "reason": "at least two complete pairs required",
                "metric": metric, "guardrail_pct": guardrail_pct}
    controls = []
    treatments = []
    deltas = []
    for pair in pairs:
        control = pair.get("control", {}).get(metric)
        treatment = pair.get("treatment", {}).get(metric)
        if not _finite_number(control) or control <= 0 or not _finite_number(treatment):
            return {"status": "inconclusive", "reason": "missing or invalid paired metric",
                    "metric": metric, "guardrail_pct": guardrail_pct}
        controls.append(float(control))
        treatments.append(float(treatment))
        deltas.append((float(treatment) - float(control)) / float(control) * 100.0)
    median_delta = statistics.median(deltas)
    if median_delta > guardrail_pct:
        status = "regressed"
    elif median_delta < -noise_band_pct:
        status = "improved"
    else:
        status = "no_regression"
    return {
        "status": status,
        "metric": metric,
        "control": controls,
        "treatment": treatments,
        "deltas_pct": deltas,
        "median_delta_pct": median_delta,
        "guardrail_pct": guardrail_pct,
        "noise_band_pct": noise_band_pct,
    }


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _dhash(image: Image.Image) -> int:
    pixels = image.convert("L").resize((9, 8), Image.Resampling.LANCZOS)
    value = 0
    for y in range(8):
        for x in range(8):
            value = (value << 1) | int(pixels.getpixel((x, y)) > pixels.getpixel((x + 1, y)))
    return value


def compare_images(control_path: Path, treatment_path: Path,
                   policy: dict | None = None, diff_path: Path | None = None) -> dict:
    policy = {**DEFAULT_IMAGE_POLICY, **(policy or {})}
    control_path = Path(control_path)
    treatment_path = Path(treatment_path)
    result = {
        "control": str(control_path),
        "treatment": str(treatment_path),
        "status": "inconclusive",
    }
    if not control_path.is_file() or not treatment_path.is_file():
        result["reason"] = "one or both images are missing"
        return result
    try:
        with Image.open(control_path) as source:
            control = source.convert("RGB")
        with Image.open(treatment_path) as source:
            treatment = source.convert("RGB")
    except (OSError, ValueError) as exc:
        result["reason"] = "cannot decode image: {}".format(exc)
        return result
    result.update({
        "control_sha256": _sha256(control_path),
        "treatment_sha256": _sha256(treatment_path),
        "control_size": list(control.size),
        "treatment_size": list(treatment.size),
    })
    if control.size != treatment.size:
        result["status"] = "fail"
        result["reason"] = "dimensions differ"
        return result
    size = int(policy["comparison_size"])
    control.thumbnail((size, size), Image.Resampling.LANCZOS)
    treatment.thumbnail((size, size), Image.Resampling.LANCZOS)
    difference = ImageChops.difference(control, treatment)
    stats = ImageStat.Stat(difference)
    mae = sum(stats.mean) / len(stats.mean)
    rmse = sum(stats.rms) / len(stats.rms)
    distance = (_dhash(control) ^ _dhash(treatment)).bit_count()
    result.update({
        "mean_absolute_error": mae,
        "rmse": rmse,
        "dhash_distance": distance,
        "thresholds": {
            "mean_absolute_error": policy["max_mean_absolute_error"],
            "rmse": policy["max_rmse"],
            "dhash_distance": policy["max_dhash_distance"],
        },
    })
    reasons = []
    if mae > policy["max_mean_absolute_error"]:
        reasons.append("mean absolute error")
    if rmse > policy["max_rmse"]:
        reasons.append("RMSE")
    if distance > policy["max_dhash_distance"]:
        reasons.append("perceptual hash")
    result["status"] = "fail" if reasons else "pass"
    result["reason"] = "; ".join(reasons) if reasons else "within image thresholds"
    if diff_path is not None:
        diff_path = Path(diff_path)
        diff_path.parent.mkdir(parents=True, exist_ok=True)
        difference.save(diff_path)
        result["diff"] = str(diff_path)
    return result


def evaluate_campaign(records: list[dict], target: str, config_ok: bool = True,
                      performance_policy: dict | None = None,
                      image_policy: dict | None = None) -> dict:
    performance_policy = {**DEFAULT_PERFORMANCE_POLICY, **(performance_policy or {})}
    image_policy = {**DEFAULT_IMAGE_POLICY, **(image_policy or {})}
    grouped: dict[int, dict[str, dict]] = {}
    for record in records:
        pair = record.get("pair")
        role = record.get("role")
        if isinstance(pair, int) and role in {"control", "treatment"}:
            grouped.setdefault(pair, {})[role] = record
    pairs = [{"pair": pair, **roles} for pair, roles in sorted(grouped.items())
             if set(roles) == {"control", "treatment"}]
    complete = len(pairs) * 2 == len(records) and len(pairs) >= 2

    correctness_reasons = [
        "pair {} {} classified {}".format(record.get("pair"), record.get("role"),
                                          record.get("classification"))
        for record in records if record.get("classification") != "passed"
    ]
    correctness = {
        "status": ("fail" if correctness_reasons else
                   "pass" if complete else "inconclusive"),
        "reasons": correctness_reasons,
    }
    if not complete:
        correctness["reasons"].append("campaign does not contain complete pairs")

    metric_pairs = [{
        "pair": pair["pair"],
        "control": pair["control"].get("performance", {}),
        "treatment": pair["treatment"].get("performance", {}),
    } for pair in pairs]
    metric_verdicts = {}
    for metric, guardrail in performance_policy["guardrails_pct"].items():
        metric_verdicts[metric] = paired_metric(
            metric_pairs, metric, guardrail, performance_policy["noise_band_pct"])
    statuses = {verdict["status"] for verdict in metric_verdicts.values()}
    if "regressed" in statuses:
        performance_status = "regressed"
    elif "inconclusive" in statuses:
        performance_status = "inconclusive"
    elif metric_verdicts[performance_policy["primary_metric"]]["status"] == "improved":
        performance_status = "improved"
    else:
        performance_status = "no_regression"
    performance = {
        "status": performance_status,
        "primary_metric": performance_policy["primary_metric"],
        "metrics": metric_verdicts,
        "policy": performance_policy,
    }

    required_images = image_policy["required_by_target"].get(target, [])
    diagnostic_images = image_policy.get("diagnostic_by_target", {}).get(target, [])
    image_results = []
    diagnostic_results = []
    for pair in pairs:
        pair_number = pair["pair"]
        control_dir = Path(pair["control"].get("run_dir", ""))
        treatment_dir = Path(pair["treatment"].get("run_dir", ""))
        names = list(required_images)
        for name in image_policy.get("optional", []):
            if (control_dir / name).is_file() and (treatment_dir / name).is_file():
                names.append(name)
        for destination, selected in ((image_results, names),
                                      (diagnostic_results, diagnostic_images)):
            for name in dict.fromkeys(selected):
                result = compare_images(
                    control_dir / name, treatment_dir / name, image_policy,
                    control_dir / (name + ".treatment-diff.png"))
                result.update({"pair": pair_number, "name": name})
                destination.append(result)
    image_statuses = {result["status"] for result in image_results}
    if "fail" in image_statuses:
        images_status = "fail"
    elif not image_results or "inconclusive" in image_statuses:
        images_status = "inconclusive"
    else:
        images_status = "pass"
    images = {
        "status": images_status,
        "policy": image_policy,
        "comparisons": image_results,
        "diagnostics": diagnostic_results,
    }

    if (correctness["status"] == "fail" or performance_status == "regressed" or
            images_status == "fail"):
        screen_status = "reject"
        recommendation = "reject"
    elif not config_ok or not complete or performance_status == "inconclusive" or \
            images_status == "inconclusive":
        screen_status = "inconclusive"
        recommendation = "inconclusive"
    else:
        screen_status = "pass"
        recommendation = ("eligible_for_confirmation" if performance_status == "improved"
                          else "keep_default_off")
    return {
        "correctness": correctness,
        "performance": performance,
        "images": images,
        "screen": {
            "status": screen_status,
            "recommendation": recommendation,
            "note": ("A passing neutral screen is not an FPS improvement or promotion; "
                     "an improvement still requires the four-pair confirmation campaign."),
        },
    }


def evaluate_campaign_dir(campaign_dir: Path) -> dict:
    campaign_dir = Path(campaign_dir)
    summary = json.loads((campaign_dir / "summary.json").read_text(encoding="utf-8"))
    plan = json.loads((campaign_dir / "plan.json").read_text(encoding="utf-8"))
    settings = plan.get("settings", {})
    config_ok = bool(summary.get("infrastructure_ok") and summary.get("config", {}).get("ok"))
    return evaluate_campaign(
        summary.get("records", []), settings.get("target", "post-confirm"), config_ok,
        settings.get("performance_policy"), settings.get("image_policy"))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("campaign_dir", type=Path)
    parser.add_argument("--json", action="store_true", help="emit JSON instead of text")
    args = parser.parse_args(argv)
    try:
        verdict = evaluate_campaign_dir(args.campaign_dir)
        output = args.campaign_dir / "verdicts.json"
        output.write_text(json.dumps(verdict, indent=2, sort_keys=True) + "\n",
                          encoding="utf-8")
    except (OSError, ValueError, KeyError, json.JSONDecodeError) as exc:
        print("A/B verdicts: error: {}".format(exc), file=sys.stderr)
        return 2
    if args.json:
        print(json.dumps(verdict, indent=2, sort_keys=True))
    else:
        print("screen: {} ({})".format(verdict["screen"]["status"],
                                       verdict["screen"]["recommendation"]))
        print("performance: {}".format(verdict["performance"]["status"]))
        print("images: {}".format(verdict["images"]["status"]))
        print("verdicts: {}".format(output))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
