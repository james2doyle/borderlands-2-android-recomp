#!/usr/bin/env python3
"""Repeated, counterbalanced Android one-CVAR A/B runs.

Control runs omit BL_TEST_CVAR and BL_TEST_VALUE. Treatment runs set both.
Every invocation receives identical GP_TIMES and VERIFY_RUN=0; ADB_SERIAL is
also set when --serial is supplied. Pair 1 is control/treatment (AB), pair 2 is
treatment/control (BA), and so on, giving ABBA counterbalancing across pairs.

The gameplay harness snapshots/restores the real device TOML. This runner
independently records the campaign's original TOML, checks every restoration,
and restores those original bytes if necessary. It never clears app data,
file logs, saves, or caches; the cold-boot harness clears only the logcat ring
before starting live capture.
"""

import argparse
import collections
import contextlib
import datetime
import hashlib
import io
import json
import math
import os
from pathlib import Path
import re
import shlex
import signal
import subprocess
import sys
import time
import tomllib
import unittest
from unittest import mock
import uuid

from ab_perf_verdicts import (
    DEFAULT_IMAGE_POLICY, DEFAULT_PERFORMANCE_POLICY, evaluate_campaign,
    read_run_performance,
)
from run_log_verify import (
    CRASH_STATUSES, TIMEOUT_STATUSES, canonical_milestone, parse_milestones,
)

PACKAGE = "com.borderlands.recomp"
ROOT = Path(__file__).resolve().parent.parent
SCHEMA_VERSION = 1
INVALID_CLASSIFICATIONS = {
    "config_error", "unverified", "infrastructure_error", "harness_error",
    "harness_timeout",
}


class ABError(RuntimeError):
    pass


def _utc_now():
    return datetime.datetime.now(datetime.timezone.utc).isoformat()


def _sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def load_cvar_types():
    """Return declared/defined project and SDK CVAR types by name."""
    type_names = {
        "BOOL": "bool", "INT32": "int32", "INT64": "int64",
        "UINT32": "uint32", "UINT64": "uint64",
        "FLOAT": "float", "DOUBLE": "double", "STRING": "string",
    }
    define_re = re.compile(
        r"REXCVAR_DEFINE_(BOOL|INT32|INT64|UINT32|UINT64|FLOAT|DOUBLE|STRING)"
        r"\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)"
    )
    sources = [ROOT / "src" / "borderlands_cvars.cpp"]
    sdk_source = ROOT / "tools" / "rexglue-sdk-android" / "src"
    if sdk_source.is_dir():
        sources.extend(sorted(sdk_source.rglob("*.cpp")))
    types = {}
    for path in sources:
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for kind, name in define_re.findall(text):
            types[name] = type_names[kind]
    return types


def treatment_value_error(cvar_type, value):
    if cvar_type == "bool":
        return None if isinstance(value, bool) else "must be true or false for this CVAR"
    if cvar_type in {"int32", "int64", "uint32", "uint64"}:
        return None if isinstance(value, int) and not isinstance(value, bool) else "must be an integer"
    if cvar_type in {"float", "double"}:
        valid = isinstance(value, (int, float)) and not isinstance(value, bool)
        return None if valid else "must be a number"
    if cvar_type == "string":
        return None if isinstance(value, str) else "must be a string"
    return "unsupported CVAR type"


def _sha256_file(path):
    path = Path(path)
    if not path.is_file():
        return None
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _atomic_json(path, value):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    with temporary.open("w", encoding="utf-8", newline="\n") as stream:
        json.dump(value, stream, indent=2, sort_keys=True)
        stream.write("\n")
    os.replace(temporary, path)


def _status(value):
    return re.sub(r"[^a-z0-9]+", "_", str(value).lower()).strip("_")


def abba_schedule(pairs):
    """One control and one treatment per pair; odd pairs AB, even pairs BA."""
    schedule = []
    for pair in range(1, pairs + 1):
        roles = ("control", "treatment") if pair % 2 else ("treatment", "control")
        for position, role in enumerate(roles, 1):
            schedule.append({"pair": pair, "position": position, "role": role})
    return schedule


def performance_policy(args):
    return {
        **DEFAULT_PERFORMANCE_POLICY,
        "guardrails_pct": {
            "mean_frame_ms": args.frame_regression_pct,
            "mean_command_cpu_ms": args.cpu_regression_pct,
            "max_window_worst_ms": args.worst_regression_pct,
        },
        "noise_band_pct": args.noise_band_pct,
        "warmup_samples": args.perf_warmup_samples,
    }


def image_policy(args):
    required = {target: list(names) for target, names in
                DEFAULT_IMAGE_POLICY["required_by_target"].items()}
    diagnostics = {target: list(names) for target, names in
                   DEFAULT_IMAGE_POLICY["diagnostic_by_target"].items()}
    if args.target == "continue-hud":
        # A CONTINUE load never shows CLASS SELECT or CONFIRM CHARACTER, so the
        # NEW GAME confirm_char.png gate does not exist. The required image is the
        # title card the replay started from; the HUD frame is diagnostic because
        # the loaded scene and animation timing differ between runs.
        required[args.target] = ["title_card.png"]
        diagnostics[args.target] = ["gameplay_hud.png"]
    elif args.target == "gameplay-hud":
        observations = [float(value) for value in args.gp_times.split()]
        if observations:
            diagnostics[args.target] = ["gp_{:g}s.png".format(max(observations))]
    return {
        **DEFAULT_IMAGE_POLICY,
        "required_by_target": required,
        "diagnostic_by_target": diagnostics,
        "max_mean_absolute_error": args.image_mae,
        "max_rmse": args.image_rmse,
        "max_dhash_distance": args.image_dhash,
    }


def build_plan(args, out_dir):
    schedule = abba_schedule(args.pairs)
    runs = []
    for index, item in enumerate(schedule, 1):
        role = item["role"]
        run_dir = Path(out_dir) / "pair_{:03d}".format(item["pair"]) / role
        env = {
            "GP_TIMES": args.gp_times,
            "NAV_MAX_SECONDS": args.nav_max_seconds,
            "PKG": args.package,
            "TARGET": args.target,
            "VERIFY_RUN": "0",
            "CAPTURE_LOGCAT": "1",
            "MENU_ONLY": "0",
            "ADB": args.adb,
        }
        if args.serial:
            env["ADB_SERIAL"] = args.serial
        if role == "treatment":
            env["BL_TEST_CVAR"] = args.cvar
            env["BL_TEST_VALUE"] = args.treatment_value
        # Identical in every run, so it cannot confound the pair.
        for entry in args.harness_env:
            name, _, value = entry.partition("=")
            if not name or not value:
                raise ABError("--harness-env expects NAME=VALUE, got {!r}".format(entry))
            env[name] = value
        runs.append({
            **item,
            "index": index,
            "run_dir": str(run_dir),
            "environment_changes": env,
        })
    settings = {
        "cvar": args.cvar,
        "control": "harness baseline plus its common settings (override omitted)",
        "treatment_value": args.treatment_value,
        "gp_times": args.gp_times,
        "navigation_duration_seconds": args.duration,
        "target": args.target,
        "inherited_harness_settings": {
            key: os.environ[key] for key in
            ("TITLE_TIMEOUT", "RETRY_AFTER", "A_HOLD_MS") if key in os.environ
        },
        "timeout_seconds": args.timeout,
        "cooldown_seconds": args.cooldown,
        "package": args.package,
        "serial": args.serial,
        "adb": args.adb,
        "capture_logcat": "1",
        "menu_only": "0",
        "required_screenshot_policy": "harness defaults; inherited overrides removed",
        "performance_policy": performance_policy(args),
        "image_policy": image_policy(args),
    }
    canonical = json.dumps(settings, sort_keys=True).encode("utf-8")
    return {
        "schema_version": SCHEMA_VERSION,
        "created_at": _utc_now(),
        "out_dir": str(out_dir),
        "harness": str(args.harness),
        "verifier": str(args.verifier),
        "baseline": str(args.baseline) if args.baseline else None,
        "settings": settings,
        "settings_sha256": _sha256_bytes(canonical),
        "runs": runs,
    }


def summarize(records):
    """Return milestone success distributions using all runs as denominator."""
    summary = {"roles": {}, "pairs": []}
    names = set()
    for record in records:
        names.update(record.get("required_milestones", []))
        names.update(record.get("milestones", {}))
    for role in ("control", "treatment"):
        selected = [record for record in records if record["role"] == role]
        role_summary = {
            "runs": len(selected),
            "classifications": dict(sorted(collections.Counter(
                record["classification"] for record in selected).items())),
            "effective_config_sha256": sorted({
                record.get("config_sha256") for record in selected
                if record.get("config_sha256")
            }),
            "milestones": {},
        }
        for name in sorted(names):
            states = []
            for record in selected:
                state = record.get("milestones", {}).get(name)
                if record["classification"] in INVALID_CLASSIFICATIONS:
                    state = "invalid"
                if state is None and name in record.get("required_milestones", []):
                    # The harness milestones list contains reached names. An
                    # absent required name is a measured failure, not missing
                    # metadata (which is reserved for non-required names).
                    state = "failure"
                states.append(state)
            successes = sum(state == "success" for state in states)
            failures = sum(state in {"failure", "timeout"} for state in states)
            unknown = sum(state == "unknown" for state in states)
            invalid = sum(state == "invalid" for state in states)
            missing = len(selected) - successes - failures - unknown - invalid
            role_summary["milestones"][name] = {
                "successes": successes,
                "failures": failures,
                "unknown": unknown,
                "invalid": invalid,
                "missing": missing,
                "total": len(selected),
                "success_rate": successes / len(selected) if selected else None,
                "known_success_rate": (successes / (successes + failures)
                                       if successes + failures else None),
            }
        summary["roles"][role] = role_summary

    pair_numbers = sorted({record["pair"] for record in records})
    for pair in pair_numbers:
        selected = {record["role"]: record for record in records
                    if record["pair"] == pair}
        comparison = {
            "pair": pair,
            "complete": (set(selected) == {"control", "treatment"} and
                         all(record["classification"] not in INVALID_CLASSIFICATIONS
                             for record in selected.values())),
            "milestones": {},
        }
        for name in sorted(names):
            control = selected.get("control", {}).get("milestones", {}).get(name)
            treatment = selected.get("treatment", {}).get("milestones", {}).get(name)
            control_record = selected.get("control", {})
            treatment_record = selected.get("treatment", {})
            if control is None and name in control_record.get("required_milestones", []):
                control = "failure"
            if treatment is None and name in treatment_record.get("required_milestones", []):
                treatment = "failure"
            if not comparison["complete"]:
                outcome = "invalid"
            elif control == "success" and treatment == "success":
                outcome = "both_success"
            elif treatment == "success" and control not in {None, "unknown"}:
                outcome = "treatment_only"
            elif control == "success" and treatment not in {None, "unknown"}:
                outcome = "control_only"
            elif control in {"failure", "timeout"} and treatment in {"failure", "timeout"}:
                outcome = "neither"
            else:
                outcome = "incomplete"
            comparison["milestones"][name] = {
                "control": control or "missing",
                "treatment": treatment or "missing",
                "outcome": outcome,
            }
        summary["pairs"].append(comparison)
    return summary


def compare_configs(records, original_sha256, cvar=None, treatment_value=None):
    errors = []
    valid_hash = re.compile(r"[0-9a-fA-F]{64}$")
    for record in records:
        label = "pair {} {}".format(record["pair"], record["role"])
        before = record.get("config_before_sha256")
        restored = record.get("config_restored_sha256")
        effective = record.get("config_sha256")
        if before != original_sha256:
            errors.append(label + ": pre-run config differs from campaign original")
        if record.get("config_restore_ok") is not True:
            errors.append(label + ": config_restore_ok is not true")
        if not restored or restored != before:
            errors.append(label + ": restored hash differs from pre-run hash")
        if record.get("actual_after_sha256") != original_sha256:
            errors.append(label + ": device config did not match original after harness")
        if not record.get("runner_restore_ok", False):
            errors.append(label + ": runner could not restore original config")
        if record.get("runner_recovered_config"):
            errors.append(label + ": runner had to recover an unrestored config")
        if record.get("pre_run_config_error"):
            errors.append(label + ": " + record["pre_run_config_error"])
        if not isinstance(effective, str) or not valid_hash.fullmatch(effective):
            errors.append(label + ": effective config_sha256 absent/invalid")

    role_hashes = {}
    for role in ("control", "treatment"):
        hashes = {record.get("config_sha256") for record in records
                  if record["role"] == role and valid_hash.fullmatch(
                      str(record.get("config_sha256", "")))}
        role_hashes[role] = sorted(hashes)
        if len(hashes) != 1:
            errors.append("{} effective config hashes are not identical across runs: {}".format(
                role, ", ".join(sorted(hashes)) or "(none valid)"))
    if (len(role_hashes["control"]) == 1 and
            role_hashes["control"] == role_hashes["treatment"]):
        errors.append("control and treatment effective config hashes are identical; "
                      "the CVAR override had no verified effect")
    if cvar:
        try:
            selected = {role: next(record for record in records
                                   if record["role"] == role)
                        for role in ("control", "treatment")}
            configs = {role: tomllib.loads(
                (Path(record["run_dir"]) / "config.effective.toml").read_text(
                    encoding="utf-8"))
                for role, record in selected.items()}
            keys = set(configs["control"]) | set(configs["treatment"])
            changed = sorted(key for key in keys
                             if configs["control"].get(key) != configs["treatment"].get(key))
            if changed != [cvar]:
                errors.append("effective configs differ in keys other than the treatment: "
                              + ", ".join(changed))
            if treatment_value is not None:
                expected = tomllib.loads("ab_value = " + treatment_value)["ab_value"]
                if configs["treatment"].get(cvar) != expected:
                    errors.append("treatment CVAR value does not match the requested value")
        except StopIteration:
            # An incomplete campaign has no control/treatment pair to parse.
            pass
        except (OSError, ValueError, TypeError) as exc:
            errors.append("cannot compare parsed effective configs: " + str(exc))
    return {
        "ok": not errors,
        "original_sha256": original_sha256,
        "control_effective_sha256": role_hashes["control"],
        "treatment_effective_sha256": role_hashes["treatment"],
        "errors": list(dict.fromkeys(errors)),
    }


def _load_result(run_dir):
    path = Path(run_dir) / "run_result.json"
    if not path.is_file():
        return {}, "run_result.json absent"
    try:
        with path.open("r", encoding="utf-8") as stream:
            result = json.load(stream)
        if not isinstance(result, dict):
            raise ValueError("top-level value is not an object")
        return result, None
    except (OSError, ValueError) as exc:
        return {}, "invalid run_result.json: {}".format(exc)


def _result_valid(result):
    required_fields = (
        "status", "milestones", "required_milestones", "pid",
        "config_sha256", "config_before_sha256", "config_restored_sha256",
        "config_restore_ok", "app_stopped", "log_collection_ok",
        "log_dir", "details",
    )
    required = result.get("required_milestones") if result else None
    return bool(
        result and all(field in result for field in required_fields)
        and isinstance(result.get("details"), dict)
        and isinstance(required, list) and required
        and all(isinstance(name, str) and name for name in required))


def _infrastructure_ok(complete, campaign_error, final_restore_ok, records,
                       config_check):
    return bool(
        complete and config_check.get("ok") and not campaign_error
        and final_restore_ok
        and all(record["result_valid"] and not record["infrastructure_error"]
                and record["classification"] not in INVALID_CLASSIFICATIONS
                for record in records))


def _classify(result, harness_exit, harness_timeout, verifier_exit, config_ok,
              infrastructure_error=None):
    if infrastructure_error:
        return "infrastructure_error"
    status = _status(result.get("status", ""))
    details = result.get("details", {})
    detail_timeout = isinstance(details, dict) and any(
        details.get(key) is True for key in ("timeout", "timed_out", "harness_timeout"))
    if harness_timeout:
        return "harness_timeout"
    if status in TIMEOUT_STATUSES or detail_timeout:
        return "navigation_timeout"
    if not config_ok:
        return "config_error"
    if status in CRASH_STATUSES:
        return "crash"
    if verifier_exit == 2 or not result:
        return "unverified"
    if verifier_exit != 0:
        return "failed"
    if harness_exit != 0:
        return "harness_error"
    return "passed"


def _summary_text(plan, records, config_check, distribution, final_restore_ok,
                  verdicts=None):
    settings = plan["settings"]
    lines = [
        "A/B CVAR: {} (treatment={}; control=baseline/common config)".format(
            settings["cvar"], settings["treatment_value"]),
        "GP_TIMES: {!r}; NAV_MAX_SECONDS={}; TARGET={}; settings_sha256={}".format(
            settings["gp_times"], settings["navigation_duration_seconds"],
            settings["target"], plan["settings_sha256"]),
        "Completed runs: {}/{}".format(len(records), len(plan["runs"])),
        "Config comparison: {}".format("PASS" if config_check["ok"] else "FAIL"),
        "Final original-config restore: {}".format("PASS" if final_restore_ok else "FAIL"),
    ]
    for error in config_check["errors"]:
        lines.append("  CONFIG: " + error)
    if verdicts:
        lines.append("Screen verdict: {} ({})".format(
            verdicts["screen"]["status"], verdicts["screen"]["recommendation"]))
        lines.append("Performance verdict: {}; image verdict: {}; correctness: {}".format(
            verdicts["performance"]["status"], verdicts["images"]["status"],
            verdicts["correctness"]["status"]))
        for name, metric in verdicts["performance"]["metrics"].items():
            median = metric.get("median_delta_pct")
            lines.append("  {:<28} {} median_delta={} guardrail={}%".format(
                name, metric["status"],
                "n/a" if median is None else "{:+.2f}%".format(median),
                metric["guardrail_pct"]))
        for image in verdicts["images"]["comparisons"]:
            if image["status"] != "pass":
                lines.append("  IMAGE pair {} {}: {} - {}".format(
                    image["pair"], image["name"], image["status"], image["reason"]))
    for role in ("control", "treatment"):
        data = distribution["roles"][role]
        lines.append("{}: runs={} classifications={}".format(
            role, data["runs"], json.dumps(data["classifications"], sort_keys=True)))
        for name, milestone in sorted(data["milestones"].items()):
            rate = milestone["success_rate"]
            lines.append("  {:<28} {}/{} success ({}) failures={} invalid={} missing={} unknown={}".format(
                name, milestone["successes"], milestone["total"],
                "{:.1%}".format(rate) if rate is not None else "n/a",
                milestone["failures"], milestone["invalid"], milestone["missing"],
                milestone["unknown"]))
    return "\n".join(lines) + "\n"


class DeviceConfig:
    def __init__(self, adb, serial, package, out_dir):
        self.adb = adb
        self.serial = serial
        self.package = package
        self.out_dir = Path(out_dir)
        self.toml = "/sdcard/Android/data/{}/files/home/borderlands.toml".format(package)

    def _prefix(self):
        cmd = [self.adb]
        if self.serial:
            cmd += ["-s", self.serial]
        return cmd

    def _run(self, args, binary=False):
        kwargs = {"capture_output": True, "check": False}
        if not binary:
            kwargs.update(text=True, errors="replace")
        try:
            return subprocess.run(self._prefix() + args, timeout=30, **kwargs)
        except (OSError, subprocess.TimeoutExpired) as exc:
            raise ABError("adb command failed: {}".format(exc))

    def check(self):
        result = self._run(["get-state"])
        if result.returncode != 0:
            raise ABError("adb device unavailable: " + result.stderr.strip())

    def identity(self):
        properties = {
            "manufacturer": "ro.product.manufacturer",
            "model": "ro.product.model",
            "device": "ro.product.device",
            "soc": "ro.soc.model",
            "platform": "ro.board.platform",
            "build_fingerprint": "ro.build.fingerprint",
            "vendor_build_fingerprint": "ro.vendor.build.fingerprint",
        }
        identity = {"serial": self.serial}
        for name, prop in properties.items():
            result = self._run(["shell", "getprop", prop])
            identity[name] = result.stdout.strip() if result.returncode == 0 else None
        if not identity["serial"]:
            result = self._run(["get-serialno"])
            identity["serial"] = result.stdout.strip() if result.returncode == 0 else None
        return identity

    def driver_state(self):
        external = "/sdcard/Android/data/{}/files/drivers".format(self.package)
        external_listing = self._run(["shell", "ls", "-l", external])
        private_listing = self._run(
            ["shell", "run-as", self.package, "ls", "-l", "files/drivers/turnip"])
        return {
            "external_files": external_listing.stdout.strip()
            if external_listing.returncode == 0 else None,
            "private_files": private_listing.stdout.strip()
            if private_listing.returncode == 0 else None,
            "note": "Active driver identity must also be verified from runtime maps/logs.",
        }

    def apk_sha256(self):
        result = self._run(["shell", "pm", "path", self.package])
        if result.returncode != 0:
            raise ABError("cannot locate installed APK: " + result.stderr.strip())
        paths = [line.strip()[len("package:"):]
                 for line in result.stdout.splitlines()
                 if line.strip().startswith("package:")]
        if not paths:
            raise ABError("pm path returned no installed APK")
        remote = paths[-1]
        hashed = self._run(["shell", "sha256sum", remote])
        match = re.search(r"\b[0-9a-fA-F]{64}\b", hashed.stdout)
        if hashed.returncode == 0 and match:
            return match.group(0).lower()
        contents = self._run(["exec-out", "cat", remote], binary=True)
        if contents.returncode != 0:
            raise ABError("cannot read installed APK")
        return _sha256_bytes(contents.stdout)

    def stop_app(self):
        stopped = self._run(["shell", "am", "force-stop", self.package])
        if stopped.returncode != 0:
            raise ABError("cannot stop app: " + stopped.stderr.strip())
        result = self._run(["shell", "pidof", self.package])
        if result.stdout.strip():
            raise ABError("app is still running after force-stop")
        if result.returncode not in (0, 1) or (result.returncode == 1
                                               and result.stderr.strip()):
            raise ABError("pidof after force-stop failed: " + result.stderr.strip())

    def read(self):
        result = self._run(["exec-out", "cat", self.toml], binary=True)
        if result.returncode != 0:
            raise ABError("cannot read device TOML: " + result.stderr.decode(
                "utf-8", errors="replace").strip())
        return result.stdout

    def write(self, local_path):
        # Same-directory rename avoids exposing a partially pushed TOML. A
        # failed push may leave a uniquely named temporary file; it is not
        # deleted by this tool, consistent with its no-deletion guarantee.
        remote_tmp = self.toml + ".ab-runner-" + uuid.uuid4().hex + ".tmp"
        pushed = self._run(["push", str(local_path), remote_tmp])
        if pushed.returncode != 0:
            raise ABError("cannot push original TOML: " + pushed.stderr.strip())
        moved = self._run(["shell", "mv", shlex.quote(remote_tmp), shlex.quote(self.toml)])
        if moved.returncode != 0:
            raise ABError("cannot rename restored TOML: " + moved.stderr.strip())

    def restore(self, original_path, original_bytes):
        current = None
        try:
            current = self.read()
            if current == original_bytes:
                return current, _sha256_bytes(current), False, None
            self.write(original_path)
            verified = self.read()
            return (verified, _sha256_bytes(verified), True,
                    None if verified == original_bytes else "post-restore hash mismatch")
        except ABError as exc:
            # Even a failed read may be transient; make one write attempt so a
            # timed-out harness cannot strand the treatment setting.
            try:
                self.write(original_path)
                verified = self.read()
                return (verified, _sha256_bytes(verified), True,
                        None if verified == original_bytes else str(exc))
            except ABError as restore_exc:
                return current, _sha256_bytes(current) if current is not None else None, True, \
                    "{}; restore failed: {}".format(exc, restore_exc)


def _terminate_process(process):
    if process.poll() is not None:
        return
    try:
        os.killpg(process.pid, signal.SIGTERM)
        process.wait(timeout=5)
    except (ProcessLookupError, subprocess.TimeoutExpired):
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        process.wait()


def _tail(path, count=12):
    try:
        lines = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
        for line in lines[-count:]:
            print("  " + line)
    except OSError:
        pass


def _invoke_harness(plan_item, args, run_dir):
    env = os.environ.copy()
    env.pop("BL_TEST_CVAR", None)
    env.pop("BL_TEST_VALUE", None)
    for name in ("REQUIRED_SCREENSHOTS", "REQUIRED_GP_TIMES",
                 "REQUIRED_MILESTONES", "CAPTURE_LOGCAT", "MENU_ONLY",
                 "EXPECTED_CONFIG"):
        env.pop(name, None)
    env.update(plan_item["environment_changes"])
    log_path = run_dir / "harness.log"
    started = time.monotonic()
    timed_out = False
    error = None
    try:
        with log_path.open("w", encoding="utf-8") as log:
            process = subprocess.Popen(
                ["bash", str(args.harness), str(run_dir)],
                env=env, stdout=log, stderr=subprocess.STDOUT,
                start_new_session=True)
            while process.poll() is None:
                if time.monotonic() - started > args.timeout:
                    timed_out = True
                    _terminate_process(process)
                    break
                time.sleep(0.25)
        exit_code = process.returncode
    except KeyboardInterrupt:
        if "process" in locals():
            _terminate_process(process)
        raise
    except OSError as exc:
        error = str(exc) or exc.__class__.__name__
        if "process" in locals():
            _terminate_process(process)
        exit_code = None
    print("harness pair {} {}: exit={} timeout={} log={}".format(
        plan_item["pair"], plan_item["role"], exit_code, timed_out, log_path))
    _tail(log_path)
    return exit_code, timed_out, error


def _verifier_environment(args):
    env = os.environ.copy()
    for name in ("REQUIRED_SCREENSHOTS", "REQUIRED_GP_TIMES", "REQUIRED_MILESTONES"):
        env.pop(name, None)
    if args.target == "continue-hud":
        # A CONTINUE load has no NEW GAME character-creation milestones or timed
        # navigation screenshots. Match the requirements exported by its harness.
        env["REQUIRED_MILESTONES"] = "gameplay_hud"
        env["REQUIRED_SCREENSHOTS"] = "title_card.png gameplay_hud.png"
        env["REQUIRED_GP_TIMES"] = ""
    env["SKIP_CLOSURE"] = "1"
    env["ADB"] = args.adb
    # The shell harness does not need to export this variable for its own
    # children, so propagate the campaign's exact observation schedule here.
    env["GP_TIMES"] = args.gp_times
    return env


def _invoke_verifier(args, run_dir):
    command = ["bash", str(args.verifier), str(run_dir)]
    if args.baseline:
        command += ["--baseline", str(args.baseline)]
    env = _verifier_environment(args)
    log_path = run_dir / "verify.log"
    try:
        with log_path.open("w", encoding="utf-8") as log:
            completed = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT,
                                       env=env, timeout=max(args.verify_timeout, 1),
                                       check=False)
        code = completed.returncode
        error = None
    except (OSError, subprocess.TimeoutExpired) as exc:
        code = None
        error = str(exc)
    verdict_path = run_dir / "verdict.json"
    try:
        verdict = json.loads(verdict_path.read_text(encoding="utf-8"))
        structural = verdict.get("infrastructure_reasons", [])
        if structural:
            error = "structural verifier failure: " + "; ".join(structural)
        elif code != 0 and error is None:
            error = None  # Experiment outcome (milestone/crash/regression).
    except (OSError, ValueError):
        if code != 0:
            error = "verifier did not emit a valid verdict.json"
    print("verifier: exit={} log={}".format(code, log_path))
    _tail(log_path, 18)
    return code, error


def _execute_run(plan_item, args, device, original_path, original_bytes,
                 original_sha256, total_runs, artifact_sha256):
    run_dir = Path(plan_item["run_dir"])
    run_dir.mkdir(parents=True, exist_ok=True)
    print("\n=== run {}/{}: pair {} {} ({}) ===".format(
        plan_item["index"], total_runs, plan_item["pair"], plan_item["role"],
        plan_item["position"]))
    device_artifact_sha256 = device.apk_sha256()
    if device_artifact_sha256 != artifact_sha256:
        raise ABError("installed device APK does not match the host APK")
    started_at = _utc_now()
    monotonic = time.monotonic()
    device.stop_app()
    pre_error = None
    try:
        pre = device.read()
        if pre != original_bytes:
            device.write(original_path)
            pre = device.read()
            pre_error = "runner restored unexpected pre-run config"
    except ABError as exc:
        pre_error = str(exc)

    harness_exit, harness_timeout, harness_error = _invoke_harness(plan_item, args, run_dir)
    device.stop_app()
    after, after_sha, recovered, restore_error = device.restore(original_path, original_bytes)

    result, result_error = _load_result(run_dir)
    milestones = parse_milestones(result.get("milestones", [])) if result else {}
    verifier_exit, verifier_error = _invoke_verifier(args, run_dir)
    before = result.get("config_before_sha256")
    restored = result.get("config_restored_sha256")
    config_ok = bool(
        result and not result_error and before == original_sha256 and
        restored == before and result.get("config_restore_ok") is True and
        result.get("app_stopped") is True and
        result.get("log_collection_ok") is True and
        after == original_bytes and after_sha == original_sha256 and not restore_error and
        not recovered and not pre_error)
    infrastructure_error = harness_error or verifier_error
    classification = _classify(result, harness_exit, harness_timeout, verifier_exit,
                               config_ok, infrastructure_error)
    performance = read_run_performance(
        run_dir, warmup_samples=args.perf_warmup_samples,
        min_samples=DEFAULT_PERFORMANCE_POLICY["min_samples"])
    record = {
        "schema_version": SCHEMA_VERSION,
        "pair": plan_item["pair"],
        "position": plan_item["position"],
        "index": plan_item["index"],
        "role": plan_item["role"],
        "run_dir": str(run_dir),
        "started_at": started_at,
        "finished_at": _utc_now(),
        "wall_seconds": time.monotonic() - monotonic,
        "harness_exit": harness_exit,
        "harness_timeout": harness_timeout,
        "verifier_exit": verifier_exit,
        "classification": classification,
        "result_error": result_error,
        "result_valid": _result_valid(result) and not result_error,
        "status": result.get("status"),
        "pid": result.get("pid"),
        "required_milestones": [
            canonical_milestone(name) for name in result.get("required_milestones", [])
            if isinstance(name, str)
        ],
        "milestones": milestones,
        "config_sha256": result.get("config_sha256"),
        "config_before_sha256": before,
        "config_restored_sha256": restored,
        "config_restore_ok": result.get("config_restore_ok"),
        "app_stopped": result.get("app_stopped"),
        "log_collection_ok": result.get("log_collection_ok"),
        "artifact_sha256": artifact_sha256,
        "device_artifact_sha256": device_artifact_sha256,
        "actual_after_sha256": after_sha,
        "runner_restore_ok": after == original_bytes,
        "runner_recovered_config": recovered,
        "pre_run_config_error": pre_error,
        "restore_error": restore_error,
        "infrastructure_error": infrastructure_error,
        "environment_changes": plan_item["environment_changes"],
        "details": result.get("details", {}),
        "performance": performance,
    }
    _atomic_json(run_dir / "ab_result.json", record)
    print("classification={} config_ok={}".format(classification, config_ok))
    return record


def _self_tests():
    import tempfile
    import unittest.mock

    class ABTests(unittest.TestCase):
        def record(self, pair, role, milestones, effective=None, restore=True):
            states = {name: "success" for name in milestones}
            return {
                "pair": pair, "role": role, "classification": "passed",
                "required_milestones": ["class_select", "gameplay"],
                "milestones": states,
                "config_sha256": effective or (role * 2)[:64].ljust(64, "0"),
                "config_before_sha256": "a" * 64,
                "config_restored_sha256": "a" * 64,
                "config_restore_ok": restore,
                "actual_after_sha256": "a" * 64,
                "runner_restore_ok": True,
            }

        def test_abba(self):
            schedule = abba_schedule(2)
            self.assertEqual([item["role"] for item in schedule],
                             ["control", "treatment", "treatment", "control"])
            self.assertEqual([(item["pair"], item["position"]) for item in schedule],
                             [(1, 1), (1, 2), (2, 1), (2, 2)])

        def test_distribution(self):
            records = [
                self.record(1, "control", ["class_select"]),
                self.record(1, "treatment", ["class_select", "gameplay"]),
                self.record(2, "treatment", ["class_select"]),
                self.record(2, "control", ["class_select", "gameplay"]),
            ]
            result = summarize(records)
            self.assertEqual(result["roles"]["control"]["milestones"]["gameplay"],
                             {"successes": 1, "failures": 1, "unknown": 0,
                              "invalid": 0, "missing": 0, "total": 2, "success_rate": 0.5,
                              "known_success_rate": 0.5})
            self.assertEqual(result["pairs"][0]["milestones"]["gameplay"]["outcome"],
                             "treatment_only")
            self.assertEqual(result["pairs"][1]["milestones"]["gameplay"]["outcome"],
                             "control_only")

        def test_restore_returns_original_bytes_without_adb(self):
            device = DeviceConfig("unused", None, PACKAGE, ".")
            with mock.patch.object(device, "read", return_value=b"original\n"):
                after, digest, recovered, error = device.restore(
                    Path("unused"), b"original\n")
            self.assertEqual(after, b"original\n")
            self.assertEqual(digest, _sha256_bytes(b"original\n"))
            self.assertFalse(recovered)
            self.assertIsNone(error)

        def test_config_comparison(self):
            records = [
                self.record(1, "control", [], effective="1" * 64),
                self.record(1, "treatment", [], effective="2" * 64),
            ]
            self.assertTrue(compare_configs(records, "a" * 64)["ok"])
            records[1]["config_sha256"] = "1" * 64
            self.assertFalse(compare_configs(records, "a" * 64)["ok"])
            records[1]["config_sha256"] = "2" * 64
            records[1]["config_restore_ok"] = False
            self.assertFalse(compare_configs(records, "a" * 64)["ok"])

        def test_classification(self):
            self.assertEqual(_classify({}, 0, True, None, False), "harness_timeout")
            self.assertEqual(_classify({"status": "timeout"}, 0, False, 1, True),
                             "navigation_timeout")
            self.assertEqual(_classify({"status": "passed"}, 0, False, 0, True),
                             "passed")
            self.assertEqual(_classify({}, 0, False, 2, True), "unverified")

        def test_invalid_records_cannot_produce_pair_success(self):
            records = [
                self.record(1, "control", ["class_select", "gameplay"]),
                self.record(1, "treatment", ["class_select", "gameplay"]),
            ]
            records[1]["classification"] = "config_error"
            result = summarize(records)
            self.assertFalse(result["pairs"][0]["complete"])
            self.assertEqual(result["pairs"][0]["milestones"]["gameplay"]["outcome"],
                             "invalid")
            self.assertEqual(result["roles"]["treatment"]["milestones"]["gameplay"]["invalid"], 1)

        def test_cvar_registry_contains_known_boolean(self):
            self.assertEqual(load_cvar_types().get("bl_a29d08_full"), "bool")
            self.assertNotIn("bl_not_a_real_cvar", load_cvar_types())

        def test_cvar_registry_contains_typed_sdk_cvars(self):
            if (ROOT / "tools" / "rexglue-sdk-android" / "src").is_dir():
                types = load_cvar_types()
                self.assertEqual(types.get("async_shader_compilation"), "bool")
                self.assertEqual(types.get("vulkan_pipeline_creation_threads"), "int32")
                self.assertEqual(types.get("vulkan_pipeline_pressure_log"), "bool")
                return
            with tempfile.TemporaryDirectory() as tmp:
                fake_root = Path(tmp)
                sdk_src = fake_root / "tools" / "rexglue-sdk-android" / "src"
                sdk_src.mkdir(parents=True)
                (sdk_src / "flags.cpp").write_text(
                    "REXCVAR_DEFINE_BOOL(async_shader_compilation, false, \"gpu\", \"\");\n"
                    "REXCVAR_DEFINE_INT32(vulkan_pipeline_creation_threads, 0, \"gpu\", \"\");\n"
                    "REXCVAR_DEFINE_BOOL(vulkan_pipeline_pressure_log, false, \"gpu\", \"\");\n",
                    encoding="utf-8",
                )
                with unittest.mock.patch(f"{__name__}.ROOT", fake_root):
                    types = load_cvar_types()
                self.assertEqual(types.get("async_shader_compilation"), "bool")
                self.assertEqual(types.get("vulkan_pipeline_creation_threads"), "int32")
                self.assertEqual(types.get("vulkan_pipeline_pressure_log"), "bool")

        def test_sdk_cvar_dry_run_is_accepted(self):
            output = io.StringIO()
            if (ROOT / "tools" / "rexglue-sdk-android" / "src").is_dir():
                with contextlib.redirect_stdout(output):
                    status = main([
                        "--cvar", "vulkan_pipeline_creation_threads",
                        "--treatment-value", "1", "--pairs", "2", "--dry-run",
                    ])
            else:
                with tempfile.TemporaryDirectory() as tmp:
                    fake_root = Path(tmp)
                    sdk_src = fake_root / "tools" / "rexglue-sdk-android" / "src"
                    sdk_src.mkdir(parents=True)
                    (sdk_src / "flags.cpp").write_text(
                        "REXCVAR_DEFINE_INT32(vulkan_pipeline_creation_threads, 0, \"gpu\", \"\");\n",
                        encoding="utf-8",
                    )
                    with unittest.mock.patch(f"{__name__}.ROOT", fake_root):
                        with contextlib.redirect_stdout(output):
                            status = main([
                                "--cvar", "vulkan_pipeline_creation_threads",
                                "--treatment-value", "1", "--pairs", "2", "--dry-run",
                            ])
            self.assertEqual(status, 0)
            plan = json.loads(output.getvalue())
            self.assertEqual(plan["settings"]["cvar"], "vulkan_pipeline_creation_threads")
            self.assertEqual(plan["settings"]["treatment_value"], "1")

        def test_gameplay_hud_target_flows_into_every_run(self):
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                status = main([
                    "--cvar", "bl_thread_placement", "--treatment-value", "true",
                    "--target", "gameplay-hud", "--gp-times", "30 60",
                    "--duration", "120", "--pairs", "2", "--dry-run",
                ])
            self.assertEqual(status, 0)
            plan = json.loads(output.getvalue())
            self.assertEqual(plan["settings"]["target"], "gameplay-hud")
            self.assertTrue(all(run["environment_changes"]["TARGET"] == "gameplay-hud"
                                for run in plan["runs"]))

        def test_performance_and_image_policies_flow_into_plan(self):
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                status = main([
                    "--cvar", "bl_thread_placement",
                    "--treatment-value", "true", "--pairs", "2", "--dry-run",
                    "--frame-regression-pct", "7", "--image-mae", "10",
                ])
            self.assertEqual(status, 0)
            plan = json.loads(output.getvalue())
            self.assertEqual(plan["settings"]["performance_policy"]["guardrails_pct"]
                             ["mean_frame_ms"], 7.0)
            self.assertEqual(plan["settings"]["image_policy"]
                             ["max_mean_absolute_error"], 10.0)

        def test_gameplay_image_policy_uses_final_observation(self):
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                status = main([
                    "--cvar", "bl_thread_placement",
                    "--treatment-value", "true", "--pairs", "2", "--dry-run",
                    "--target", "gameplay-hud", "--gp-times", "90 150",
                ])
            self.assertEqual(status, 0)
            plan = json.loads(output.getvalue())
            policy = plan["settings"]["image_policy"]
            required = policy["required_by_target"]["gameplay-hud"]
            diagnostic = policy["diagnostic_by_target"]["gameplay-hud"]
            self.assertEqual(required, ["confirm_char.png"])
            self.assertIn("gp_150s.png", diagnostic)
            self.assertNotIn("gameplay_hud.png", required + diagnostic)

        def test_continue_hud_target_uses_title_card_image_gate(self):
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                status = main([
                    "--cvar", "bl_thread_placement",
                    "--treatment-value", "true", "--pairs", "2", "--dry-run",
                    "--target", "continue-hud", "--gp-times", "3 8 15",
                ])
            self.assertEqual(status, 0)
            plan = json.loads(output.getvalue())
            policy = plan["settings"]["image_policy"]
            # A CONTINUE load never reaches CONFIRM CHARACTER, so the NEW GAME
            # confirm_char.png gate must not be required for this target.
            self.assertEqual(policy["required_by_target"]["continue-hud"],
                             ["title_card.png"])
            self.assertEqual(policy["diagnostic_by_target"]["continue-hud"],
                             ["gameplay_hud.png"])
            self.assertEqual(policy["required_by_target"]["gameplay-hud"],
                             ["confirm_char.png"])
            self.assertTrue(all(run["environment_changes"]["TARGET"] == "continue-hud"
                                for run in plan["runs"]))

        def test_harness_env_reaches_every_run_and_treatment_stays_isolated(self):
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                status = main([
                    "--cvar", "bl_thread_placement",
                    "--treatment-value", "true", "--pairs", "2", "--dry-run",
                    "--target", "continue-hud",
                    "--harness-env", "CONTINUE_REPLAY_LOG=/tmp/session.log",
                    "--harness-env", "POST_HUD_SECONDS=25",
                ])
            self.assertEqual(status, 0)
            plan = json.loads(output.getvalue())
            for run in plan["runs"]:
                env = run["environment_changes"]
                self.assertEqual(env["CONTINUE_REPLAY_LOG"], "/tmp/session.log")
                self.assertEqual(env["POST_HUD_SECONDS"], "25")
                if run["role"] == "treatment":
                    self.assertEqual(env["BL_TEST_CVAR"], "bl_thread_placement")
                    self.assertEqual(env["BL_TEST_VALUE"], "true")
                else:
                    self.assertNotIn("BL_TEST_CVAR", env)
                    self.assertNotIn("BL_TEST_VALUE", env)

        def test_malformed_harness_env_is_rejected(self):
            args = argparse.Namespace(
                pairs=2, cvar="bl_thread_placement", treatment_value="true",
                target="continue-hud", gp_times="3 8 15", duration=180.0,
                timeout=480.0, cooldown=30.0, package=PACKAGE, serial=None,
                adb="adb", harness="tools/test_continue_replay.sh",
                verifier="tools/verify_run.sh", baseline=None,
                perf_warmup_samples=1, frame_regression_pct=5.0,
                cpu_regression_pct=5.0, worst_regression_pct=10.0,
                noise_band_pct=5.0, image_mae=12.0, image_rmse=24.0,
                image_dhash=8, harness_env=["NO_EQUALS"], nav_max_seconds="180")
            with self.assertRaises(ABError):
                build_plan(args, "/tmp/unused")

        def test_verifier_environment_matches_continue_hud_harness(self):
            inherited = {
                "REQUIRED_MILESTONES": "inherited_milestone",
                "REQUIRED_SCREENSHOTS": "inherited.png",
                "REQUIRED_GP_TIMES": "99",
            }
            args = argparse.Namespace(
                target="continue-hud", adb="adb-test", gp_times="3 8 15")
            with mock.patch.dict(os.environ, inherited):
                env = _verifier_environment(args)
            self.assertEqual(env["REQUIRED_MILESTONES"], "gameplay_hud")
            self.assertEqual(env["REQUIRED_SCREENSHOTS"],
                             "title_card.png gameplay_hud.png")
            self.assertEqual(env["REQUIRED_GP_TIMES"], "")
            self.assertEqual(env["GP_TIMES"], "3 8 15")
            self.assertEqual(env["ADB"], "adb-test")
            self.assertEqual(env["SKIP_CLOSURE"], "1")

        def test_new_game_verifier_environment_is_unchanged(self):
            inherited = {
                "REQUIRED_MILESTONES": "inherited_milestone",
                "REQUIRED_SCREENSHOTS": "inherited.png",
                "REQUIRED_GP_TIMES": "99",
            }
            args = argparse.Namespace(adb="adb-test", gp_times="30 60")
            for target in ("post-confirm", "gameplay-hud"):
                with self.subTest(target=target):
                    args.target = target
                    with mock.patch.dict(os.environ, inherited):
                        env = _verifier_environment(args)
                    for name in inherited:
                        self.assertNotIn(name, env)
                    self.assertEqual(env["GP_TIMES"], "30 60")
                    self.assertEqual(env["ADB"], "adb-test")
                    self.assertEqual(env["SKIP_CLOSURE"], "1")

        def test_result_metadata_and_config_are_required_for_infrastructure(self):
            result = {
                "status": "passed", "milestones": ["post_confirm"],
                "required_milestones": ["post_confirm"], "pid": "123",
                "config_sha256": "1" * 64,
                "config_before_sha256": "2" * 64,
                "config_restored_sha256": "2" * 64,
                "config_restore_ok": True, "app_stopped": True,
                "log_collection_ok": True, "log_dir": "logs", "details": {},
            }
            self.assertTrue(_result_valid(result))
            result["required_milestones"] = "post_confirm"
            self.assertFalse(_result_valid(result))
            records = [{"result_valid": True, "infrastructure_error": None,
                        "classification": "passed"}]
            self.assertTrue(_infrastructure_ok(
                True, None, True, records, {"ok": True}))
            self.assertFalse(_infrastructure_ok(
                True, None, True, records, {"ok": False}))

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(ABTests)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


def run_campaign(args, out_dir, plan):
    device = DeviceConfig(args.adb, args.serial, args.package, out_dir)
    device.check()
    plan["device"] = device.identity()
    plan["driver_state"] = device.driver_state()
    device.stop_app()
    original_bytes = device.read()
    original_sha256 = _sha256_bytes(original_bytes)
    original_path = out_dir / "original_borderlands.toml"
    original_path.write_bytes(original_bytes)
    plan["original_config_sha256"] = original_sha256
    artifact_path = ROOT / "build" / "android" / "borderlands.apk"
    artifact_sha256 = _sha256_file(artifact_path)
    if artifact_sha256 is None:
        raise ABError("host APK is required for A/B identity verification: " + str(artifact_path))
    plan["artifact"] = {"path": str(artifact_path), "sha256": artifact_sha256}
    _atomic_json(out_dir / "plan.json", plan)

    records = []
    campaign_error = None
    final_restore_ok = False
    try:
        for index, item in enumerate(plan["runs"]):
            current_artifact_sha256 = _sha256_file(artifact_path)
            if current_artifact_sha256 != artifact_sha256:
                raise ABError("host APK changed during the A/B campaign")
            record = _execute_run(item, args, device, original_path, original_bytes,
                                  original_sha256, len(plan["runs"]), artifact_sha256)
            records.append(record)
            _atomic_json(out_dir / "runs.json", records)
            if not record["runner_restore_ok"]:
                campaign_error = "stopping: original config could not be restored"
                break
            if index + 1 < len(plan["runs"]) and args.cooldown:
                time.sleep(args.cooldown)
    except KeyboardInterrupt:
        campaign_error = "interrupted"
    except ABError as exc:
        campaign_error = str(exc)
    finally:
        try:
            device.stop_app()
        except ABError as exc:
            campaign_error = (campaign_error + "; " if campaign_error else "") + str(exc)
        after, after_sha, recovered, restore_error = device.restore(
            original_path, original_bytes)
        final_restore_ok = after == original_bytes
        if restore_error:
            campaign_error = (campaign_error + "; " if campaign_error else "") + restore_error

    config_check = compare_configs(records, original_sha256,
                                   args.cvar, args.treatment_value)
    distribution = summarize(records)
    complete = len(records) == len(plan["runs"])
    infrastructure_ok = _infrastructure_ok(
        complete, campaign_error, final_restore_ok, records, config_check)
    verdicts = evaluate_campaign(
        records, args.target, infrastructure_ok and config_check["ok"],
        performance_policy(args), image_policy(args))
    summary = {
        "schema_version": SCHEMA_VERSION,
        "created_at": _utc_now(),
        "plan_sha256": _sha256_bytes((out_dir / "plan.json").read_bytes()),
        "campaign_complete": complete,
        "infrastructure_ok": infrastructure_ok,
        "campaign_error": campaign_error,
        "final_restore_ok": final_restore_ok,
        "final_config_sha256": after_sha,
        "config": config_check,
        "distribution": distribution,
        "verdicts": verdicts,
        "records": records,
        "note": "Milestone failures are experiment outcomes; infrastructure_ok "
                "reports whether the paired evidence is usable.",
    }
    _atomic_json(out_dir / "summary.json", summary)
    text = _summary_text(plan, records, config_check, distribution, final_restore_ok,
                         verdicts)
    (out_dir / "summary.txt").write_text(text, encoding="utf-8")
    print("\n" + text, end="")
    print("summary: " + str(out_dir / "summary.json"))
    return 0 if infrastructure_ok and config_check["ok"] else 2


def _positive_int(value):
    number = int(value)
    if number < 1:
        raise argparse.ArgumentTypeError("must be >= 1")
    return number


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--cvar", help="single declared project or SDK CVAR overridden for treatment")
    parser.add_argument("--treatment-value", default="true", help="TOML scalar (default: true)")
    parser.add_argument("--pairs", type=_positive_int, default=2,
                        help="paired replications; two pairs produce AB then BA")
    parser.add_argument("--gp-times", default=os.environ.get("GP_TIMES", "3 8 15"),
                        help="identical post-confirm capture schedule for every run")
    parser.add_argument("--duration", type=float,
                        default=os.environ.get("NAV_MAX_SECONDS", "180"),
                        help="shared navigation budget, exported as NAV_MAX_SECONDS")
    parser.add_argument("--target", choices=("post-confirm", "gameplay-hud", "continue-hud"),
                        default="post-confirm", help="harness milestone target")
    parser.add_argument("--timeout", type=float,
                        help="outer timeout per harness run (default: 2*duration + 120)")
    parser.add_argument("--verify-timeout", type=float, default=120,
                        help=argparse.SUPPRESS)
    parser.add_argument("--cooldown", type=float, default=0,
                        help="seconds between runs")
    parser.add_argument("--perf-warmup-samples", type=int,
                        default=DEFAULT_PERFORMANCE_POLICY["warmup_samples"],
                        help="post-HUD FPS windows skipped before measurement")
    parser.add_argument("--frame-regression-pct", type=float,
                        default=DEFAULT_PERFORMANCE_POLICY["guardrails_pct"]["mean_frame_ms"],
                        help="allowed median paired mean-frame-time regression")
    parser.add_argument("--cpu-regression-pct", type=float,
                        default=DEFAULT_PERFORMANCE_POLICY["guardrails_pct"]["mean_command_cpu_ms"],
                        help="allowed median paired command-CPU regression")
    parser.add_argument("--worst-regression-pct", type=float,
                        default=DEFAULT_PERFORMANCE_POLICY["guardrails_pct"]["max_window_worst_ms"],
                        help="allowed median paired worst-window regression")
    parser.add_argument("--noise-band-pct", type=float,
                        default=DEFAULT_PERFORMANCE_POLICY["noise_band_pct"],
                        help="negative paired median required to call an improvement")
    parser.add_argument("--image-mae", type=float,
                        default=DEFAULT_IMAGE_POLICY["max_mean_absolute_error"],
                        help="maximum cross-arm mean absolute RGB error (0-255)")
    parser.add_argument("--image-rmse", type=float,
                        default=DEFAULT_IMAGE_POLICY["max_rmse"],
                        help="maximum cross-arm RGB RMSE (0-255)")
    parser.add_argument("--image-dhash", type=int,
                        default=DEFAULT_IMAGE_POLICY["max_dhash_distance"],
                        help="maximum cross-arm 64-bit perceptual-hash distance")
    parser.add_argument("--out", help="isolated campaign output directory")
    parser.add_argument("--serial", default=os.environ.get("ADB_SERIAL"),
                        help="adb serial, also exported as ADB_SERIAL")
    parser.add_argument("--package", default=PACKAGE)
    parser.add_argument("--harness", default=str(ROOT / "tools" / "test_gameplay_entry.sh"))
    parser.add_argument("--verifier", default=str(ROOT / "tools" / "verify_run.sh"))
    parser.add_argument("--baseline", help="optional MISSING_FUNC baseline for every verdict")
    parser.add_argument("--harness-env", action="append", default=[], metavar="NAME=VALUE",
                        help="environment variable passed to every harness run "
                             "(for example CONTINUE_REPLAY_LOG=<recorded log>)")
    parser.add_argument("--adb", default="adb", help=argparse.SUPPRESS)
    parser.add_argument("--dry-run", action="store_true",
                        help="print the ABBA plan without adb or harness execution")
    parser.add_argument("--self-test", action="store_true",
                        help="run offline scheduling/parsing/summary tests")
    args = parser.parse_args(argv)
    if args.self_test:
        return _self_tests()
    if not args.cvar:
        parser.error("--cvar is required unless --self-test is used")
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", args.cvar):
        parser.error("--cvar must be an identifier")
    cvar_types = load_cvar_types()
    if args.cvar not in cvar_types:
        parser.error("--cvar is not a declared and defined project or SDK CVAR")
    if "\n" in args.treatment_value or "\r" in args.treatment_value:
        parser.error("--treatment-value must be a single-line TOML value")
    try:
        parsed_treatment = tomllib.loads("ab_value = " + args.treatment_value)["ab_value"]
    except (tomllib.TOMLDecodeError, ValueError) as exc:
        parser.error("--treatment-value is not one valid TOML value: {}".format(exc))
    value_error = treatment_value_error(cvar_types[args.cvar], parsed_treatment)
    if value_error:
        parser.error("--treatment-value " + value_error)
    if args.gp_times.strip() and not re.fullmatch(
            r"[0-9]+(?:\.[0-9]+)?(?:[\s,]+[0-9]+(?:\.[0-9]+)?)*",
            args.gp_times.strip()):
        parser.error("--gp-times must be numeric timestamps separated by spaces/commas")
    args.gp_times = " ".join(re.split(r"[\s,]+", args.gp_times.strip()))
    if args.pairs % 2:
        parser.error("--pairs must be even for ABBA counterbalancing")
    if args.timeout is None:
        args.timeout = 2 * args.duration + 120
    timings = (args.duration, args.timeout, args.verify_timeout, args.cooldown)
    if (not all(math.isfinite(value) for value in timings)
            or args.duration <= 0 or args.timeout <= 0
            or args.verify_timeout <= 0 or args.cooldown < 0):
        parser.error("durations must be finite and positive; cooldown must be nonnegative")
    if args.timeout < 2 * args.duration + 30:
        parser.error("--timeout must cover both stages plus at least 30 seconds of slack")
    if args.perf_warmup_samples < 0:
        parser.error("--perf-warmup-samples must be nonnegative")
    percentages = (args.frame_regression_pct, args.cpu_regression_pct,
                   args.worst_regression_pct, args.noise_band_pct)
    if not all(math.isfinite(value) and value >= 0 for value in percentages):
        parser.error("performance percentages must be finite and nonnegative")
    if not all(math.isfinite(value) and 0 <= value <= 255
               for value in (args.image_mae, args.image_rmse)):
        parser.error("image MAE/RMSE thresholds must be between 0 and 255")
    if not 0 <= args.image_dhash <= 64:
        parser.error("--image-dhash must be between 0 and 64")
    observations = [float(value) for value in re.split(r"[\s,]+", args.gp_times.strip()) if value]
    if observations and max(observations) >= args.duration:
        parser.error("--gp-times must be shorter than --duration")
    args.nav_max_seconds = "{:g}".format(args.duration)
    args.harness = str(Path(args.harness).resolve())
    args.verifier = str(Path(args.verifier).resolve())
    timestamp = datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%d-%H%M%S")
    out_dir = Path(args.out or "/tmp/ab_{}_{}".format(args.cvar, timestamp))
    plan = build_plan(args, out_dir)
    if args.dry_run:
        print(json.dumps(plan, indent=2, sort_keys=True))
        return 0
    if not Path(args.harness).is_file() or not Path(args.verifier).is_file():
        print("ab_test: harness or verifier not found", file=sys.stderr)
        return 2
    if out_dir.exists() and (not out_dir.is_dir() or any(out_dir.iterdir())):
        print("ab_test: refusing non-directory/nonempty output path: {}".format(out_dir),
              file=sys.stderr)
        return 2
    out_dir.mkdir(parents=True, exist_ok=True)
    def interrupted(_signum, _frame):
        raise KeyboardInterrupt
    previous_handler = signal.signal(signal.SIGTERM, interrupted)
    try:
        return run_campaign(args, out_dir, plan)
    except ABError as exc:
        print("ab_test: ERROR: {}".format(exc), file=sys.stderr)
        return 2
    finally:
        signal.signal(signal.SIGTERM, previous_handler)


if __name__ == "__main__":
    sys.exit(main())
