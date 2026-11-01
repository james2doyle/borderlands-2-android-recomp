#!/usr/bin/env python3
"""Turn classified gaps into a ReXGlue functions include file.

Runs classify.analyze(), then labels every code segment inside a gap as
  function          - referenced from outside (pointer in data with a pointer
                      neighbour, lis/addi materialisation, or a bl / b from
                      outside the gap) and starts right after a terminator
  continuation      - tail of the previous function (no terminator before it,
                      or only reached by branches) -> NOT registered
  data              - mostly pointers / invalid words
  unreferenced-code - valid code nobody points at -> NOT registered (review)
and writes:
  --out-toml  [functions.0xADDR] name = "sub_ADDR" entries; include it from the
              manifest with   [entrypoint]  includes = ["functions_gaps.toml"]
  --out-csv   gap_classification.csv with gapClass / segments columns

Import thunk blocks (records + mtctr r11; bctr) are detected automatically;
--import-range LO-HI overrides that (hex, e.g. 83346620-83347C00).
"""
import argparse, collections, csv, datetime, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import classify  # noqa: E402

MTCTR_R11, BCTR = 0x7D6903A6, 0x4E800420

def looks_like_import_thunks(c, gs, nx):
    """XEX import thunks in the raw image are 16-byte records:
    <record word> <record word> mtctr r11 ; bctr   (record words are not valid
    instructions, opcode 0). Virtual-call thunks (lwz r11 ; lwz r11 ; mtctr ; bctr)
    look similar but are real functions, so the record-word check matters."""
    ws = [c.W(a) for a in range(gs, nx, 4)]
    nz = [w for w in ws if w]
    pairs = sum(1 for i in range(2, len(ws) - 1)
                if ws[i] == MTCTR_R11 and ws[i + 1] == BCTR and (ws[i - 1] >> 26) == 0 and (ws[i - 2] >> 26) == 0)
    return pairs >= 1 and pairs * 4 >= 0.75 * len(nz)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--image', required=True)
    ap.add_argument('--candidates', required=True)
    ap.add_argument('--out-toml', required=True)
    ap.add_argument('--out-csv', required=True)
    ap.add_argument('--base', type=lambda s: int(s, 16), default=None)
    ap.add_argument('--import-range', default=None, help='hex LO-HI of the import thunk block (default: auto-detect)')
    ap.add_argument('--ptr-hi', type=lambda s: int(s, 16), default=None,
                    help='upper bound (hex) for "looks like a pointer"; default: end of image')
    ap.add_argument('--watch', nargs='*', default=[], help='hex gap starts to print verdicts for')
    a = ap.parse_args()

    c = classify.analyze(a.image, a.candidates, a.base)
    W, TS, TE, BASE = c.W, c.TS, c.TE, c.BASE
    ptr_hi = a.ptr_hi if a.ptr_hi is not None else c.END
    imp = None
    if a.import_range:
        lo, hi = a.import_range.split('-'); imp = (int(lo, 16), int(hi, 16))

    def nbr(loc):
        return sum(1 for d in (-8, -4, 4, 8) if TS <= (W(loc + d) or 0) < TE)
    def isptr(x):
        return x is not None and BASE <= x < ptr_hi

    final = []; reg = []
    for o in c.out:
        gs = int(o['gapStart'], 16); nx = int(o['next'], 16)
        det = []; classes = []
        if o['cls'] == 'padding':
            classes = ['padding']
        elif (imp and imp[0] <= gs < imp[1]) or (not imp and looks_like_import_thunks(c, gs, nx)):
            classes = ['import-thunks']
        else:
            for s in o['starts'].split(' | '):
                if not s:
                    continue
                addr, conf, n, ev = s.split(':', 3); ai = int(addr, 16); ni = int(n[:-3])
                dref = [l for l in c.datarefs.get(ai, []) if nbr(l) >= 1]
                cref = c.coderefs.get(ai, [])
                outside_bl = [x for x in c.branchrefs.get(ai, [])
                              if (W(x) & 1) or not (int(o['prev'], 16) <= x < nx)]
                segws = [W(x) for x in range(ai, ai + 4 * ni, 4)]
                if 'invalid-words' in ev and sum(isptr(x) for x in segws) >= len(segws) // 2:
                    cl = 'data'
                elif (dref or cref or outside_bl) and 'invalid-words' not in ev and 'prev-not-terminator' not in ev:
                    cl = 'function'
                    why = []
                    if dref: why.append('ptr in data @%08X (%d refs)' % (dref[0], len(dref)))
                    if cref: why.append('lis/addi in code @%08X (%d refs)' % (cref[0], len(cref)))
                    if outside_bl: why.append('branch from %08X' % outside_bl[0])
                    reg.append((ai, ni, o['prev'], '; '.join(why)))
                elif 'prev-not-terminator' in ev or c.branchrefs.get(ai):
                    cl = 'continuation'
                elif 'invalid-words' in ev:
                    cl = 'data'
                else:
                    cl = 'unreferenced-code'
                det.append('%s:%s:%s' % (addr, cl, n)); classes.append(cl)
        gcls = '+'.join(sorted(set(classes))) if classes else 'unknown'
        final.append(dict(gapStart=o['gapStart'], gapBytes=o['gapBytes'], prev=o['prev'], next=o['next'],
                          prevLastInsn=o['prevLastInsn'], gapClass=gcls,
                          registeredStarts=' '.join('%08X' % r[0] for r in reg if gs <= r[0] < nx),
                          segments=' | '.join(det), evidence=o['starts'], firstWords=o['firstWords']))
    with open(a.out_csv, 'w', newline='') as f:
        wr = csv.DictWriter(f, fieldnames=list(final[0].keys())); wr.writeheader(); wr.writerows(final)
    print('gap classes', collections.Counter(f['gapClass'] for f in final))
    print('segment classes', collections.Counter(d.split(':')[1] for f in final for d in f['segments'].split(' | ') if d))
    print('registered', len(reg), 'gaps with >1 registered', sum(1 for f in final if len(f['registeredStarts'].split()) > 1))
    reg.sort()
    with open(a.out_toml, 'w', newline='\n') as f:
        f.write('# Function starts recovered from analyzer gaps (%s).\n' % datetime.date.today().isoformat())
        f.write('# Generated by ReXGlueKit gaps/finalize.py from the decrypted XEX image.\n')
        f.write('# Each entry: valid PPC code starting right after a terminator/padding, with an\n')
        f.write('# absolute pointer to it in data (vtable/fn-ptr table), a lis/addi address\n')
        f.write('# materialisation in .text, or a branch from outside its gap.\n\n')
        for addr, n, p, why in reg:
            f.write('# after sub_%s, %d insns; %s\n[functions.0x%08X]\nname = "sub_%08X"\n\n' % (p, n, why, addr, addr))
    for w in a.watch:
        w = w.upper().replace('0X', '')
        print(w, [f['gapClass'] + ' ' + f['segments'] for f in final if f['gapStart'] == w or w in f['segments']])
    print('wrote', a.out_toml, 'and', a.out_csv)

if __name__ == '__main__':
    main()
