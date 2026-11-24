#!/usr/bin/env python3
"""Deterministic offline verdicts for test_gameplay_entry.sh output."""

import argparse
import collections
import contextlib
import datetime
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

PASS_STATUSES = {"pass", "passed", "success", "succeeded", "ok", "completed"}
TIMEOUT_STATUSES = {"timeout", "timed_out", "harness_timeout"}
CRASH_STATUSES = {"crash", "crashed", "fatal", "aborted"}
DEFAULT_MILESTONES = ("main_menu", "class_select", "confirm_character", "post_confirm")
DEFAULT_SCREENSHOTS = (
    "ng_before_start.png", "ng_before_a.png", "ng_after_a.png",
    "ng_intro.png", "confirm_char.png",
)
MILESTONE_SCREENSHOTS = {
    "main_menu": "ng_before_a.png",
    "class_select": "ng_intro.png",
    "confirm_character": "confirm_char.png",
    "post_confirm": "post_confirm.png",
    "gameplay_hud": "gameplay_hud.png",
}
MISSING_RE = re.compile(r"MISSING_FUNC\s+(0x[0-9A-Fa-f]+)(?:\s+lr=(0x[0-9A-Fa-f]+))?")
FATAL_RE = re.compile(
    r"\bFATAL\b|\bFatal signal\b|\bSIG(?:SEGV|ABRT|BUS|ILL|FPE|TRAP|SYS)\b|"
    r"VK_ERROR_DEVICE_LOST|Unhandled guest|\btombstone\b")
UNKNOWN_CVAR_RE = re.compile(r"Config:\s*unknown cvar|unknown cvar", re.IGNORECASE)
ENGINE_HUD_READY_RE = re.compile(r"\[borderlands\]\[state\]\s+hud_ready\b")
MARKER_RE = re.compile(
    r"\[a29d08\]|\[d78\]|\[borderlands\]\[state\]|MISSING_FUNC|FATAL|unregistered function|"
    r"VK_ERROR_DEVICE_LOST|Unhandled guest|binkwake|WATCHDOGSLEEP|"
    r"Fatal signal|\bSIG(?:SEGV|ABRT|BUS|ILL|FPE|TRAP|SYS)\b")
LOG_NAME_RE = re.compile(r".+\.log(?:\.[0-9]+)?$")
ALIASES = {
    "classselect": "class_select",
    "character_select": "class_select",
    "character_select_reached": "class_select",
    "confirm_char": "confirm_character",
    "character_confirm": "confirm_character",
    "character_confirmed": "confirm_character",
    "gameplay_entry": "gameplay",
    "gameplay_reached": "gameplay",
    "in_game": "gameplay",
    "ingame": "gameplay",
}


def _key(value):
    return re.sub(r"_+", "_", re.sub(r"[^a-z0-9]+", "_", str(value).lower())).strip("_")


def canonical_milestone(value):
    key = _key(value)
    return ALIASES.get(key, key)


def _state(value):
    if isinstance(value, bool):
        return "success" if value else "failure"
    if isinstance(value, str):
        key = _key(value)
        if key in PASS_STATUSES or key in {"reached", "complete", "true", "yes"}:
            return "success"
        if key in TIMEOUT_STATUSES:
            return "timeout"
        if key in {"fail", "failed", "failure", "false", "no", "missing",
                   "not_reached", "blocked", "crash", "crashed"}:
            return "failure"
        return "unknown"
    if isinstance(value, dict):
        for key in ("reached", "success", "passed", "ok"):
            if key in value and isinstance(value[key], bool):
                return "success" if value[key] else "failure"
        for key in ("status", "state", "result"):
            if key in value:
                return _state(value[key])
    return "unknown"


def parse_milestones(raw):
    """Normalize the harness's reached-name list (and common richer forms)."""
    milestones = {}
    if isinstance(raw, list):
        for item in raw:
            if isinstance(item, str):
                milestones[canonical_milestone(item)] = "success"
            elif isinstance(item, dict):
                name = item.get("name", item.get("milestone"))
                if name is not None:
                    milestones[canonical_milestone(name)] = _state(item)
    elif isinstance(raw, dict):
        for name, value in raw.items():
            milestones[canonical_milestone(name)] = _state(value)
    return milestones


def _load_result(out_dir):
    path = Path(out_dir) / "run_result.json"
    if not path.exists():
        return None
    try:
        with path.open("r", encoding="utf-8") as stream:
            value = json.load(stream)
        if not isinstance(value, dict):
            raise ValueError("top-level value is not an object")
        return value
    except (OSError, ValueError) as exc:
        raise ValueError("cannot read {}: {}".format(path, exc))


def _resolve_log_dir(out_dir, result):
    value = result.get("log_dir") if result else None
    if not value:
        value = "logs"
    path = Path(value)
    return path if path.is_absolute() else Path(out_dir) / path


def _is_log(path):
    return path.is_file() and LOG_NAME_RE.fullmatch(path.name) is not None


def discover_logs(path):
    path = Path(path)
    if _is_log(path):
        return [path]
    if not path.is_dir():
        return []
    manifest_path = path / "manifest.json"
    if manifest_path.is_file():
        # A current manifest is the run boundary. Never fall back to stale
        # composites left by an earlier run in the same output directory.
        try:
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            outputs = [path / entry["output"] for entry in manifest["stems"]]
        except (OSError, ValueError, KeyError, TypeError):
            return []
        return [entry for entry in outputs if _is_log(entry)]
    # Collector composites live at the top level. Avoid double-counting their
    # raw rotations; recursively search only legacy layouts without composites.
    direct = sorted((entry for entry in path.iterdir() if _is_log(entry)),
                    key=lambda entry: entry.name)
    if direct:
        return direct
    return sorted((entry for entry in path.rglob("*") if _is_log(entry)),
                  key=lambda entry: str(entry))


def _address(value):
    return "0x{:X}".format(int(value, 16))


def scan_logs(logs):
    missing = {}
    fatal_hits = []
    unknown_cvar_hits = []
    engine_hud_ready_hits = []
    markers = collections.deque(maxlen=25)
    line_counts = {}
    for path in logs:
        count = 0
        with path.open("r", encoding="utf-8", errors="replace") as stream:
            for count, line in enumerate(stream, 1):
                for match in MISSING_RE.finditer(line):
                    address = _address(match.group(1))
                    pair = address
                    if match.group(2):
                        pair += " lr=" + _address(match.group(2))
                    missing.setdefault(address, set()).add(pair)
                location = "{}:{}:{}".format(path, count, line.rstrip())
                if MARKER_RE.search(line):
                    markers.append(location)
                if FATAL_RE.search(line):
                    fatal_hits.append(location)
                if UNKNOWN_CVAR_RE.search(line):
                    unknown_cvar_hits.append(location)
                if ENGINE_HUD_READY_RE.search(line):
                    engine_hud_ready_hits.append(location)
        line_counts[str(path)] = count
    return {
        "missing": missing,
        "fatal_hits": fatal_hits,
        "unknown_cvar_hits": unknown_cvar_hits,
        "engine_hud_ready_hits": engine_hud_ready_hits,
        "markers": list(markers),
        "line_counts": line_counts,
    }


def _sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _md5(path):
    digest = hashlib.md5()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def _split_names(value):
    return [part for part in re.split(r"[\s,]+", value.strip()) if part]


def _required_screenshots(result, out_dir, caller_required=DEFAULT_MILESTONES):
    override = os.environ.get("REQUIRED_SCREENSHOTS")
    if override is not None:
        return _split_names(override)
    if result and isinstance(result.get("required_milestones"), list):
        required = ["ng_before_start.png"]
        required_names = set(result["required_milestones"]) | set(caller_required)
        for name in sorted(required_names):
            screenshot = MILESTONE_SCREENSHOTS.get(canonical_milestone(name))
            if screenshot:
                required.append(screenshot)
    else:
        # Pre-run_result harnesses used a fixed tap sequence and ng_after_a.
        required = list(DEFAULT_SCREENSHOTS)
    details = result.get("details", {}) if result else {}
    times = details.get("gp_times") if isinstance(details, dict) else None
    if times is None:
        times = os.environ.get("REQUIRED_GP_TIMES")
    if times is None:
        times = os.environ.get("GP_TIMES")
    if times is None and result and _key(result.get("status")) in PASS_STATUSES:
        # A passed navigator completed exactly its requested observation list.
        # This recovers custom/empty GP_TIMES even though the shell harness
        # does not export that variable to its verifier child.
        try:
            final = json.loads((Path(out_dir) / "final_result.json").read_text(
                encoding="utf-8"))
            times = final.get("observations")
        except (OSError, ValueError, AttributeError):
            pass
    if times is None:
        times = "3 8 15"
    if isinstance(times, (list, tuple)):
        times = " ".join(str(item) for item in times)
    for value in _split_names(str(times)):
        if re.fullmatch(r"[0-9]+(?:\.[0-9]+)?", value):
            required.append("gp_{}s.png".format("{:g}".format(float(value))))
    return list(dict.fromkeys(required))


def _true_flag(value):
    return value is True or (isinstance(value, str) and
                             _key(value) in {"true", "yes", "timeout", "timed_out"})


def _validate_manifest(log_dir, out_dir):
    reasons = []
    path = log_dir / "manifest.json"
    try:
        manifest = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return ["run log manifest absent or invalid"]
    if manifest.get("status") != "complete" or manifest.get("errors"):
        reasons.append("run log collection is not complete")
    snapshot = Path(out_dir) / "log_snapshot.json"
    if not snapshot.is_file() or manifest.get("snapshot_sha256") != _sha256(snapshot):
        reasons.append("run log manifest does not match the current snapshot")
    stems = manifest.get("stems")
    if not isinstance(stems, list) or not stems:
        reasons.append("run log manifest has no stems")
        return reasons
    for stem in stems:
        if not isinstance(stem, dict) or stem.get("complete") is not True:
            reasons.append("run log stem is incomplete")
            continue
        output = stem.get("output")
        if not isinstance(output, str) or Path(output).is_absolute() or ".." in Path(output).parts:
            reasons.append("invalid run log output path")
            continue
        composite = log_dir / output
        if not composite.is_file() or composite.stat().st_size == 0:
            reasons.append("run log output missing/empty: " + output)
        elif stem.get("sha256") != _sha256(composite):
            reasons.append("run log output hash mismatch: " + output)
    for record in manifest.get("files", []):
        try:
            raw = log_dir / record["local_path"]
            if not raw.is_file() or raw.stat().st_size != record["size"]:
                reasons.append("raw rotation missing/size mismatch: " + record["name"])
            elif record["sha256"] != _sha256(raw):
                reasons.append("raw rotation hash mismatch: " + record["name"])
        except (KeyError, TypeError, OSError):
            reasons.append("invalid raw rotation manifest record")
    return list(dict.fromkeys(reasons))


def _supplementary_logs(out_dir):
    return [path for name in ("events.log", "game.log")
            if (path := Path(out_dir) / name).is_file() and path.stat().st_size > 0]


def _baseline_logs(path):
    path = Path(path)
    supplementary = []
    if path.is_dir() and (path / "run_result.json").is_file():
        try:
            result = _load_result(path)
            log_dir = _resolve_log_dir(path, result)
        except ValueError:
            return []
        if _validate_manifest(log_dir, path):
            return []
        supplementary = _supplementary_logs(path)
        path = log_dir
    elif path.is_dir() and (path / "logs").is_dir():
        supplementary = _supplementary_logs(path)
        path = path / "logs"
    return [entry for entry in discover_logs(path) + supplementary
            if entry.stat().st_size > 0]


def _print_missing(scan, baseline_scan, baseline_given):
    print("--- unique MISSING_FUNC ---")
    missing = scan["missing"]
    if not missing:
        print("(none)")
        return set()
    for address in sorted(missing):
        for pair in sorted(missing[address]):
            print(pair)
    if not baseline_given:
        print("MISSING_FUNC classification: NOT BASELINED "
              "(existing/expected gaps are not declared new regressions)")
        return set()
    if baseline_scan is None:
        print("MISSING_FUNC baseline: UNREADABLE (regression diff unavailable)")
        return set()
    baseline = set(baseline_scan["missing"])
    new = set(missing) - baseline
    print("--- new MISSING_FUNC relative to baseline ---")
    if new:
        for address in sorted(new):
            print(address)
    else:
        print("(none)")
    return new


def verify(out_dir, root, baseline=None, required_milestones=DEFAULT_MILESTONES,
           addresses=(), closure=True):
    out_dir = Path(out_dir)
    root = Path(root)
    reasons = []
    try:
        result = _load_result(out_dir)
    except ValueError as exc:
        print("ERROR: {}".format(exc), file=sys.stderr)
        result = {"status": "invalid", "details": {}}
        reasons.append("invalid run_result.json")
    legacy = result is None

    print("=== 1. Run verdict metadata ({}) ===".format(out_dir))
    if legacy:
        print("run_result.json: ABSENT")
        print("mode: LEGACY EVIDENCE (UNVERIFIED; screenshots/logs alone are not a verdict)")
    else:
        required_fields = (
            "status", "milestones", "pid", "config_sha256", "log_dir", "details",
            "required_milestones", "config_before_sha256",
            "config_restored_sha256", "config_restore_ok",
            "app_stopped", "log_collection_ok",
        )
        for field in required_fields:
            if field not in result:
                reasons.append("run_result missing field " + field)
        print("status={} pid={} config_sha256={}".format(
            result.get("status"), result.get("pid"), result.get("config_sha256")))
        reported_status = _key(result.get("status", ""))
        if (reported_status in PASS_STATUSES
                and (not isinstance(result.get("pid"), str)
                     or not result.get("pid", "").strip())):
            reasons.append("run_result pid is empty for a passing run")
        if not isinstance(result.get("details"), dict):
            reasons.append("run_result details is not an object")
        config_hash = result.get("config_sha256")
        if not isinstance(config_hash, str) or not re.fullmatch(r"[0-9a-fA-F]{64}",
                                                                config_hash):
            reasons.append("invalid or absent effective config_sha256")
        for field in ("config_before_sha256", "config_restored_sha256"):
            value = result.get(field)
            if not isinstance(value, str) or not re.fullmatch(r"[0-9a-fA-F]{64}", value):
                reasons.append("invalid or absent " + field)
        if result.get("config_restore_ok") is not True:
            reasons.append("config_restore_ok is not true")
        if result.get("app_stopped") is not True:
            reasons.append("app_stopped is not true")
        if result.get("log_collection_ok") is not True:
            reasons.append("log_collection_ok is not true")
        elif (result.get("config_before_sha256") !=
              result.get("config_restored_sha256")):
            reasons.append("restored config hash differs from pre-run config")
        for field, filename in (
                ("config_sha256", "config.effective.toml"),
                ("config_before_sha256", "config.before.toml"),
                ("config_restored_sha256", "config.restored.toml")):
            path = out_dir / filename
            if not path.is_file():
                reasons.append("mandatory config evidence missing: " + filename)
            elif _sha256(path) != result.get(field):
                reasons.append("{} does not match {}".format(filename, field))

    log_dir = _resolve_log_dir(out_dir, result)
    print("log_dir={}".format(log_dir))
    milestones = parse_milestones(result.get("milestones")) if result else {}
    if result:
        print("milestones: " + (", ".join("{}={}".format(name, milestones[name])
                                          for name in sorted(milestones)) or "(none)"))
        result_required = result.get("required_milestones", [])
        if (not isinstance(result_required, list) or not result_required or
                not all(isinstance(name, str) and name for name in result_required)):
            reasons.append("required_milestones must be a nonempty list of names")
            result_required = []
        explicit_required = sorted(set(result_required) | set(required_milestones))
        for name in explicit_required:
            canonical = canonical_milestone(name)
            state = milestones.get(canonical)
            if state != "success":
                reasons.append("required milestone {} is {}".format(
                    canonical, state or "not explicit"))
        status = _key(result.get("status", ""))
        if status not in PASS_STATUSES:
            reasons.append("run_result status={} is not a pass".format(
                result.get("status")))
        if status in TIMEOUT_STATUSES:
            reasons.append("harness timeout")
        if status in CRASH_STATUSES:
            reasons.append("run_result reports crash/fatal")
        details = result.get("details", {})
        if isinstance(details, dict):
            if any(_true_flag(details.get(key))
                   for key in ("timeout", "timed_out", "harness_timeout")):
                reasons.append("harness timeout")
            if any(_true_flag(details.get(key)) for key in ("crashed", "fatal")):
                reasons.append("run_result details report crash/fatal")
            if reported_status in PASS_STATUSES and details.get("pid_error"):
                reasons.append("run_result pid lookup failed for a passing run")

    print("\n=== 2. Screenshots ===")
    screenshot_hashes = {}
    screenshot_requirements = (explicit_required if result else required_milestones)
    for name in _required_screenshots(result, out_dir, screenshot_requirements):
        path = out_dir / name
        if path.is_file() and path.stat().st_size > 0:
            digest = _md5(path)
            screenshot_hashes.setdefault(digest, []).append(name)
            print("{:<24} {:>9} B  {}".format(name, path.stat().st_size, digest))
        else:
            print("{:<24} MISSING/EMPTY".format(name))
            reasons.append("mandatory screenshot missing/empty: " + name)
    for digest, names in screenshot_hashes.items():
        if len(names) > 1:
            print("WARNING: identical screenshot content (review for a frozen frame): "
                  + ", ".join(names))

    print("\n=== 3. Pulled logs + supplementary events ===")
    logs = discover_logs(log_dir)
    logs = [path for path in logs if path.stat().st_size > 0]
    events = _supplementary_logs(out_dir)
    # scan_logs keys MISSING_FUNC by address, so duplicate reports in the
    # composite and live event stream cannot become duplicate regressions.
    evidence_logs = logs + events
    scan = (scan_logs(evidence_logs) if evidence_logs else
            {"missing": {}, "fatal_hits": [], "unknown_cvar_hits": [],
             "engine_hud_ready_hits": [], "markers": [], "line_counts": {}})
    if not logs:
        print("ERROR: no nonempty run logs under {}".format(log_dir))
        reasons.append("mandatory run logs absent/empty")
    if result:
        reasons.extend(_validate_manifest(log_dir, out_dir))
    for path in logs:
        print("log: {} ({} lines, {} B)".format(
            path, scan["line_counts"][str(path)], path.stat().st_size))
    for path in events:
        print("supplementary events: {} ({} lines, {} B)".format(
            path, scan["line_counts"][str(path)], path.stat().st_size))
    engine_hud_ready = bool(scan.get("engine_hud_ready_hits"))
    print("engine_hud_ready={} ({})".format(
        str(engine_hud_ready).lower(), len(scan.get("engine_hud_ready_hits", []))))
    if scan["markers"]:
        print("--- key markers (last 25 across evidence streams) ---")
        for marker in scan["markers"]:
            print(marker)
    if scan["unknown_cvar_hits"]:
        reasons.append("runtime reported an unknown CVAR")
    if scan["fatal_hits"]:
        print("--- crash/fatal evidence ---")
        for hit in scan["fatal_hits"][:25]:
            print(hit)
        reasons.append("crash/fatal markers in run logs/events.log")

    baseline_scan = None
    if baseline:
        baseline_paths = _baseline_logs(baseline)
        if not baseline_paths:
            reasons.append("baseline has no readable logs: {}".format(baseline))
            print("ERROR: baseline has no readable logs: {}".format(baseline))
        else:
            baseline_scan = scan_logs(baseline_paths)
            print("baseline: {} ({} logs, {} unique MISSING_FUNC)".format(
                baseline, len(baseline_paths), len(baseline_scan["missing"])))
    new_missing = _print_missing(scan, baseline_scan, bool(baseline))
    if new_missing:
        reasons.append("new MISSING_FUNC addresses: " + ", ".join(sorted(new_missing)))

    if addresses:
        print("\n=== 4. Generated DEFINE_REX_FUNC checks ===")
        sources = list(Path(root, "generated", "default").glob("borderlands_recomp*.cpp"))
        for address in addresses:
            try:
                normalized = _address(address)
            except ValueError:
                reasons.append("invalid generated-function address: " + str(address))
                continue
            symbol = "DEFINE_REX_FUNC(sub_{})".format(normalized[2:].zfill(8))
            found = [path for path in sources if symbol in path.read_text(
                encoding="utf-8", errors="replace")]
            if found:
                for path in found:
                    print("{}: {}".format(symbol, path))
            else:
                print("MISSING_GEN: " + symbol)
                reasons.append("generated function absent: " + symbol)

    # Stable, unique reason order keeps summaries readable.
    reasons = list(dict.fromkeys(reasons))
    if legacy:
        verdict = "UNVERIFIED"
        code = 2
    elif reasons:
        verdict = "FAIL"
        code = 1
    else:
        verdict = "PASS"
        code = 0
    print("\n=== VERDICT: {} ===".format(verdict))
    if legacy:
        print("UNVERIFIED: legacy evidence mode has no run_result.json verdict; "
              "explicit milestones are required for PASS.")
    for reason in reasons:
        print("reason: " + reason)
    structural_tokens = (
        "run_result", "config", "app_stopped", "log_collection", "run log",
        "mandatory run logs", "mandatory screenshot", "raw rotation",
        "baseline has no readable logs", "generated function", "snapshot",
        "unknown CVAR", "required_milestones must be",
    )
    run_status = _key(result.get("status", "")) if result else ""
    def structural(reason):
        if (reason.startswith("run_result status=") and "harness_error" not in reason):
            return False
        if reason.startswith("required milestone") or "crash/fatal" in reason:
            return False
        if reason == "harness timeout":
            return False
        if "mandatory screenshot" in reason and run_status not in PASS_STATUSES:
            return False
        return any(token in reason for token in structural_tokens)
    infrastructure_reasons = [reason for reason in reasons if structural(reason)]
    (out_dir / "verdict.json").write_text(json.dumps({
        "verdict": verdict,
        "engine_hud_ready": engine_hud_ready,
        "engine_hud_ready_count": len(scan.get("engine_hud_ready_hits", [])),
        "reasons": reasons,
        "infrastructure_reasons": infrastructure_reasons,
    }, indent=2, sort_keys=True) + "\n", encoding="utf-8")

    if closure and scan["missing"] and logs and not os.environ.get("SKIP_CLOSURE"):
        print("\n=== Closure preview (diagnostic only) ===")
        primary = next((path for path in logs if "MISSING_FUNC" in path.read_text(
            encoding="utf-8", errors="replace")), logs[0])
        subprocess.run([sys.executable, "-B", str(root / "tools" / "register_closure.py"),
                        "--log", str(primary), "--disasm"], check=False)
    return code


def _self_tests():
    class VerifierTests(unittest.TestCase):
        def fixture(self, root, status="passed", milestones=None):
            out = Path(root) / "run"
            (out / "logs").mkdir(parents=True)
            names = list(DEFAULT_SCREENSHOTS) + ["post_confirm.png"] + [
                "gp_{}s.png".format(t) for t in (3, 8, 15)]
            for name in dict.fromkeys(names):
                (out / name).write_bytes(b"png:" + name.encode())
            before_bytes = b"# before\nbl_common = false\n"
            effective_bytes = b"# effective\nbl_common = true\n"
            (out / "config.before.toml").write_bytes(before_bytes)
            (out / "config.restored.toml").write_bytes(before_bytes)
            (out / "config.effective.toml").write_bytes(effective_bytes)
            result = {
                "status": status,
                "milestones": milestones if milestones is not None else
                    ["main_menu", "class_select", "confirm_character", "post_confirm"],
                "pid": "12345",
                "config_sha256": hashlib.sha256(effective_bytes).hexdigest(),
                "log_dir": "logs",
                "details": {},
                "required_milestones": ["main_menu", "class_select",
                                        "confirm_character", "post_confirm"],
                "config_before_sha256": hashlib.sha256(before_bytes).hexdigest(),
                "config_restored_sha256": hashlib.sha256(before_bytes).hexdigest(),
                "config_restore_ok": True,
                "app_stopped": True,
                "log_collection_ok": True,
            }
            (out / "run_result.json").write_text(json.dumps(result), encoding="utf-8")
            snapshot_bytes = b"{}\n"
            (out / "log_snapshot.json").write_bytes(snapshot_bytes)
            log_bytes = b"clean\n"
            (out / "logs" / "borderlands_1.log").write_bytes(log_bytes)
            (out / "logs" / "manifest.json").write_text(json.dumps({
                "status": "complete", "errors": [],
                "snapshot_sha256": hashlib.sha256(snapshot_bytes).hexdigest(),
                "stems": [{"output": "borderlands_1.log", "complete": True,
                           "sha256": hashlib.sha256(log_bytes).hexdigest()}],
                "files": [],
            }), encoding="utf-8")
            return out

        def check(self, out, baseline=None, required=DEFAULT_MILESTONES):
            with contextlib.redirect_stdout(io.StringIO()):
                return verify(out, out.parent, baseline=baseline,
                              required_milestones=required, closure=False)

        def test_explicit_milestones_and_legacy(self):
            with tempfile.TemporaryDirectory() as temporary:
                out = self.fixture(temporary)
                self.assertEqual(self.check(out), 0)
                result = json.loads((out / "run_result.json").read_text())
                result["milestones"] = ["main_menu", "class_select", "confirm_character"]
                (out / "run_result.json").write_text(json.dumps(result))
                self.assertEqual(self.check(out), 1)
                (out / "run_result.json").unlink()
                self.assertEqual(self.check(out), 2)

        def test_passed_run_uses_actual_observation_schedule(self):
            with tempfile.TemporaryDirectory() as temporary:
                out = self.fixture(temporary)
                (out / "final_result.json").write_text(json.dumps({
                    "observations": [3.0, 25.0]}), encoding="utf-8")
                required = _required_screenshots(
                    json.loads((out / "run_result.json").read_text()), out)
                self.assertIn("gp_25s.png", required)
                self.assertNotIn("gp_15s.png", required)

        def test_gameplay_hud_requires_hud_screenshot(self):
            with tempfile.TemporaryDirectory() as temporary:
                out = self.fixture(temporary)
                result_path = out / "run_result.json"
                result = json.loads(result_path.read_text())
                result["milestones"] = ["main_menu", "class_select",
                                        "confirm_character", "post_confirm",
                                        "gameplay_hud"]
                result["required_milestones"] = list(result["milestones"])
                result_path.write_text(json.dumps(result))
                self.assertEqual(self.check(out), 1)
                (out / "gameplay_hud.png").write_bytes(b"png:gameplay_hud.png")
                self.assertEqual(self.check(out), 0)

        def test_missing_requires_baseline_for_regression(self):
            with tempfile.TemporaryDirectory() as temporary:
                out = self.fixture(temporary)
                changed = b"MISSING_FUNC 0x82ABCDEF lr=0x12345678\n"
                (out / "logs" / "borderlands_1.log").write_bytes(changed)
                manifest_path = out / "logs" / "manifest.json"
                manifest = json.loads(manifest_path.read_text())
                manifest["stems"][0]["sha256"] = hashlib.sha256(changed).hexdigest()
                manifest_path.write_text(json.dumps(manifest))
                self.assertEqual(self.check(out), 0)
                self.assertEqual(self.check(out, Path(temporary) / "no-baseline"), 1)
                baseline = Path(temporary) / "baseline"
                baseline.mkdir()
                (baseline / "old.log").write_text("clean\n", encoding="utf-8")
                self.assertEqual(self.check(out, baseline), 1)
                (baseline / "old.log").write_text(
                    "MISSING_FUNC 0x82ABCDEF lr=0x87654321\n", encoding="utf-8")
                self.assertEqual(self.check(out, baseline), 0)

        def test_manifest_pid_and_caller_requirements(self):
            with tempfile.TemporaryDirectory() as temporary:
                out = self.fixture(temporary)
                self.assertEqual(self.check(out, required=("gameplay",)), 1)
                result_path = out / "run_result.json"
                result = json.loads(result_path.read_text())
                result["pid"] = None
                result_path.write_text(json.dumps(result))
                self.assertEqual(self.check(out), 1)
                (out / "logs" / "borderlands_1.log").write_text("truncated\n")
                self.assertEqual(self.check(out), 1)
                verdict = json.loads((out / "verdict.json").read_text())
                self.assertTrue(verdict["infrastructure_reasons"])
                result["required_milestones"] = "post_confirm"
                result["pid"] = "12345"
                result_path.write_text(json.dumps(result))
                self.assertEqual(self.check(out), 1)
                verdict = json.loads((out / "verdict.json").read_text())
                self.assertIn("required_milestones must be a nonempty list of names",
                              verdict["infrastructure_reasons"])

        def test_config_restoration_is_mandatory(self):
            with tempfile.TemporaryDirectory() as temporary:
                out = self.fixture(temporary)
                result = json.loads((out / "run_result.json").read_text())
                result["config_restore_ok"] = False
                (out / "run_result.json").write_text(json.dumps(result))
                self.assertEqual(self.check(out), 1)

        def test_timeout_and_fatal_fail(self):
            with tempfile.TemporaryDirectory() as temporary:
                out = self.fixture(temporary, status="timeout")
                self.assertEqual(self.check(out), 1)
                result = json.loads((out / "run_result.json").read_text())
                result["status"] = "passed"
                (out / "run_result.json").write_text(json.dumps(result))
                (out / "events.log").write_text(
                    "VK_ERROR_DEVICE_LOST\n", encoding="utf-8")
                self.assertEqual(self.check(out), 1)

        def test_timeout_missing_screenshots_are_outcome_not_infrastructure(self):
            with tempfile.TemporaryDirectory() as temporary:
                out = self.fixture(temporary, status="timeout",
                                   milestones=["title", "main_menu"])
                for path in out.glob("*.png"):
                    path.unlink()
                self.assertEqual(self.check(out), 1)
                verdict = json.loads((out / "verdict.json").read_text())
                self.assertTrue(any("mandatory screenshot" in reason
                                    for reason in verdict["reasons"]))
                self.assertFalse(any("mandatory screenshot" in reason
                                     for reason in verdict["infrastructure_reasons"]))

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(VerifierTests)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Verify gameplay-entry output; legacy evidence is always UNVERIFIED.")
    parser.add_argument("addresses", nargs="*", metavar="0xADDR",
                        help="optional generated functions to require")
    parser.add_argument("--out", help="run output directory")
    parser.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    parser.add_argument("--baseline", help="log, logs directory, or prior run directory")
    parser.add_argument("--required-milestones",
                        default=os.environ.get("REQUIRED_MILESTONES",
                                               ",".join(DEFAULT_MILESTONES)))
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args(argv)
    if args.self_test:
        return _self_tests()
    if not args.out:
        parser.error("--out is required unless --self-test is used")
    required = _split_names(args.required_milestones)
    return verify(args.out, args.root, baseline=args.baseline,
                  required_milestones=required, addresses=args.addresses,
                  closure=not os.environ.get("SKIP_CLOSURE"))


if __name__ == "__main__":
    sys.exit(main())
