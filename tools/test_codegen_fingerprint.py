#!/usr/bin/env python3
"""Offline tests for codegen generation fingerprints."""
from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from codegen_fingerprint import (  # noqa: E402
    compute_fingerprint,
    generation_is_current,
    read_stamp,
    write_stamp,
)


class CodegenFingerprintTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory(prefix="bl2-fingerprint-test-")
        self.root = Path(self.temp.name)
        self.addCleanup(self.temp.cleanup)
        self.manifest = self.root / "manifest.toml"
        self.manifest.write_text(
            '[entrypoint]\nfile_path = "game/default.xex"\nincludes = ["gaps.toml"]\n',
            encoding="utf-8",
        )
        (self.root / "gaps.toml").write_text("[functions]\n", encoding="utf-8")
        self.rexglue = self.root / "rexglue"
        self.rexglue.write_bytes(b"generator-v1")
        self.out = self.root / "generated" / "default"
        self.out.mkdir(parents=True)
        for name in ("sources.cmake", "borderlands_init.h", "borderlands_pch.h", "borderlands_recomp.0.cpp"):
            (self.out / name).write_text("// generated\n", encoding="utf-8")
        self.xex_sha256 = "0C30B8D4B842D5CC4ADCE35826129B9E1EFE1055A7DDCF28194511B45898AF16"

    def fingerprint(self) -> str:
        return compute_fingerprint(self.root, self.manifest, self.rexglue, self.xex_sha256)

    def test_unchanged_inputs_have_stable_fingerprint(self) -> None:
        self.assertEqual(self.fingerprint(), self.fingerprint())

    def test_included_gap_change_invalidates_fingerprint(self) -> None:
        before = self.fingerprint()
        (self.root / "gaps.toml").write_text('[functions]\n"0x82340000" = {}\n', encoding="utf-8")
        self.assertNotEqual(before, self.fingerprint())

    def test_generator_change_invalidates_fingerprint(self) -> None:
        before = self.fingerprint()
        self.rexglue.write_bytes(b"generator-v2")
        self.assertNotEqual(before, self.fingerprint())

    def test_postprocess_script_change_invalidates_fingerprint(self) -> None:
        tools = self.root / "tools"
        tools.mkdir()
        script = tools / "codegen_postprocess.py"
        script.write_text("# v1\n", encoding="utf-8")
        before = self.fingerprint()
        script.write_text("# v2\n", encoding="utf-8")
        self.assertNotEqual(before, self.fingerprint())

    def test_stamp_round_trip_and_missing_output_invalidation(self) -> None:
        fingerprint = self.fingerprint()
        write_stamp(self.out, fingerprint)
        self.assertEqual(read_stamp(self.out), fingerprint)
        self.assertTrue(generation_is_current(self.out, fingerprint))
        (self.out / "borderlands_recomp.0.cpp").unlink()
        self.assertFalse(generation_is_current(self.out, fingerprint))

    def test_stamp_is_versioned_json(self) -> None:
        fingerprint = self.fingerprint()
        write_stamp(self.out, fingerprint)
        data = json.loads((self.out / ".codegen-fingerprint.json").read_text(encoding="utf-8"))
        self.assertEqual(data["schema"], 1)
        self.assertEqual(data["fingerprint"], fingerprint)


if __name__ == "__main__":
    unittest.main()
