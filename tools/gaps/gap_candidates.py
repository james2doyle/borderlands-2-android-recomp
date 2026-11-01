#!/usr/bin/env python3
"""Generate gap_candidates.csv from a verbose ReXGlue codegen log.

A "gap" is a byte range between the end of one discovered function and the
start of the next one, as reported by the codegen analyzer. Code that the
analyzer never reached (typically functions only referenced through vtables /
function-pointer tables, or code that follows a `bctr`) lives in these gaps.

Input : a codegen log produced with debug logging, containing lines like
        FunctionNode 0x82123456 (sub_82123456): DISCOVERED with 3 blocks, 41 instructions
        Produce it with (from the project root):
          rexglue.exe --log-level debug --log-file artifacts/codegen/run.log codegen <manifest>.toml --ignore-stamp
        (exact flags: check `rexglue.exe --help`; this is how the Borderlands log was made, inferred)
Output: CSV with columns prev,gapStart,gap,next (hex addresses, gap in bytes).

Heuristic (same as the Borderlands run): end = start + 4 * instructions. That
assumes each function's instructions are contiguous; functions with
non-contiguous blocks can produce false gaps, which classify.py then labels
as continuation/padding.
"""
import argparse, csv, re, sys

PAT = re.compile(r'FunctionNode 0x([0-9A-Fa-f]{8}) .*DISCOVERED with (\d+) blocks, (\d+) instructions')

def build(log_path, min_gap=8):
    known = {}
    with open(log_path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = PAT.search(line)
            if m:
                known.setdefault(int(m.group(1), 16), int(m.group(3)))  # first report wins (log has duplicates)
    addrs = sorted(known)
    rows = []
    for a, b in zip(addrs, addrs[1:]):
        gs = a + 4 * known[a]
        gap = b - gs
        if gap >= min_gap:
            rows.append(dict(prev='%08X' % a, gapStart='%08X' % gs, gap=str(gap), next='%08X' % b))
    return known, rows

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--codegen-log', required=True, help='verbose codegen log containing DISCOVERED lines')
    ap.add_argument('--out', required=True, help='output CSV (e.g. artifacts/build/gap_candidates.csv)')
    ap.add_argument('--min-gap', type=int, default=8,
                    help='minimum gap size in bytes (default 8; 4-byte gaps are almost always alignment\n'
                         'padding - Borderlands had 26,982 of them, 87 non-zero)')
    a = ap.parse_args()
    known, rows = build(a.codegen_log, a.min_gap)
    if not known:
        sys.exit('no DISCOVERED lines found - was codegen run with debug logging?')
    with open(a.out, 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=['prev', 'gapStart', 'gap', 'next'], quoting=csv.QUOTE_ALL)
        w.writeheader(); w.writerows(rows)
    print('functions %d, gaps %d, gap bytes %d -> %s' % (len(known), len(rows), sum(int(r['gap']) for r in rows), a.out))

if __name__ == '__main__':
    main()
