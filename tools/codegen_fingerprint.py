#!/usr/bin/env python3
"""Fingerprint the complete Borderlands codegen input/toolchain surface."""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
import tomllib
from pathlib import Path

SCHEMA_VERSION = 1
STAMP_NAME = ".codegen-fingerprint.json"
REQUIRED_OUTPUTS = (
    "sources.cmake",
    "borderlands_init.h",
    "borderlands_pch.h",
    "borderlands_recomp.0.cpp",
)
PROJECT_INPUTS = (
    "android/codegen_goty.sh",
    "android/split_registry.py",
    "tools/xex_info.py",
    "tools/codegen_postprocess.py",
    "tools/codegen_fingerprint.py",
)
SDK_INPUT_DIRS = (
    "tools/rexglue-sdk-android/src/codegen",
    "tools/rexglue-sdk-android/include/rex/codegen",
    "tools/rexglue-sdk-android/resources/templates",
)


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _included_manifests(manifest: Path) -> list[Path]:
    with manifest.open("rb") as stream:
        data = tomllib.load(stream)
    includes = data.get("entrypoint", {}).get("includes", [])
    if not isinstance(includes, list) or not all(isinstance(item, str) for item in includes):
        raise ValueError(f"{manifest}: entrypoint.includes must be a list of paths")
    return [manifest.parent / item for item in includes]


def compute_fingerprint(root: Path, manifest: Path, rexglue: Path, xex_sha256: str) -> str:
    root = root.resolve()
    manifest = manifest.resolve()
    rexglue = rexglue.resolve()
    normalized_sha = xex_sha256.strip().upper()
    if len(normalized_sha) != 64 or any(char not in "0123456789ABCDEF" for char in normalized_sha):
        raise ValueError("xex_sha256 must be exactly 64 hexadecimal digits")

    paths: list[Path] = [manifest, rexglue, *_included_manifests(manifest)]
    for relative in PROJECT_INPUTS:
        paths.append(root / relative)
    for relative in SDK_INPUT_DIRS:
        directory = root / relative
        if directory.is_dir():
            paths.extend(path for path in directory.rglob("*") if path.is_file())

    digest = hashlib.sha256()
    digest.update(f"schema={SCHEMA_VERSION}\n".encode())
    digest.update(f"xex_sha256={normalized_sha}\n".encode())
    for path in sorted(set(paths), key=lambda item: str(item)):
        try:
            label = str(path.relative_to(root))
        except ValueError:
            label = str(path)
        digest.update(label.encode("utf-8") + b"\0")
        if path.is_file():
            digest.update(_sha256_file(path).encode())
        else:
            digest.update(b"<missing>")
        digest.update(b"\n")
    return digest.hexdigest()


def read_stamp(generated_dir: Path) -> str | None:
    stamp = generated_dir / STAMP_NAME
    try:
        with stamp.open("r", encoding="utf-8") as stream:
            data = json.load(stream)
    except (OSError, json.JSONDecodeError):
        return None
    if data.get("schema") != SCHEMA_VERSION or not isinstance(data.get("fingerprint"), str):
        return None
    return data["fingerprint"]


def write_stamp(generated_dir: Path, fingerprint: str) -> None:
    generated_dir.mkdir(parents=True, exist_ok=True)
    target = generated_dir / STAMP_NAME
    temporary = generated_dir / (STAMP_NAME + ".tmp")
    with temporary.open("w", encoding="utf-8") as stream:
        json.dump({"schema": SCHEMA_VERSION, "fingerprint": fingerprint}, stream, sort_keys=True)
        stream.write("\n")
    temporary.replace(target)


def generation_is_current(generated_dir: Path, fingerprint: str) -> bool:
    if read_stamp(generated_dir) != fingerprint:
        return False
    return all((generated_dir / name).is_file() for name in REQUIRED_OUTPUTS)


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--rexglue", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="exit 0 only when the output stamp is current")
    mode.add_argument("--write", action="store_true", help="write the current fingerprint into the output tree")
    return parser


def main(argv: list[str] | None = None) -> int:
    args = _build_parser().parse_args(argv)
    if bool(args.check) != bool(args.write) and args.out is None:
        print("codegen fingerprint: --out is required with --check/--write", file=sys.stderr)
        return 2

    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from xex_info import XexInfoError, inspect_xex, xex_path_from_manifest

    try:
        xex = inspect_xex(xex_path_from_manifest(args.manifest))
        fingerprint = compute_fingerprint(args.root, args.manifest, args.rexglue, xex.sha256)
        if args.write:
            write_stamp(args.out, fingerprint)
        if args.check:
            current = generation_is_current(args.out, fingerprint)
            print(f"codegen fingerprint: {fingerprint} ({'current' if current else 'stale'})")
            return 0 if current else 1
        print(fingerprint)
        return 0
    except (OSError, ValueError, tomllib.TOMLDecodeError, XexInfoError) as error:
        print(f"codegen fingerprint: error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
