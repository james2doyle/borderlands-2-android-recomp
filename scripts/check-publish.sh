#!/bin/sh
# Publish guard: refuses game data, recompiled output, binaries and personal paths.
# Usage: scripts/check-publish.sh [--staged | --all]
set -eu

MODE="staged"
for arg in "$@"; do
  case "$arg" in
    --all|-All) MODE="all" ;;
    --staged|-Staged) MODE="staged" ;;
    *)
      echo "check-publish.sh: unknown argument: $arg" >&2
      exit 2
      ;;
  esac
done

ROOT="$(git rev-parse --show-toplevel)"
cd "$ROOT"

exec python3 - "$MODE" <<'PY'
import re
import subprocess
import sys
from pathlib import Path

mode = sys.argv[1]
cmd = ["git", "ls-files", "--cached"] if mode == "all" else [
    "git", "diff", "--cached", "--name-only", "--diff-filter=ACMR"
]
files = [f for f in subprocess.check_output(cmd, text=True).splitlines() if f]

large_allow = re.compile(r"^(borderlands(_goty)?_manifest|functions_gaps(_goty)?)\.toml$")
binary_allow = re.compile(r"^android/app/src/main/res/.*\.(png|webp)$")
deny_path = [
    (re.compile(r"^game/(?!README\.md$)"), "game files (user supplies their own)"),
    (re.compile(r"\.(xex|pe)$", re.I), "game executable / extracted image"),
    (re.compile(r"^generated/(?!rexglue\.cmake$)"), "recompiled game code (derivative of the XEX)"),
    (re.compile(r"^(out|artifacts)/"), "build output / analysis artifacts"),
    (re.compile(r"\.(exe|dll|pdb|lib|obj|dmp|log|zip|7z)$", re.I), "binaries, dumps, logs, archives"),
    (re.compile(r"(^|/)(crashdumps|logs|cache|content|shaders?|shader_storage)/"), "runtime data / saves / shader storage"),
    (re.compile(r"\.bak-"), "local backups"),
    (re.compile(r"^tools/rexglue-sdk"), "SDK binaries/source (downloaded by build.bat)"),
]
deny_text = [
    (re.compile(r"[A-Za-z]:\\Users\\"), "absolute user path"),
    (re.compile(r"(?<![\w.\-])/Users/[^/\s]+/|(?<![\w.\-])/home/[^/\s]+/"), "absolute user path"),
    (re.compile(r"OneDrive"), "personal path"),
]

bad = []
for f in files:
    for rx, why in deny_path:
        if rx.search(f):
            bad.append(f"{f} : {why}")
    p = Path(f)
    if not p.is_file():
        continue
    data = p.read_bytes()
    if len(data) > 512 * 1024 and not large_allow.search(f):
        bad.append(f"{f} : larger than 512 KB ({len(data)} B)")
    if len(data) >= 4:
        magic = data[:4]
        if magic == b"XEX2" or magic[:2] == b"MZ":
            bad.append(f"{f} : binary executable content ({magic[:2].decode('ascii', 'replace')})")
    if b"\x00" in data:
        if binary_allow.search(f):
            continue
        bad.append(f"{f} : binary (NUL bytes)")
        continue
    if f in ("scripts/check-publish.ps1", "scripts/check-publish.sh"):
        continue
    text = data.decode("utf-8", errors="replace")
    for rx, why in deny_text:
        m = rx.search(text)
        if m:
            bad.append(f"{f} : {why} ('{m.group(0)}')")

if bad:
    print("check-publish: REFUSED", file=sys.stderr)
    for item in sorted(set(bad)):
        print(f"  {item}", file=sys.stderr)
    sys.exit(1)

print(f"check-publish: OK ({len(files)} files)")
PY
