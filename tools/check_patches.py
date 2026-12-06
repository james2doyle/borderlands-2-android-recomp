#!/usr/bin/env python3
r"""Validate the android/patches/*.patch set structurally.

A patch file is the one artifact in this repo with no compiler behind it: a
malformed patch applies to nothing and fails only when someone tries to build
from a fresh SDK fetch. This catches the structural defects that make a patch
unusable, without needing an SDK tree, network access, or a device.

Checks per patch:
  1. The file ends with a newline. `patch` reports "unexpectedly ends in
     middle of line" and refuses the whole file otherwise. This is what
     14-vulkan-fence-poll.patch shipped with from its first commit
     (49d9706, 2026-11-27) until it was repaired on 2026-12-05.
  2. Every hunk header parses as @@ -a[,b] +c[,d] @@.
  3. Each hunk's declared old/new line counts match its body. A hand-edited
     patch usually drifts here.
  4. Every hunk body line starts with ' ', '+', '-', or a backslash (the
     "\ No newline at end of file" marker). A stray line means the diff was
     edited by hand.
  5. At least one ---/+++ file header pair exists, so `patch -p1` has a target.
  6. No CRLF line endings.

Deliberately NOT checked: whether the context lines exist in the SDK. That
needs the pinned tree, which is gitignored and requires a network fetch, so it
belongs in a separate full-application check rather than a commit hook.

Usage:
  python3 -B tools/check_patches.py            # all patches
  python3 -B tools/check_patches.py --staged   # only staged/changed patches
  python3 -B tools/check_patches.py --selftest # verify it catches known defects

Exit status 0 when clean, 1 when any patch is malformed.
"""
from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys

PATCH_DIR = "android/patches"
HUNK_RE = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")
BODY_PREFIXES = (" ", "+", "-", "\\")


def read_bytes(path: str) -> bytes:
    with open(path, "rb") as f:
        return f.read()


def parse_hunks(text: str):
    """Yield (header_line, declared_old, declared_new, body_lines) per hunk."""
    lines = text.split("\n")
    i = 0
    while i < len(lines):
        line = lines[i]
        if not line.startswith("@@"):
            i += 1
            continue
        m = HUNK_RE.match(line)
        if not m:
            yield (line, None, None, [])
            return
        old = int(m.group(2)) if m.group(2) is not None else 1
        new = int(m.group(4)) if m.group(4) is not None else 1
        body = []
        j = i + 1
        while j < len(lines):
            nxt = lines[j]
            if nxt.startswith("@@") or nxt.startswith("--- ") or nxt.startswith("+++ ") \
                    or nxt.startswith("diff "):
                break
            body.append(nxt)
            j += 1
        # A trailing "" comes from the final newline split; it is not a body line
        # unless the patch genuinely has an empty context line there.
        while body and body[-1] == "":
            body.pop()
        yield (line, old, new, body)
        i = j


def check_patch(path: str) -> list[str]:
    """Return a list of problems for one patch file (empty when clean)."""
    problems: list[str] = []
    raw = read_bytes(path)

    if not raw:
        return [f"{path}: empty file"]

    if not raw.endswith(b"\n"):
        problems.append(
            f"{path}: no trailing newline (last byte 0x{raw[-1:].hex()}); "
            f"patch refuses the file with 'unexpectedly ends in middle of line'"
        )

    if b"\r" in raw:
        problems.append(f"{path}: contains CR bytes (CRLF line endings)")

    text = raw.decode("utf-8", errors="surrogateescape")

    if "--- " not in text or "+++ " not in text:
        problems.append(f"{path}: no ---/+++ file header pair")

    for header, old, new, body in parse_hunks(text):
        if old is None:
            problems.append(f"{path}: malformed hunk header {header!r}")
            continue

        actual_old = sum(1 for l in body if l.startswith((" ", "-")))
        actual_new = sum(1 for l in body if l.startswith((" ", "+")))
        if actual_old != old or actual_new != new:
            problems.append(
                f"{path}: hunk {header.split('@@')[1].strip()} declares "
                f"-{old} +{new} but body has -{actual_old} +{actual_new}"
            )

        for n, line in enumerate(body):
            if line and not line.startswith(BODY_PREFIXES):
                problems.append(
                    f"{path}: hunk body line {n + 1} has no ' ', '+', '-' or "
                    f"'\\' prefix: {line[:60]!r}"
                )
                break

    return problems


def list_patches(staged_only: bool) -> list[str]:
    if staged_only:
        out = subprocess.run(
            ["git", "diff", "--cached", "--name-only", "--diff-filter=ACMR"],
            capture_output=True, text=True,
        )
        paths = [p for p in out.stdout.split() if p.startswith(PATCH_DIR + "/")
                 and p.endswith(".patch")]
        return sorted(paths)
    if not os.path.isdir(PATCH_DIR):
        return []
    return sorted(
        os.path.join(PATCH_DIR, n)
        for n in os.listdir(PATCH_DIR)
        if n.endswith(".patch")
    )


def selftest() -> int:
    """Verify the checker catches the defects it exists for."""
    import tempfile

    failures = []

    def expect_defect(name: str, content: bytes, needle: str):
        with tempfile.NamedTemporaryFile("wb", suffix=".patch", delete=False) as f:
            f.write(content)
            tmp = f.name
        try:
            problems = check_patch(tmp)
        finally:
            os.unlink(tmp)
        if not any(needle in p for p in problems):
            failures.append(f"{name}: expected {needle!r}, got {problems or 'no problems'}")

    # 1. truncated file (the real 49d9706 defect)
    expect_defect(
        "truncated",
        b"--- a/x.cpp\n+++ b/x.cpp\n@@ -1,1 +1,2 @@\n a\n+b",
        "no trailing newline",
    )
    # 2. hunk counts that disagree with the body
    expect_defect(
        "count-mismatch",
        b"--- a/x.cpp\n+++ b/x.cpp\n@@ -1,3 +1,3 @@\n a\n-b\n+c\n",
        "declares",
    )
    # 3. malformed hunk header
    expect_defect(
        "bad-header",
        b"--- a/x.cpp\n+++ b/x.cpp\n@@ garbage @@\n a\n",
        "malformed hunk header",
    )
    # 4. body line with no diff prefix
    expect_defect(
        "bad-body-line",
        b"--- a/x.cpp\n+++ b/x.cpp\n@@ -1,2 +1,2 @@\n a\nstray\n",
        "no ' ', '+', '-'",
    )
    # 5. no file header
    expect_defect("no-header", b"@@ -1,1 +1,1 @@\n a\n", "no ---/+++ file header")

    # 6. a well-formed patch must pass
    good = b"--- a/x.cpp\n+++ b/x.cpp\n@@ -1,2 +1,2 @@\n a\n-b\n+c\n"
    with tempfile.NamedTemporaryFile("wb", suffix=".patch", delete=False) as f:
        f.write(good)
        tmp = f.name
    try:
        problems = check_patch(tmp)
    finally:
        os.unlink(tmp)
    if problems:
        failures.append(f"well-formed patch reported problems: {problems}")

    if failures:
        for f in failures:
            print(f"SELFTEST FAIL: {f}", file=sys.stderr)
        return 1
    print("check_patches selftest: OK (6/6 cases)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--staged", action="store_true",
                    help="only validate staged patch files")
    ap.add_argument("--selftest", action="store_true",
                    help="verify the checker catches known defects")
    args = ap.parse_args()

    if args.selftest:
        return selftest()

    patches = list_patches(args.staged)
    if not patches:
        print("check_patches: no patch files to validate")
        return 0

    all_problems: list[str] = []
    for p in patches:
        all_problems.extend(check_patch(p))

    if all_problems:
        print("check_patches: malformed patch file(s):", file=sys.stderr)
        for p in all_problems:
            print(f"  {p}", file=sys.stderr)
        print(f"\n{len(all_problems)} problem(s) in {len(patches)} patch file(s).",
              file=sys.stderr)
        print("Regenerate the patch with `git diff` / `diff -u` against the",
              file=sys.stderr)
        print("pinned SDK base rather than editing it by hand.", file=sys.stderr)
        return 1

    print(f"check_patches: OK ({len(patches)} patch file(s))")
    return 0


if __name__ == "__main__":
    sys.exit(main())
