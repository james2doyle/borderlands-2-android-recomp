#!/usr/bin/env python3
"""Deterministic tests for xex_info using only synthetic XEX2 fixtures."""

import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import xex_info

SCRIPT = Path(__file__).resolve().with_name("xex_info.py")
TITLE_ID = 0x5454087C
MEDIA_ID = 0x00A8D174
VERSION = 0xAB12345A
BASE_VERSION = 0x01020304


def make_xex(include_execution=True, execution_offset=0x40, header_count=None):
    """Build a tiny synthetic XEX2 header; no game data is used."""

    header_size = 0x80
    data = bytearray(header_size + 16)
    if header_count is None:
        header_count = int(include_execution)
    data[:24] = struct.pack(
        ">4sIIIII", b"XEX2", 1, header_size, 0, 0, header_count
    )
    if include_execution:
        data[24:32] = struct.pack(">II", 0x00040006, execution_offset)
        execution = struct.pack(
            ">IIIIBBBBI",
            MEDIA_ID,
            VERSION,
            BASE_VERSION,
            TITLE_ID,
            2,
            1,
            2,
            3,
            0x10203040,
        )
        if execution_offset + len(execution) <= len(data):
            data[execution_offset : execution_offset + len(execution)] = execution
    for index in range(header_size + 8, len(data)):
        data[index] = index & 0xFF
    return bytes(data)


class XexInfoTests(unittest.TestCase):
    def setUp(self):
        self._temporary_directory = tempfile.TemporaryDirectory(
            prefix="xex-info-test-"
        )
        self.addCleanup(self._temporary_directory.cleanup)
        self.root = Path(self._temporary_directory.name)
        self.fixture = make_xex()
        self.xex_path = self.root / "synthetic.xex"
        self.xex_path.write_bytes(self.fixture)
        self.sha256 = hashlib.sha256(self.fixture).hexdigest().upper()

    def run_cli(self, *arguments):
        return subprocess.run(
            [sys.executable, str(SCRIPT), *map(str, arguments)],
            cwd=self.root,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=False,
        )

    def assert_clean_failure(self, result, message):
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(message, result.stderr)
        self.assertNotIn("Traceback", result.stderr)

    def test_inspect_fields_hash_and_versions(self):
        info = xex_info.inspect_xex(self.xex_path)

        self.assertEqual(info.sha256, self.sha256)
        self.assertEqual(info.title_id, TITLE_ID)
        self.assertEqual(info.media_id, MEDIA_ID)
        self.assertEqual(
            (
                info.version.major,
                info.version.minor,
                info.version.build,
                info.version.qfe,
            ),
            (0xA, 0xB, 0x1234, 0x5A),
        )
        self.assertEqual(
            (
                info.base_version.major,
                info.base_version.minor,
                info.base_version.build,
                info.base_version.qfe,
            ),
            (0, 1, 0x0203, 4),
        )
        self.assertEqual(str(info.version), "10.11.4660.90")
        self.assertEqual(str(info.base_version), "0.1.515.4")
        self.assertEqual((info.disc_number, info.disc_count), (2, 3))
        self.assertEqual(self.xex_path.read_bytes(), self.fixture)

    def test_cli_accepts_exact_sha256_and_title_id(self):
        result = self.run_cli(
            self.xex_path,
            "--expect-sha256",
            self.sha256.lower(),
            "--expect-title-id",
            "5454087c",
        )

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(f"SHA-256: {self.sha256}", result.stdout)
        self.assertIn("Title ID: 0x5454087C", result.stdout)
        self.assertIn("Media ID: 0x00A8D174", result.stdout)
        self.assertIn("Version: 10.11.4660.90 (raw 0xAB12345A)", result.stdout)
        self.assertIn("Base version: 0.1.515.4 (raw 0x01020304)", result.stdout)
        self.assertIn("Disc number: 2", result.stdout)
        self.assertIn("Identity: OK", result.stdout)
        self.assertEqual(result.stderr, "")

    def test_cli_rejects_valid_xex_with_wrong_sha256(self):
        result = self.run_cli(
            self.xex_path,
            "--expect-sha256",
            "00" * 32,
            "--expect-title-id",
            "0x5454087C",
        )

        self.assert_clean_failure(result, "SHA-256 mismatch")
        self.assertIn("actual " + self.sha256, result.stderr)

    def test_cli_rejects_valid_xex_with_wrong_title_id(self):
        result = self.run_cli(
            self.xex_path,
            "--expect-sha256",
            self.sha256,
            "--expect-title-id",
            "0x12345678",
        )

        self.assert_clean_failure(result, "title ID mismatch")
        self.assertIn("actual 0x5454087C", result.stderr)

    def test_cli_does_not_allow_partial_identity_verification(self):
        cases = [
            (("--expect-title-id", "0x5454087C"), "must be used together"),
            (("--expect-sha256", self.sha256), "must be used together"),
            (
                (
                    "--expect-sha256",
                    self.sha256[:12],
                    "--expect-title-id",
                    "0x5454087C",
                ),
                "exactly 64 hexadecimal digits",
            ),
        ]
        for arguments, message in cases:
            with self.subTest(arguments=arguments):
                result = self.run_cli(self.xex_path, *arguments)
                self.assertEqual(result.returncode, 2)
                self.assert_clean_failure(result, message)

    def test_manifest_resolves_xex_relative_to_manifest(self):
        config = self.root / "config"
        config.mkdir()
        manifest_xex = config / "default.xex"
        manifest_xex.write_bytes(self.fixture)
        manifest = config / "manifest.toml"
        manifest.write_text(
            """[project]
name = "synthetic"

[entrypoint]
file_path = "default.xex"
""",
            encoding="utf-8",
        )

        result = self.run_cli(
            "--manifest",
            manifest,
            "--expect-sha256",
            self.sha256,
            "--expect-title-id",
            "0x5454087C",
        )

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(f"XEX path: {manifest_xex}", result.stdout)

    def test_malformed_and_truncated_inputs_fail_cleanly(self):
        missing_execution = make_xex(include_execution=False)
        bad_magic = b"NOPE" + self.fixture[4:]
        truncated_table = self.fixture[:28]
        bad_execution_offset = bytearray(self.fixture)
        struct.pack_into(">I", bad_execution_offset, 28, 0x70)
        excessive_count = bytearray(self.fixture)
        struct.pack_into(">I", excessive_count, 20, 0xFFFFFFFF)

        cases = {
            "short": b"XEX2",
            "bad-magic": bad_magic,
            "truncated-table": truncated_table,
            "missing-execution": missing_execution,
            "execution-out-of-bounds": bytes(bad_execution_offset),
            "excessive-count": bytes(excessive_count),
        }
        for name, contents in cases.items():
            with self.subTest(name=name):
                path = self.root / (name + ".xex")
                path.write_bytes(contents)
                result = self.run_cli(path)
                self.assertEqual(result.returncode, 1)
                self.assert_clean_failure(result, "xex_info: error:")

    def test_missing_manifest_entrypoint_fails_cleanly(self):
        manifest = self.root / "bad.toml"
        manifest.write_text(
            """[project]
name = "synthetic"
""",
            encoding="utf-8",
        )

        result = self.run_cli("--manifest", manifest)

        self.assertEqual(result.returncode, 1)
        self.assert_clean_failure(result, "no [entrypoint] table")


if __name__ == "__main__":
    unittest.main()
