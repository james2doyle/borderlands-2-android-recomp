#!/usr/bin/env bash
# Run the host codegen for the Borderlands 2 executable and keep unchanged
# generated files' timestamps, so Ninja recompiles only the partition that
# changed. The `goty` in this filename is a legacy identifier, not a
# Borderlands 1 GOTY target.
#
# Usage: android/codegen_goty.sh [--force] [manifest]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
FORCE=0
if [ "${1:-}" = "--force" ]; then
    FORCE=1
    shift
fi
MANIFEST=${1:-$ROOT/borderlands_goty_manifest.toml}
REXGLUE=${REXGLUE:-$ROOT/tools/rexglue-sdk-android/out/linux-amd64/rexglue}
OUT=$ROOT/generated/default
PREV=$ROOT/generated/previous

[ -f "$MANIFEST" ] || { echo "missing manifest: $MANIFEST" >&2; exit 1; }

# Refuse a valid but unsupported XEX before replacing generated/previous.
# Both checks are required: Title ID alone cannot identify the exact build.
BL2_XEX_SHA256=0C30B8D4B842D5CC4ADCE35826129B9E1EFE1055A7DDCF28194511B45898AF16
BL2_XEX_TITLE_ID=0x5454087C
echo "== XEX identity preflight =="
if ! python3 "$ROOT/tools/xex_info.py" --manifest "$MANIFEST" \
    --expect-sha256 "$BL2_XEX_SHA256" \
    --expect-title-id "$BL2_XEX_TITLE_ID"; then
    echo "XEX identity preflight failed; codegen was not run" >&2
    exit 1
fi

[ -x "$REXGLUE" ] || { echo "missing host rexglue: $REXGLUE" >&2; exit 1; }

if [ "$FORCE" != 1 ] && python3 "$ROOT/tools/codegen_fingerprint.py" \
    --root "$ROOT" --manifest "$MANIFEST" --rexglue "$REXGLUE" \
    --out "$OUT" --check; then
    echo "== generated code is current; use --force to regenerate =="
    exit 0
fi

rm -rf "$PREV"
if [ -d "$OUT" ]; then
    cp -a "$OUT" "$PREV"
fi

echo "== codegen $(basename "$MANIFEST") =="
REXCODEGEN_SKIP_GAP_FILL=1 "$REXGLUE" --log-level debug \
    --log-file "$ROOT/artifacts/codegen.log" \
    codegen "$MANIFEST" --ignore-stamp

python3 "$ROOT/android/split_registry.py" "$OUT/borderlands_register.cpp"

echo "== generated control-flow post-process =="
python3 "$ROOT/tools/codegen_postprocess.py" patch "$OUT"
python3 "$ROOT/tools/codegen_postprocess.py" patch --check "$OUT"

echo "== generated hook-call audit =="
python3 "$ROOT/tools/codegen_postprocess.py" audit-hooks \
    --source "$ROOT/src" --write "$OUT"
python3 "$ROOT/tools/codegen_postprocess.py" audit-hooks \
    --source "$ROOT/src" --check "$OUT"

python3 "$ROOT/tools/codegen_fingerprint.py" \
    --root "$ROOT" --manifest "$MANIFEST" --rexglue "$REXGLUE" \
    --out "$OUT" --write

if [ -d "$PREV" ]; then
    changed=0
    while IFS= read -r file; do
        rel=${file#"$OUT"/}
        if [ -f "$PREV/$rel" ] && cmp -s "$file" "$PREV/$rel"; then
            touch -r "$PREV/$rel" "$file"
        else
            changed=$((changed + 1))
        fi
    done < <(find "$OUT" -type f)
    echo "== changed generated files: $changed =="
fi
