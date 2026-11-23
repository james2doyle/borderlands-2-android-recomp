#!/usr/bin/env bash
# Run the host codegen for the Borderlands 2 executable and keep unchanged
# generated files' timestamps, so Ninja recompiles only the partition that
# changed. The `goty` in this filename is a legacy identifier, not a
# Borderlands 1 GOTY target.
#
# Usage: android/codegen_goty.sh [manifest]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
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

rm -rf "$PREV"
if [ -d "$OUT" ]; then
    cp -a "$OUT" "$PREV"
fi

echo "== codegen $(basename "$MANIFEST") =="
REXCODEGEN_SKIP_GAP_FILL=1 "$REXGLUE" --log-level debug \
    --log-file "$ROOT/artifacts/codegen.log" \
    codegen "$MANIFEST" --ignore-stamp

python3 "$ROOT/android/split_registry.py" "$OUT/borderlands_register.cpp"

# Patch 2026-11-08 (updated 2026-11-09 for final gaps): the analyzer leaves
# intra-function branches unsealed and emits REX_FATAL, but the labels exist
# in-function. Rewrite known stubs as local gotos. With goty_final gaps the
# 0x82B36370->0x82B36310 back-edge is already fixed by codegen; the remaining
# 0x82B3635C->0x82B36378 forward-edge still needs patching.
python3 - "$OUT/borderlands_recomp.52.cpp" <<'EOF'
import sys
p = sys.argv[1]
s = open(p).read()
patches = [
    (("\t// ERROR: conditional branch to unknown address 0x82B36310\n"
      "\tif (!ctx.cr6.eq) REX_FATAL(\"Unresolved branch from 0x82B36370 to 0x82B36310\");"),
     ("\t// NOTE 2026-11-08: analyzer left this intra-function back-edge unsealed\n"
      "\t// (same-function label loc_82B36310 exists above); REX_FATAL replaced\n"
      "\t// with the correct local goto. Regenerate check: codegen must emit goto.\n"
      "\tif (!ctx.cr6.eq) goto loc_82B36310;")),
    (("\t// ERROR: conditional branch to unknown address 0x82B36378\n"
      "\tif (ctx.cr6.eq) REX_FATAL(\"Unresolved branch from 0x82B3635C to 0x82B36378\");"),
     ("\t// NOTE 2026-11-09: same class, forward-edge in sub_82B36288 with final gaps\n"
      "\t// (label loc_82B36378 exists in-function); REX_FATAL replaced with goto.\n"
      "\tif (ctx.cr6.eq) goto loc_82B36378;")),
]
for old, new in patches:
    if s.count(old) == 1:
        s = s.replace(old, new)
        print("patched", old.split()[-1])
    elif new.split()[-1] in s or "goto loc_82B363" in s:
        print("already fixed or absent, skipping:", old.split()[-1])
    else:
        print("pattern not found, skipping:", old.split()[-1])
open(p, "w").write(s)
EOF

# Patch recomp.69.cpp sub_82B794DC back-edge (runtime FATAL 2026-11-10).
python3 - "$OUT/borderlands_recomp.69.cpp" <<'EOF'
import sys
p = sys.argv[1]
s = open(p).read()
old = "\tif (ctx.cr6.lt) REX_FATAL(\"Unresolved branch from 0x82B79670 to 0x82B794DC\");"
new = ("\t// NOTE 2026-11-10: intra-function back-edge in sub_82B794DC\n"
       "\t// (label loc_82B794DC exists at function top); REX_FATAL replaced with goto.\n"
       "\tif (ctx.cr6.lt) goto loc_82B794DC;")
if s.count(old) == 1:
    open(p, "w").write(s.replace(old, new))
    print("patched 82B79670->82B794DC edge")
else:
    print("82B79670 patch skipped")
EOF

# Generic patch: all intra-function Unresolved branch REX_FATALs whose
# loc_<target> label exists in the same file -> local goto (25 pairs
# found 2026-11-10; each would surface as a runtime [FATAL] in turn).
python3 - "$OUT" <<'EOF'
import glob, re, sys
outdir = sys.argv[1]
pat = re.compile(r'if\s*(\([^;]*?\))\s*REX_FATAL\("Unresolved branch from 0x[0-9A-Fa-f]+ to (0x[0-9A-Fa-f]+)"\);')
npatched = 0
for p in sorted(glob.glob(outdir + "/borderlands_recomp.*.cpp")):
    s = open(p).read()
    def repl(m):
        tgt = m.group(2)
        if ("loc_" + tgt[2:] + ":") in s:
            return f"if {m.group(1)} goto loc_{tgt[2:]};"
        return m.group(0)
    s2 = pat.sub(repl, s)
    if s2 != s:
        open(p, "w").write(s2)
        npatched += 1
print(f"generic goto-patched files: {npatched}")
EOF

# Generic self-loop patch: Unresolved function b-to-own-entry -> goto
# loc_<target> (5 sites found 2026-11-10). Also handles the // ERROR:
# conditional variants if their target label is in the same file.
python3 - "$OUT" <<'EOF'
import glob, re, sys
outdir = sys.argv[1]
pat = re.compile(
    r'\t// b ((?:0x[0-9A-Fa-f]+))\n\t// FATAL: unresolved function (?:0x[0-9A-Fa-f]+) \(no CallTarget in FunctionNode\)\n\tREX_FATAL\("Unresolved call from (?:0x[0-9A-Fa-f]+) to (?:0x[0-9A-Fa-f]+)"\);\n\treturn;\n')
npatched = 0
for p in sorted(glob.glob(outdir + "/borderlands_recomp.*.cpp")):
    s = open(p).read()
    out = []
    last = 0
    changed = False
    for m in pat.finditer(s):
        tgt = m.group(1).upper()
        if ("loc_" + tgt[2:] + ":") in s:
            out.append(s[last:m.start()])
            out.append(f"\t// b {tgt}\n\tgoto loc_{tgt[2:]};\n")
            last = m.end()
            changed = True
    if changed:
        out.append(s[last:])
        open(p, "w").write("".join(out))
        npatched += 1
print(f"self-loop goto-patched files: {npatched}")
EOF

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
