#!/usr/bin/env python3
"""Safe post-processing and audits for generated Borderlands recompilation code.

The generated tree is derivative output. This module only repairs unresolved
control flow when the destination label is provably inside the same generated
function, and audits direct calls that would bypass project PPC hooks.
"""
from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path


FUNCTION_START_RE = re.compile(r"^DEFINE_REX_FUNC\((sub_[0-9A-Fa-f]{8})\)\s*\{\s*$")
LABEL_RE = re.compile(r"^\s*loc_([0-9A-Fa-f]{8}):\s*$", re.MULTILINE)
BRANCH_RE = re.compile(
    r'if\s*(\([^;]*?\))\s*REX_FATAL\("Unresolved branch from '
    r'0x[0-9A-Fa-f]+ to (0x[0-9A-Fa-f]+)"\);'
)
SELF_LOOP_RE = re.compile(
    r'(?m)^(?P<indent>[ \t]*)// b (?P<target>0x[0-9A-Fa-f]{8})\n'
    r'[ \t]*// FATAL: unresolved function 0x[0-9A-Fa-f]{8} '
    r'\(no CallTarget in FunctionNode\)\n'
    r'[ \t]*REX_FATAL\("Unresolved call from 0x[0-9A-Fa-f]+ to '
    r'0x[0-9A-Fa-f]+"\);\n'
    r'[ \t]*return;\n'
)
HOOK_RE = re.compile(r"^\s*REX_HOOK_RAW\((sub_[0-9A-Fa-f]{8})\)", re.MULTILINE)
DIRECT_ORIGINAL_CALL_RE = re.compile(
    r"(?<![A-Za-z0-9_])__imp__(?P<symbol>sub_[0-9A-Fa-f]{8})\(ctx,\s*base\);"
)

BRANCH_MARKER = 'REX_FATAL("Unresolved branch from '
SELF_LOOP_MARKER = "// FATAL: unresolved function "
DIRECT_ORIGINAL_CALL_MARKER = "__imp__sub_"


@dataclass(frozen=True)
class PatchSummary:
    files_scanned: int
    files_changed: int
    branches_patched: int
    self_loops_patched: int
    unresolved_remaining: int


@dataclass(frozen=True)
class HookBypass:
    path: Path
    line: int
    symbol: str


@dataclass(frozen=True)
class HookRewriteSummary:
    files_scanned: int
    files_changed: int
    calls_rewritten: int
    bypasses_remaining: int


def _recomp_files(generated_dir: Path) -> list[Path]:
    return sorted(generated_dir.glob("borderlands_recomp.*.cpp"))


def _read_text(path: Path) -> str:
    with path.open("r", encoding="utf-8", newline="") as stream:
        return stream.read()


def _write_text_atomic(path: Path, text: str) -> None:
    temporary = path.with_name(path.name + ".tmp")
    with temporary.open("w", encoding="utf-8", newline="") as stream:
        stream.write(text)
    temporary.replace(path)


def _function_blocks(lines: list[str]) -> list[tuple[str, int, int]]:
    blocks: list[tuple[str, int, int]] = []
    start: int | None = None
    name = ""
    for index, line in enumerate(lines):
        if line.startswith("DEFINE_REX_FUNC(sub_"):
            match = FUNCTION_START_RE.match(line)
            if match:
                if start is not None:
                    raise ValueError(f"nested generated function at line {index + 1}")
                start, name = index, match.group(1).upper()
        elif start is not None and line in ("}", "}\n", "}\r\n"):
            blocks.append((name, start, index + 1))
            start = None
    if start is not None:
        raise ValueError(f"unterminated generated function {name}")
    return blocks


def _normalize_symbol(symbol: str) -> str:
    return "sub_" + symbol[4:].upper()


def _patch_function(block: str) -> tuple[str, int, int, int]:
    has_branch = BRANCH_MARKER in block
    has_self_loop = SELF_LOOP_MARKER in block
    if not has_branch and not has_self_loop:
        return block, 0, 0, 0

    labels = {label.upper() for label in LABEL_RE.findall(block)}
    branches = 0
    self_loops = 0

    def replace_branch(match: re.Match[str]) -> str:
        nonlocal branches
        target = match.group(2)[2:].upper()
        if target not in labels:
            return match.group(0)
        branches += 1
        return f"if {match.group(1)} goto loc_{target};"

    def replace_self_loop(match: re.Match[str]) -> str:
        nonlocal self_loops
        target = match.group("target")[2:].upper()
        if target not in labels:
            return match.group(0)
        self_loops += 1
        return f'{match.group("indent")}// b 0x{target}\n{match.group("indent")}goto loc_{target};\n'

    patched = BRANCH_RE.sub(replace_branch, block) if has_branch else block
    if has_self_loop:
        patched = SELF_LOOP_RE.sub(replace_self_loop, patched)
    unresolved = 0
    if has_branch:
        unresolved += len(BRANCH_RE.findall(patched))
    if has_self_loop:
        unresolved += len(SELF_LOOP_RE.findall(patched))
    return patched, branches, self_loops, unresolved


def patch_unresolved_branches(generated_dir: Path, *, dry_run: bool = False) -> PatchSummary:
    """Repair unresolved branches only when their label is in the same function."""
    files = _recomp_files(generated_dir)
    files_changed = branches_patched = self_loops_patched = unresolved_remaining = 0

    for path in files:
        original = _read_text(path)
        lines = original.splitlines(keepends=True)
        blocks = _function_blocks(lines)
        for _, start, end in reversed(blocks):
            block = "".join(lines[start:end])
            patched, branches, self_loops, unresolved = _patch_function(block)
            unresolved_remaining += unresolved
            if patched != block:
                lines[start:end] = patched.splitlines(keepends=True)
                branches_patched += branches
                self_loops_patched += self_loops
        updated = "".join(lines)
        if updated != original:
            files_changed += 1
            if not dry_run:
                _write_text_atomic(path, updated)

    return PatchSummary(
        files_scanned=len(files),
        files_changed=files_changed,
        branches_patched=branches_patched,
        self_loops_patched=self_loops_patched,
        unresolved_remaining=unresolved_remaining,
    )


def collect_hooked_functions(source_dir: Path) -> set[str]:
    """Collect guest function hooks, excluding export hooks and extern declarations."""
    hooks: set[str] = set()
    for path in sorted(source_dir.rglob("*")):
        if path.suffix not in {".cpp", ".h"} or not path.is_file():
            continue
        text = _read_text(path)
        hooks.update(_normalize_symbol(match.group(1)) for match in HOOK_RE.finditer(text))
    return hooks


def find_hook_bypasses(generated_dir: Path, hooks: set[str]) -> list[HookBypass]:
    bypasses: list[HookBypass] = []
    for path in _recomp_files(generated_dir):
        text = _read_text(path)
        if DIRECT_ORIGINAL_CALL_MARKER not in text:
            continue
        for match in DIRECT_ORIGINAL_CALL_RE.finditer(text):
            symbol = _normalize_symbol(match.group("symbol"))
            if symbol not in hooks:
                continue
            line = text.count("\n", 0, match.start()) + 1
            bypasses.append(HookBypass(path=path, line=line, symbol=symbol))
    return bypasses


def rewrite_hook_bypasses(
    generated_dir: Path, hooks: set[str], *, dry_run: bool = False
) -> HookRewriteSummary:
    files = _recomp_files(generated_dir)
    files_changed = calls_rewritten = 0

    for path in files:
        original = _read_text(path)
        if DIRECT_ORIGINAL_CALL_MARKER not in original:
            continue

        def replace(match: re.Match[str]) -> str:
            nonlocal calls_rewritten
            symbol = _normalize_symbol(match.group("symbol"))
            if symbol not in hooks:
                return match.group(0)
            calls_rewritten += 1
            return f"{symbol}(ctx, base);"

        updated = DIRECT_ORIGINAL_CALL_RE.sub(replace, original)
        if updated != original:
            files_changed += 1
            if not dry_run:
                _write_text_atomic(path, updated)

    return HookRewriteSummary(
        files_scanned=len(files),
        files_changed=files_changed,
        calls_rewritten=calls_rewritten,
        bypasses_remaining=len(find_hook_bypasses(generated_dir, hooks)),
    )


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)

    patch = subparsers.add_parser("patch", help="repair same-function unresolved branches")
    patch.add_argument("generated_dir", type=Path)
    patch.add_argument("--check", action="store_true", help="report required repairs without writing")

    audit = subparsers.add_parser("audit-hooks", help="detect direct calls that bypass PPC hooks")
    audit.add_argument("generated_dir", type=Path)
    audit.add_argument("--source", type=Path, default=Path("src"), help="project hook source directory")
    mode = audit.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="fail on bypasses without writing")
    mode.add_argument("--write", action="store_true", help="route bypassing calls through hookable symbols")

    return parser


def main(argv: list[str] | None = None) -> int:
    args = _build_parser().parse_args(argv)
    if args.command == "patch":
        summary = patch_unresolved_branches(args.generated_dir, dry_run=args.check)
        print(
            "codegen postprocess: "
            f"files={summary.files_scanned} changed={summary.files_changed} "
            f"branches_patched={summary.branches_patched} "
            f"self_loops_patched={summary.self_loops_patched} "
            f"unresolved_remaining={summary.unresolved_remaining}"
        )
        return 1 if args.check and (summary.files_changed or summary.unresolved_remaining) else 0

    hooks = collect_hooked_functions(args.source)
    summary = rewrite_hook_bypasses(
        args.generated_dir,
        hooks,
        dry_run=not args.write,
    )
    print(
        "hook audit: "
        f"hooks={len(hooks)} files={summary.files_scanned} changed={summary.files_changed} "
        f"calls_rewritten={summary.calls_rewritten} bypasses_remaining={summary.bypasses_remaining}"
    )
    if summary.bypasses_remaining:
        for bypass in find_hook_bypasses(args.generated_dir, hooks):
            print(f"  {bypass.path}:{bypass.line}: {bypass.symbol} called through __imp__", file=sys.stderr)
    return 1 if summary.bypasses_remaining else 0


if __name__ == "__main__":
    raise SystemExit(main())
