#!/usr/bin/env python3
"""Run-scoped collection for Borderlands Android file logs.

The shell harness interface is:

  python3 -B tools/run_log.py snapshot --out OUTDIR [--serial SERIAL]
  python3 -B tools/run_log.py collect --snapshot OUTDIR/log_snapshot.json \
      --out OUTDIR/logs [--serial SERIAL]

snapshot records metadata only. collect pulls every rotation belonging to a
new or touched stem, then writes one byte-for-byte chronological composite per
stem plus manifest.json. It never removes or modifies device files.
"""

import argparse
import datetime as _datetime
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

DEFAULT_PACKAGE = "com.borderlands.recomp"
SCHEMA_VERSION = 1
SNAPSHOT_NAME = "log_snapshot.json"
MANIFEST_NAME = "manifest.json"


class RunLogError(RuntimeError):
    pass


def _utc_now():
    return _datetime.datetime.now(_datetime.timezone.utc).isoformat()


def _device_log_dir(package):
    return "/sdcard/Android/data/{}/files/home/borderlands/logs".format(package)


def _adb_prefix(adb, serial):
    cmd = [adb]
    if serial:
        cmd += ["-s", serial]
    return cmd


def _run(cmd, **kwargs):
    kwargs.setdefault("timeout", 30)
    try:
        return subprocess.run(cmd, capture_output=True, text=True,
                              errors="replace", check=False, **kwargs)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise RunLogError(f"ADB operation failed or timed out: {exc}") from exc


def _atomic_json(path, value):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    with temporary.open("w", encoding="utf-8", newline="\n") as stream:
        json.dump(value, stream, indent=2, sort_keys=True)
        stream.write("\n")
    os.replace(temporary, path)


def parse_log_name(name):
    """Return (canonical stem, numeric rotation or None) for a log filename.

    Both Borderlands' name.1.log convention and the common name.log.1 form are
    accepted. The canonical stem excludes .log, so either convention joins the
    correct suffixless current log.
    """
    if Path(name).name != name or not name or "\n" in name or "\r" in name:
        return None
    if name.endswith(".log"):
        stem = name[:-4]
        if not stem:
            return None
        match = re.fullmatch(r"(.+)\.([0-9]+)", stem)
        if match:
            return match.group(1), int(match.group(2))
        return stem, None
    match = re.fullmatch(r"(.+)\.log\.([0-9]+)", name)
    if match:
        return match.group(1), int(match.group(2))
    return None


def _list_device_logs(adb, serial, log_dir):
    # One shell round trip using find + batched stat (-exec ... +) so
    # directories with thousands of rotated logs complete in <1s.
    script = (
        '[ -d {dir} ] && find {dir} -maxdepth 1 -type f '
        r"\( -name '*.log' -o -name '*.log.[0-9]*' \) "
        "-exec stat -c '%n|%s|%Y|%i' {{}} +"
    ).format(dir=shlex.quote(log_dir))
    result = _run(_adb_prefix(adb, serial) + ["shell", script])
    if result.returncode != 0:
        raise RunLogError("cannot enumerate {}: {}".format(
            log_dir, result.stderr.strip() or result.stdout.strip() or
            "adb exited {}".format(result.returncode)))
    logs = {}
    for line in result.stdout.splitlines():
        line = line.rstrip("\r")
        if not line:
            continue
        try:
            remote_path, size, mtime, inode = line.rsplit("|", 3)
            name = Path(remote_path).name
            parsed = parse_log_name(name)
            if parsed is None or Path(log_dir) / name != Path(remote_path):
                continue
            logs[name] = {
                "path": remote_path,
                "size": int(size),
                "mtime": int(mtime),
                "inode": inode,
                "stem": parsed[0],
                "rotation": parsed[1],
            }
        except (ValueError, TypeError):
            raise RunLogError("unparseable device stat record: {!r}".format(line))
    return logs


def snapshot(out_dir, serial=None, package=DEFAULT_PACKAGE, log_dir=None,
             adb="adb"):
    """Snapshot candidate log metadata and return the written state dictionary."""
    out_dir = Path(out_dir)
    snapshot_path = out_dir / SNAPSHOT_NAME
    if snapshot_path.exists():
        raise RunLogError("refusing to overwrite an existing snapshot: {}".format(
            snapshot_path))
    log_dir = log_dir or _device_log_dir(package)
    logs = _list_device_logs(adb, serial, log_dir)
    state = {
        "schema_version": SCHEMA_VERSION,
        "created_at": _utc_now(),
        "package": package,
        "log_dir": log_dir,
        "serial": serial,
        "adb": adb,
        "files": logs,
    }
    out_dir.mkdir(parents=True, exist_ok=True)
    _atomic_json(snapshot_path, state)
    return state


def _changed(before, after):
    if before is None:
        return True
    return any(before.get(key) != after.get(key)
               for key in ("size", "mtime", "inode"))


def _oldest_first(item):
    name, metadata = item
    rotation = metadata.get("rotation")
    if rotation is None:
        return (1, 0, name)
    return (0, -int(rotation), name)


def _sha256(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def collect(snapshot_path, out_dir, serial=None, adb=None):
    """Collect all logs for stems touched since *snapshot_path*.

    Composite logs concatenate raw rotations as bytes in oldest-to-newest order
    (highest numeric suffix, descending, then the suffixless current log). No
    newline is inserted and no lines are filtered, so continuation lines remain
    attached to their original records.
    """
    snapshot_path = Path(snapshot_path)
    out_dir = Path(out_dir)
    try:
        with snapshot_path.open("r", encoding="utf-8") as stream:
            state = json.load(stream)
        if state.get("schema_version") != SCHEMA_VERSION:
            raise ValueError("unsupported schema_version")
        before = state["files"]
        log_dir = state["log_dir"]
    except (OSError, ValueError, KeyError, TypeError) as exc:
        raise RunLogError("invalid snapshot {}: {}".format(snapshot_path, exc))

    serial = serial if serial is not None else state.get("serial")
    adb = adb or state.get("adb") or "adb"
    current = _list_device_logs(adb, serial, log_dir)

    before_by_inode = {metadata["inode"]: metadata
                       for metadata in before.values()}
    current_inodes = {metadata["inode"] for metadata in current.values()}
    vanished = [name for name, metadata in before.items()
                if name not in current and metadata["inode"] not in current_inodes]
    touched_stems = set()
    for name, metadata in current.items():
        if _changed(before.get(name), metadata):
            touched_stems.add(metadata["stem"])
    for name, metadata in before.items():
        if name not in current:
            # Rotation/rename is activity too; collect whatever remains of it.
            touched_stems.add(metadata["stem"])

    selected = {name: metadata for name, metadata in current.items()
                if metadata["stem"] in touched_stems}
    grouped = {}
    for name, metadata in selected.items():
        grouped.setdefault(metadata["stem"], []).append((name, metadata))

    manifest = {
        "schema_version": SCHEMA_VERSION,
        "collected_at": _utc_now(),
        "snapshot": str(snapshot_path),
        "snapshot_created_at": state.get("created_at"),
        "snapshot_sha256": _sha256(snapshot_path),
        "package": state.get("package", DEFAULT_PACKAGE),
        "log_dir": log_dir,
        "serial": serial,
        "touched_stems": sorted(touched_stems),
        "stems": [],
        "files": [],
        "errors": ["snapshot log vanished: " + name for name in vanished],
        "status": "complete" if selected else "no_new_logs",
    }
    out_dir.mkdir(parents=True, exist_ok=True)
    raw_dir = out_dir / "rotations"
    if selected:
        raw_dir.mkdir(parents=True, exist_ok=True)

    for stem in sorted(grouped):
        ordered = sorted(grouped[stem], key=_oldest_first)
        rotations = sorted(metadata["rotation"] for _name, metadata in ordered
                           if metadata["rotation"] is not None)
        if rotations and rotations != list(range(1, max(rotations) + 1)):
            manifest["errors"].append("rotation gap in " + stem)
        composite_path = out_dir / (stem + ".log")
        pulled = []
        with composite_path.open("wb") as composite:
            for name, metadata in ordered:
                raw_path = raw_dir / name
                result = _run(_adb_prefix(adb, serial) +
                              ["pull", metadata["path"], str(raw_path)])
                if result.returncode != 0:
                    message = "adb pull {}: {}".format(
                        metadata["path"], result.stderr.strip() or
                        result.stdout.strip() or "exit {}".format(result.returncode))
                    manifest["errors"].append(message)
                    continue
                after_pull = _list_device_logs(adb, serial, log_dir).get(name)
                if after_pull is None or _changed(metadata, after_pull):
                    manifest["errors"].append("log changed during pull: " + name)
                start_offset = before_by_inode.get(
                    metadata["inode"], {}).get("size", 0)
                if start_offset > raw_path.stat().st_size:
                    manifest["errors"].append("log shrank during collection: " + name)
                    start_offset = 0
                with raw_path.open("rb") as source:
                    source.seek(start_offset)
                    for block in iter(lambda: source.read(1024 * 1024), b""):
                        composite.write(block)
                relative = str(raw_path.relative_to(out_dir))
                record = {
                    "name": name,
                    "remote_path": metadata["path"],
                    "local_path": relative,
                    "stem": stem,
                    "rotation": metadata["rotation"],
                    "start_offset": start_offset,
                    "size": raw_path.stat().st_size,
                    "sha256": _sha256(raw_path),
                    "device": {key: metadata[key]
                               for key in ("size", "mtime", "inode")},
                }
                manifest["files"].append(record)
                pulled.append(relative)
        stem_record = {
            "stem": stem,
            "output": str(composite_path.relative_to(out_dir)),
            "sha256": _sha256(composite_path),
            "oldest_to_newest": pulled,
            "complete": len(pulled) == len(ordered),
        }
        manifest["stems"].append(stem_record)

    if manifest["errors"]:
        manifest["status"] = "partial"
    elif not any((out_dir / stem["output"]).stat().st_size > 0
                 for stem in manifest["stems"]):
        manifest["status"] = "no_new_logs"
    _atomic_json(out_dir / MANIFEST_NAME, manifest)
    return manifest


def _self_tests():
    class CollectorTests(unittest.TestCase):
        def test_rotation_order_and_touched_stems(self):
            remote = {
                "borderlands_7.log": (b"old current\n", 12, 1, "71"),
                "borderlands_7.1.log": (b"old rotation\n", 13, 1, "72"),
                "borderlands_8.log": (b"untouched\n", 10, 1, "81"),
            }

            def fake_run(cmd, **kwargs):
                if "pull" in cmd:
                    source = Path(cmd[-2]).name
                    Path(cmd[-1]).write_bytes(remote[source][0])
                    return subprocess.CompletedProcess(cmd, 0, "pulled\n", "")
                lines = []
                for name, (data, size, mtime, inode) in sorted(remote.items()):
                    lines.append("/device/logs/{}|{}|{}|{}".format(
                        name, size, mtime, inode))
                return subprocess.CompletedProcess(cmd, 0, "\n".join(lines) + "\n", "")

            with tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                # The fake paths are rooted here only for parsing; remote data
                # above remains entirely in memory and no real adb is needed.
                with mock.patch("subprocess.run", side_effect=fake_run):
                    snapshot(root, log_dir="/device/logs", adb="fake-adb")
                    remote.update({
                        "borderlands_7.2.log": (b"oldest\n", 7, 2, "73"),
                        "borderlands_7.1.log": (b"middle\n", 7, 2, "74"),
                        "borderlands_7.log": (
                            b"newest MISSING_FUNC 0x1234 lr=0x5678\n  continuation\n",
                            55, 2, "75"),
                        "borderlands_9.log": (b"new stem\n", 9, 2, "91"),
                    })
                    manifest = collect(root / SNAPSHOT_NAME, root / "logs")
                composite = (root / "logs" / "borderlands_7.log").read_bytes()
                self.assertEqual(composite,
                                 b"oldest\nmiddle\nnewest MISSING_FUNC 0x1234 "
                                 b"lr=0x5678\n  continuation\n")
                self.assertEqual(
                    manifest["stems"][0]["oldest_to_newest"],
                    ["rotations/borderlands_7.2.log",
                     "rotations/borderlands_7.1.log",
                     "rotations/borderlands_7.log"])
                self.assertNotIn("borderlands_8.log",
                                 [entry["name"] for entry in manifest["files"]])
                self.assertEqual(manifest["status"], "complete")

        def test_no_new_logs_is_not_complete(self):
            remote = {"borderlands_1.log": (b"unchanged\n", 10, 1, "1")}

            def fake_run(cmd, **kwargs):
                lines = ["/device/logs/borderlands_1.log|10|1|1"]
                return subprocess.CompletedProcess(cmd, 0, "\n".join(lines) + "\n", "")

            with tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                with mock.patch("subprocess.run", side_effect=fake_run):
                    snapshot(root, log_dir="/device/logs", adb="fake-adb")
                    manifest = collect(root / SNAPSHOT_NAME, root / "logs")
                self.assertEqual(manifest["status"], "no_new_logs")
                self.assertEqual(manifest["stems"], [])

        def test_rotation_name_forms(self):
            self.assertEqual(parse_log_name("borderlands_1.12.log"),
                             ("borderlands_1", 12))
            self.assertEqual(parse_log_name("borderlands_1.log.3"),
                             ("borderlands_1", 3))
            self.assertEqual(parse_log_name("borderlands_1.log"),
                             ("borderlands_1", None))
            self.assertIsNone(parse_log_name("not-a-log.txt"))

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(CollectorTests)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test", action="store_true",
                        help="run offline collector tests")
    subparsers = parser.add_subparsers(dest="command")

    snap = subparsers.add_parser("snapshot", help="snapshot device log metadata")
    snap.add_argument("--out", required=True, help="per-run output directory")
    snap.add_argument("--serial", help="adb device serial")
    snap.add_argument("--package", default=DEFAULT_PACKAGE)
    snap.add_argument("--log-dir", help="override the device log directory")
    snap.add_argument("--adb", default="adb", help=argparse.SUPPRESS)

    gather = subparsers.add_parser("collect", help="pull logs touched since snapshot")
    gather.add_argument("--snapshot", required=True, help="path to log_snapshot.json")
    gather.add_argument("--out", required=True, help="per-run log output directory")
    gather.add_argument("--serial", help="override snapshot's adb device serial")
    gather.add_argument("--adb", help=argparse.SUPPRESS)

    args = parser.parse_args(argv)
    if args.self_test:
        return _self_tests()
    if not args.command:
        parser.error("a command is required (snapshot or collect)")
    try:
        if args.command == "snapshot":
            state = snapshot(args.out, serial=args.serial, package=args.package,
                             log_dir=args.log_dir, adb=args.adb)
            print("snapshot: {} ({} candidate logs)".format(
                Path(args.out) / SNAPSHOT_NAME, len(state["files"])))
        else:
            manifest = collect(args.snapshot, args.out, serial=args.serial,
                               adb=args.adb)
            print("collect: {} ({} stems, {} rotations, {})".format(
                Path(args.out) / MANIFEST_NAME, len(manifest["stems"]),
                len(manifest["files"]), manifest["status"]))
            for error in manifest["errors"]:
                print("ERROR: " + error, file=sys.stderr)
            if manifest["status"] != "complete":
                return 1
    except RunLogError as exc:
        print("run_log: ERROR: {}".format(exc), file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
