#!/usr/bin/env python3
"""Inspect Xbox 360 XEX2 identity metadata without modifying the input.

Inspect a direct XEX path, or resolve entrypoint.file_path relative to a
ReXGlue manifest. Identity verification requires both a full SHA-256 digest
and a title ID; a matching title alone is never sufficient.
"""

import argparse
import hashlib
import hmac
import os
from dataclasses import dataclass
from pathlib import Path
import re
import struct
import sys

XEX2_HEADER_SIZE = 24
EXECUTION_INFO_KEY = 0x00040006
EXECUTION_INFO_SIZE = 24
READ_CHUNK_SIZE = 1024 * 1024


class XexInfoError(Exception):
    """A malformed, truncated, or unsupported input."""


@dataclass(frozen=True)
class XexVersion:
    """The four fields packed into an XEX2 version word."""

    value: int

    @property
    def major(self):
        return (self.value >> 28) & 0xF

    @property
    def minor(self):
        return (self.value >> 24) & 0xF

    @property
    def build(self):
        return (self.value >> 8) & 0xFFFF

    @property
    def qfe(self):
        return self.value & 0xFF

    def __str__(self):
        return f"{self.major}.{self.minor}.{self.build}.{self.qfe}"


@dataclass(frozen=True)
class XexInfo:
    path: Path
    sha256: str
    title_id: int
    media_id: int
    version: XexVersion
    base_version: XexVersion
    disc_number: int
    disc_count: int


def _read_exact(stream, offset, size, file_size, description):
    if offset < 0 or size < 0 or offset > file_size or size > file_size - offset:
        available = max(0, file_size - max(0, offset))
        raise XexInfoError(
            f"truncated {description}: need {size} bytes at file offset "
            f"0x{offset:X}, only {available} available"
        )
    stream.seek(offset)
    data = stream.read(size)
    if len(data) != size:
        raise XexInfoError(
            f"truncated {description}: expected {size} bytes at file offset "
            f"0x{offset:X}, read {len(data)}"
        )
    return data


def _sha256(stream, expected_size):
    stream.seek(0)
    digest = hashlib.sha256()
    total = 0
    while True:
        chunk = stream.read(READ_CHUNK_SIZE)
        if not chunk:
            break
        digest.update(chunk)
        total += len(chunk)
    if total != expected_size:
        raise XexInfoError(
            f"file changed while hashing: initial size {expected_size}, read {total}"
        )
    return digest.hexdigest().upper()


def inspect_xex(path):
    """Return identity metadata for path, raising XexInfoError if malformed."""

    path = Path(path)
    with path.open("rb") as stream:
        file_size = os.fstat(stream.fileno()).st_size
        fixed = _read_exact(
            stream, 0, XEX2_HEADER_SIZE, file_size, "XEX2 fixed header"
        )
        magic, _flags, header_size, _reserved, _security_offset, header_count = (
            struct.unpack(">4sIIIII", fixed)
        )
        if magic != b"XEX2":
            raise XexInfoError(f"not an XEX2 file (magic {magic!r})")
        if header_size < XEX2_HEADER_SIZE:
            raise XexInfoError(
                f"invalid XEX2 header size {header_size}: minimum is "
                f"{XEX2_HEADER_SIZE}"
            )
        if header_size > file_size:
            raise XexInfoError(
                f"truncated XEX2 headers: declared size {header_size}, "
                f"file size {file_size}"
            )

        table_size = header_count * 8
        if table_size > header_size - XEX2_HEADER_SIZE:
            raise XexInfoError(
                f"optional-header table ({header_count} entries, {table_size} "
                f"bytes) exceeds declared XEX2 header size {header_size}"
            )
        table = _read_exact(
            stream,
            XEX2_HEADER_SIZE,
            table_size,
            file_size,
            "XEX2 optional-header table",
        )

        execution_offset = None
        for index in range(header_count):
            key, value = struct.unpack_from(">II", table, index * 8)
            if key != EXECUTION_INFO_KEY:
                continue
            if execution_offset is not None:
                raise XexInfoError("duplicate XEX2 ExecutionInfo optional headers")
            # A nonzero low key byte makes this value a file offset, not inline
            # data (see xex2_opt_header/GetOptHeader in ReXGlue).
            execution_offset = value

        if execution_offset is None:
            raise XexInfoError("XEX2 ExecutionInfo optional header is missing")
        if (
            execution_offset > header_size
            or EXECUTION_INFO_SIZE > header_size - execution_offset
        ):
            raise XexInfoError(
                f"ExecutionInfo at file offset 0x{execution_offset:X} extends "
                f"beyond declared XEX2 header size {header_size}"
            )
        execution = _read_exact(
            stream,
            execution_offset,
            EXECUTION_INFO_SIZE,
            file_size,
            "XEX2 ExecutionInfo",
        )
        media_id, version, base_version, title_id = struct.unpack_from(
            ">IIII", execution
        )
        _platform, _executable_table, disc_number, disc_count = struct.unpack_from(
            ">BBBB", execution, 16
        )
        sha256 = _sha256(stream, file_size)

    return XexInfo(
        path=path,
        sha256=sha256,
        title_id=title_id,
        media_id=media_id,
        version=XexVersion(version),
        base_version=XexVersion(base_version),
        disc_number=disc_number,
        disc_count=disc_count,
    )


def xex_path_from_manifest(path):
    """Resolve entrypoint.file_path relative to a ReXGlue TOML manifest."""

    path = Path(path)
    try:
        import tomllib
    except ImportError as exc:
        raise XexInfoError("manifest input requires Python 3.11+ (tomllib)") from exc

    try:
        with path.open("rb") as stream:
            manifest = tomllib.load(stream)
    except tomllib.TOMLDecodeError as exc:
        raise XexInfoError(f"invalid TOML manifest {path}: {exc}") from exc

    entrypoint = manifest.get("entrypoint")
    if not isinstance(entrypoint, dict):
        raise XexInfoError(f"manifest {path} has no [entrypoint] table")
    file_path = entrypoint.get("file_path")
    if not isinstance(file_path, str) or not file_path:
        raise XexInfoError(f"manifest {path} has no entrypoint.file_path string")
    xex_path = Path(file_path)
    return xex_path if xex_path.is_absolute() else path.parent / xex_path


def _expected_sha256(value):
    value = value.strip()
    if re.fullmatch(r"[0-9A-Fa-f]{64}", value) is None:
        raise argparse.ArgumentTypeError(
            "expected SHA-256 must be exactly 64 hexadecimal digits"
        )
    return value.upper()


def _expected_title_id(value):
    value = value.strip()
    digits = value[2:] if value.lower().startswith("0x") else value
    if re.fullmatch(r"[0-9A-Fa-f]{1,8}", digits) is None:
        raise argparse.ArgumentTypeError(
            "expected title ID must be 1-8 hexadecimal digits, optionally prefixed by 0x"
        )
    return int(digits, 16)


def _print_info(info):
    print(f"XEX path: {info.path}")
    print(f"SHA-256: {info.sha256}")
    print(f"Title ID: 0x{info.title_id:08X}")
    print(f"Media ID: 0x{info.media_id:08X}")
    print(f"Version: {info.version} (raw 0x{info.version.value:08X})")
    print(
        f"Base version: {info.base_version} "
        f"(raw 0x{info.base_version.value:08X})"
    )
    print(f"Disc number: {info.disc_number}")
    print(f"Disc count: {info.disc_count}")


def build_argument_parser():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xex", nargs="?", type=Path, help="XEX2 file to inspect")
    parser.add_argument(
        "--manifest",
        type=Path,
        help="resolve entrypoint.file_path relative to this ReXGlue manifest",
    )
    parser.add_argument(
        "--expect-sha256",
        type=_expected_sha256,
        metavar="HEX",
        help="required full SHA-256 digest (64 hexadecimal digits)",
    )
    parser.add_argument(
        "--expect-title-id",
        type=_expected_title_id,
        metavar="ID",
        help="required title ID (for example 0x5454087C)",
    )
    return parser


def main(argv=None):
    parser = build_argument_parser()
    args = parser.parse_args(argv)
    if (args.xex is None) == (args.manifest is None):
        parser.error("provide exactly one XEX path or --manifest")
    if (args.expect_sha256 is None) != (args.expect_title_id is None):
        parser.error("--expect-sha256 and --expect-title-id must be used together")

    try:
        xex_path = (
            args.xex
            if args.xex is not None
            else xex_path_from_manifest(args.manifest)
        )
        info = inspect_xex(xex_path)
    except (OSError, XexInfoError) as exc:
        print(f"xex_info: error: {exc}", file=sys.stderr)
        return 1

    _print_info(info)
    mismatches = []
    if args.expect_sha256 is not None:
        if not hmac.compare_digest(info.sha256, args.expect_sha256):
            mismatches.append(
                f"SHA-256 mismatch: expected {args.expect_sha256}, "
                f"actual {info.sha256}"
            )
        if info.title_id != args.expect_title_id:
            mismatches.append(
                f"title ID mismatch: expected 0x{args.expect_title_id:08X}, "
                f"actual 0x{info.title_id:08X}"
            )
    if mismatches:
        for mismatch in mismatches:
            print(f"xex_info: error: {mismatch}", file=sys.stderr)
        return 1
    if args.expect_sha256 is not None:
        print("Identity: OK (SHA-256 and title ID matched)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
