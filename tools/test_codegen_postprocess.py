#!/usr/bin/env python3
"""Offline tests for generated-code post-processing and hook-call auditing."""
from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from codegen_postprocess import (  # noqa: E402
    PatchSummary,
    HookRewriteSummary,
    collect_hooked_functions,
    find_hook_bypasses,
    patch_unresolved_branches,
    rewrite_hook_bypasses,
)


class CodegenPostprocessTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory(prefix="bl2-codegen-test-")
        self.generated = Path(self.temp.name)
        self.addCleanup(self.temp.cleanup)

    def write_generated(self, text: str, name: str = "borderlands_recomp.0.cpp") -> Path:
        path = self.generated / name
        path.write_text(text, encoding="utf-8")
        return path

    def test_conditional_branch_to_local_label_is_repaired(self) -> None:
        path = self.write_generated(
            "DEFINE_REX_FUNC(sub_11111111) {\n"
            "\t// ERROR: conditional branch to unknown address 0x22222222\n"
            '\tif (ctx.cr6.eq) REX_FATAL("Unresolved branch from 0x11111110 to 0x22222222");\n'
            "loc_22222222:\n"
            "\treturn;\n"
            "}\n"
        )

        summary = patch_unresolved_branches(self.generated)

        self.assertIsInstance(summary, PatchSummary)
        self.assertEqual(summary.branches_patched, 1)
        self.assertEqual(summary.files_changed, 1)
        self.assertEqual(summary.unresolved_remaining, 0)
        text = path.read_text(encoding="utf-8")
        self.assertIn("if (ctx.cr6.eq) goto loc_22222222;", text)
        self.assertNotIn("Unresolved branch", text)

    def test_label_in_another_function_is_not_treated_as_local(self) -> None:
        path = self.write_generated(
            "DEFINE_REX_FUNC(sub_11111111) {\n"
            '\tif (ctx.cr6.eq) REX_FATAL("Unresolved branch from 0x11111110 to 0x22222222");\n'
            "\treturn;\n"
            "}\n"
            "DEFINE_REX_FUNC(sub_33333333) {\n"
            "loc_22222222:\n"
            "\treturn;\n"
            "}\n"
        )

        summary = patch_unresolved_branches(self.generated)

        self.assertEqual(summary.branches_patched, 0)
        self.assertEqual(summary.files_changed, 0)
        self.assertEqual(summary.unresolved_remaining, 1)
        self.assertIn("Unresolved branch", path.read_text(encoding="utf-8"))

    def test_unresolved_self_loop_to_local_entry_is_repaired(self) -> None:
        path = self.write_generated(
            "DEFINE_REX_FUNC(sub_1234ABCD) {\n"
            "loc_1234ABCD:\n"
            "\t// b 0x1234ABCD\n"
            "\t// FATAL: unresolved function 0x1234ABCD (no CallTarget in FunctionNode)\n"
            '\tREX_FATAL("Unresolved call from 0x1234ABCC to 0x1234ABCD");\n'
            "\treturn;\n"
            "}\n"
        )

        summary = patch_unresolved_branches(self.generated)

        self.assertEqual(summary.self_loops_patched, 1)
        self.assertEqual(summary.unresolved_remaining, 0)
        text = path.read_text(encoding="utf-8")
        self.assertIn("// b 0x1234ABCD\n\tgoto loc_1234ABCD;", text)
        self.assertNotIn("Unresolved call", text)

    def test_postprocessing_is_idempotent(self) -> None:
        self.write_generated(
            "DEFINE_REX_FUNC(sub_11111111) {\n"
            '\tif (ctx.cr6.eq) REX_FATAL("Unresolved branch from 0x11111110 to 0x22222222");\n'
            "loc_22222222:\n"
            "\treturn;\n"
            "}\n"
        )

        first = patch_unresolved_branches(self.generated)
        second = patch_unresolved_branches(self.generated)

        self.assertEqual(first.branches_patched, 1)
        self.assertEqual(second.branches_patched, 0)
        self.assertEqual(second.files_changed, 0)

    def test_check_mode_reports_required_repairs_without_writing(self) -> None:
        path = self.write_generated(
            "DEFINE_REX_FUNC(sub_11111111) {\n"
            '\tif (ctx.cr6.eq) REX_FATAL("Unresolved branch from 0x11111110 to 0x22222222");\n'
            "loc_22222222:\n"
            "\treturn;\n"
            "}\n"
        )
        before = path.read_bytes()

        result = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "codegen_postprocess.py"), "patch", "--check", str(self.generated)],
            text=True,
            capture_output=True,
            check=False,
        )

        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(path.read_bytes(), before)
        self.assertIn("branches_patched=1", result.stdout + result.stderr)


class HookCallAuditTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory(prefix="bl2-hook-audit-test-")
        self.root = Path(self.temp.name)
        self.source = self.root / "src"
        self.generated = self.root / "generated"
        self.source.mkdir()
        self.generated.mkdir()
        self.addCleanup(self.temp.cleanup)

    def test_collects_only_guest_hook_definitions(self) -> None:
        (self.source / "hooks.cpp").write_text(
            "REX_HOOK_RAW(sub_1234ABCD) {}\n"
            "// REX_HOOK_RAW(sub_DEADBEEF) {}\n"
            "REX_HOOK_RAW(__imp__XamInputGetState) {}\n"
            "REX_EXTERN(__imp__sub_55555555);\n",
            encoding="utf-8",
        )

        hooks = collect_hooked_functions(self.source)

        self.assertEqual(hooks, {"sub_1234ABCD"})

    def test_finds_direct_original_calls_that_bypass_hooks(self) -> None:
        (self.source / "hooks.cpp").write_text(
            "REX_HOOK_RAW(sub_1234ABCD) {}\n"
            "REX_HOOK_RAW(sub_1234ABEF) {}\n",
            encoding="utf-8",
        )
        path = self.generated / "borderlands_recomp.7.cpp"
        path.write_text(
            "\t__imp__sub_1234ABCD(ctx, base);\n"
            "\tsub_1234ABEF(ctx, base);\n"
            "\t__imp__sub_55555555(ctx, base);\n",
            encoding="utf-8",
        )
        hooks = collect_hooked_functions(self.source)

        bypasses = find_hook_bypasses(self.generated, hooks)

        self.assertEqual(len(bypasses), 1)
        self.assertEqual(bypasses[0].symbol, "sub_1234ABCD")
        self.assertEqual(bypasses[0].line, 1)
        self.assertEqual(bypasses[0].path, path)

    def test_rewrite_routes_hooked_calls_through_overridable_symbol(self) -> None:
        (self.source / "hooks.cpp").write_text("REX_HOOK_RAW(sub_1234ABCD) {}\n", encoding="utf-8")
        path = self.generated / "borderlands_recomp.7.cpp"
        path.write_text(
            "\t__imp__sub_1234ABCD(ctx, base);\n"
            "\t__imp__sub_55555555(ctx, base);\n",
            encoding="utf-8",
        )
        hooks = collect_hooked_functions(self.source)

        summary = rewrite_hook_bypasses(self.generated, hooks)

        self.assertIsInstance(summary, HookRewriteSummary)
        self.assertEqual(summary.calls_rewritten, 1)
        self.assertEqual(summary.files_changed, 1)
        self.assertEqual(find_hook_bypasses(self.generated, hooks), [])
        self.assertEqual(
            path.read_text(encoding="utf-8"),
            "\tsub_1234ABCD(ctx, base);\n\t__imp__sub_55555555(ctx, base);\n",
        )

    def test_audit_check_fails_on_bypass_without_writing(self) -> None:
        (self.source / "hooks.cpp").write_text("REX_HOOK_RAW(sub_1234ABCD) {}\n", encoding="utf-8")
        path = self.generated / "borderlands_recomp.7.cpp"
        path.write_text("\t__imp__sub_1234ABCD(ctx, base);\n", encoding="utf-8")
        before = path.read_bytes()

        result = subprocess.run(
            [
                sys.executable,
                str(ROOT / "tools" / "codegen_postprocess.py"),
                "audit-hooks",
                "--source",
                str(self.source),
                "--check",
                str(self.generated),
            ],
            text=True,
            capture_output=True,
            check=False,
        )

        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(path.read_bytes(), before)
        self.assertIn("sub_1234ABCD", result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
