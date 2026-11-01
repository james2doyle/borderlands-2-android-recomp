#!/usr/bin/env python3
"""Classify analyzer gaps in a decrypted Xbox 360 PE image (padding / data / code)
and rate candidate function starts inside them (high / medium / low).

Inputs : --image       decrypted, decompressed PE (xex_extract.py output)
         --candidates  gap_candidates.csv (gap_candidates.py output)
Output : --out         gap_classification.csv (first pass; finalize.py rewrites it
                       with a gapClass/segments verdict)

Evidence used for a candidate start S inside a gap:
  * .pdata entry at S
  * a big-endian word == S in a non-executable section (vtable / fn-ptr table)
  * lis rX,hi + addi/ori rX,lo pair in .text materialising S
  * a direct b/bl to S
  * prologue (mflr r12 / mflr r0 / stwu r1)
Everything here is a heuristic. Nothing is executed; the image is only read.
"""
import argparse, bisect, collections, csv, struct

PROLOG = {0x7D8802A6: 'mflr r12', 0x7C0802A6: 'mflr r0'}

def is_term(w):
    return w in (0x4E800020, 0x4E800420) or (w >> 26 == 18 and not w & 1)  # blr, bctr, b (not bl)

def valid(w):
    if w == 0:
        return False
    op = w >> 26
    return op not in (0, 1, 56, 57, 60, 61) or op in (4, 5, 6)

class Ctx:
    pass

def load_image(image_path, base=None):
    c = Ctx()
    img = open(image_path, 'rb').read()
    pe = struct.unpack('<I', img[0x3c:0x40])[0]
    ns = struct.unpack('<H', img[pe + 6:pe + 8])[0]
    opt = struct.unpack('<H', img[pe + 20:pe + 22])[0]
    c.BASE = base if base is not None else struct.unpack('<I', img[pe + 52:pe + 56])[0]
    c.img = img
    c.END = c.BASE + len(img)
    c.secs = []
    s = pe + 24 + opt
    for i in range(ns):
        n, vs, va, rs, ro = struct.unpack('<8sIIII', img[s + 40 * i:s + 40 * i + 24])
        ch = struct.unpack('<I', img[s + 40 * i + 36:s + 40 * i + 40])[0]
        c.secs.append((n.rstrip(b'\0').decode(errors='replace'), c.BASE + va, vs, ch))
    def W(a):
        o = a - c.BASE
        return struct.unpack('>I', img[o:o + 4])[0] if 0 <= o <= len(img) - 4 else None
    c.W = W
    text = [x for x in c.secs if x[0] == '.text'][0]
    c.text = text
    c.TS, c.TE = text[1], text[1] + text[2]
    c.pdata = {}
    pds = [x for x in c.secs if x[0] == '.pdata']
    if pds:
        pd = pds[0]
        for a in range(pd[1], pd[1] + pd[2], 8):
            b = W(a); f = W(a + 4)
            if b and c.TS <= b < c.TE:
                c.pdata[b] = ((f >> 8) & 0x3FFFFF) * 4
    return c

def analyze(image_path, candidates_path, base=None, verbose=True):
    c = load_image(image_path, base)
    W, TS, TE, BASE, img = c.W, c.TS, c.TE, c.BASE, c.img
    if verbose:
        print('image base %08X size %X, .text %08X-%08X, pdata entries %d' % (BASE, len(img), TS, TE, len(c.pdata)))
    gaps = list(csv.DictReader(open(candidates_path)))
    ranges = sorted((int(g['gapStart'], 16), int(g['next'], 16)) for g in gaps)
    rstarts = [x[0] for x in ranges]
    def ingap(a):
        i = bisect.bisect_right(rstarts, a) - 1
        return i >= 0 and ranges[i][0] <= a < ranges[i][1]
    c.ingap = ingap
    # data refs: aligned BE words in non-exec sections pointing into a gap
    datarefs = collections.defaultdict(list)
    for name, va, vs, ch in c.secs:
        if ch & 0x20000000 or name in ('.reloc', '.pdata'):
            continue
        o = va - BASE; raw = img[o:o + vs]
        for k in range(0, len(raw) - 3, 4):
            w = struct.unpack_from('>I', raw, k)[0]
            if TS <= w < TE and ingap(w):
                datarefs[w].append(va + k)
    # code refs: lis/addi(ori) pairs, and direct b/bl targets in .text
    coderefs = collections.defaultdict(list); branchrefs = collections.defaultdict(list)
    o = TS - BASE; raw = img[o:o + c.text[2]]
    n = len(raw) // 4
    words = struct.unpack('>%dI' % n, raw[:n * 4])
    for i, w in enumerate(words):
        op = w >> 26; a = TS + 4 * i
        if op == 18:
            li = w & 0x03FFFFFC
            if li & 0x02000000:
                li -= 0x04000000
            t = (li if w & 2 else a + li) & 0xFFFFFFFF
            if ingap(t):
                branchrefs[t].append(a)
        elif op == 15 and ((w >> 16) & 31) == 0:
            rd = (w >> 21) & 31; hi = (w & 0xFFFF) << 16
            for j in range(i + 1, min(i + 10, n)):
                w2 = words[j]; op2 = w2 >> 26
                if op2 in (14, 24) and ((w2 >> 16) & 31) == rd:
                    lo = w2 & 0xFFFF
                    if op2 == 14 and lo & 0x8000:
                        lo -= 0x10000
                    t = (hi + lo) & 0xFFFFFFFF if op2 == 14 else hi | lo
                    if ingap(t):
                        coderefs[t].append(a)
                    break
                if ((w2 >> 21) & 31) == rd and op2 not in (36, 37, 38, 44, 45, 62, 31):
                    break
    c.datarefs, c.coderefs, c.branchrefs = datarefs, coderefs, branchrefs
    out = []
    for g in gaps:
        gs = int(g['gapStart'], 16); nx = int(g['next'], 16); pv = int(g['prev'], 16)
        ws = [W(a) for a in range(gs, nx, 4)]
        prevlast = W(gs - 4)
        cls = ''; starts = []; reason = []
        nz = [x for x in ws if x != 0]
        if not nz:
            cls = 'padding'; reason.append('all zero')
        elif all(x in (0, 0x60000000) or (x >> 26) == 3 or x == 0x7FE00008 for x in ws):
            cls = 'padding'; reason.append('zero/nop/trap filler')
        else:
            cands = []
            prev_ok = prevlast is not None and (is_term(prevlast) or prevlast == 0)
            k = 0
            while k < len(ws):
                while k < len(ws) and ws[k] in (0, 0x60000000):
                    k += 1
                if k >= len(ws):
                    break
                st = gs + 4 * k; seg = []; maxt = st
                while k < len(ws) and ws[k] != 0:
                    w = ws[k]; pc = gs + 4 * k; seg.append(w); k += 1
                    op = w >> 26
                    if op == 16:
                        bd = w & 0xFFFC
                        if bd & 0x8000:
                            bd -= 0x10000
                        if not w & 2:
                            maxt = max(maxt, pc + bd)
                    elif op == 18 and not w & 1:
                        li = w & 0x03FFFFFC
                        if li & 0x02000000:
                            li -= 0x04000000
                        tg = pc + li
                        if pc < tg < nx:
                            maxt = max(maxt, tg)
                    if is_term(w) and pc + 4 > maxt:
                        break
                cands.append((st, seg))
            ptrwords = sum(1 for x in nz if TS <= x < TE)
            if ptrwords >= max(2, len(nz) // 2):
                cls = 'data'; reason.append('jump table/pointers into .text (%d)' % ptrwords)
            else:
                cls = 'code'
                for st, seg in cands:
                    ev = []
                    if st in c.pdata: ev.append('pdata(len=%d)' % c.pdata[st])
                    if datarefs.get(st): ev.append('dataref x%d@%08X' % (len(datarefs[st]), datarefs[st][0]))
                    if coderefs.get(st): ev.append('lis/addi x%d@%08X' % (len(coderefs[st]), coderefs[st][0]))
                    if branchrefs.get(st): ev.append('branch x%d@%08X' % (len(branchrefs[st]), branchrefs[st][0]))
                    if seg and seg[0] in PROLOG: ev.append('prologue ' + PROLOG[seg[0]])
                    if seg and (seg[0] >> 16) == 0x9421: ev.append('prologue stwu r1')
                    allvalid = all(valid(x) for x in seg); endterm = bool(seg) and is_term(seg[-1])
                    after_term = (st == gs and prev_ok) or (st > gs and (W(st - 4) == 0 or is_term(W(st - 4))))
                    strong = [e for e in ev if not e.startswith('prologue')]
                    if strong and allvalid: conf = 'high'
                    elif ev and allvalid and endterm and after_term: conf = 'high'
                    elif allvalid and endterm and after_term and len(seg) >= 2: conf = 'medium'
                    else: conf = 'low'
                    if not after_term: ev.append('prev-not-terminator(continuation?)')
                    if not allvalid: ev.append('invalid-words')
                    if not endterm: ev.append('no-terminator')
                    starts.append((st, conf, len(seg), ';'.join(ev)))
        best = 'none'
        if starts:
            best = max((s[1] for s in starts), key=['low', 'medium', 'high'].index)
        out.append(dict(gapStart='%08X' % gs, gapBytes=nx - gs, prev='%08X' % pv, prevLastInsn='%08X' % (prevlast or 0),
                        next='%08X' % nx, cls=cls, confidence=best if cls == 'code' else '',
                        starts=' | '.join('%08X:%s:%dins:%s' % s for s in starts),
                        reason=';'.join(reason), firstWords=' '.join('%08X' % x for x in ws[:8])))
    c.out = out
    return c

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--image', required=True)
    ap.add_argument('--candidates', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--base', type=lambda s: int(s, 16), default=None, help='image base (hex); default: PE ImageBase')
    ap.add_argument('--watch', nargs='*', default=[], help='hex addresses to print verdicts for (e.g. crash addresses)')
    a = ap.parse_args()
    c = analyze(a.image, a.candidates, a.base)
    with open(a.out, 'w', newline='') as f:
        wr = csv.DictWriter(f, fieldnames=list(c.out[0].keys())); wr.writeheader(); wr.writerows(c.out)
    print(collections.Counter((o['cls'], o['confidence']) for o in c.out))
    allst = [s for o in c.out for s in o['starts'].split(' | ') if s]
    print('start candidates', collections.Counter(x.split(':')[1] for x in allst))
    for w in a.watch:
        w = w.upper().replace('0X', '')
        for o in c.out:
            if w in o['starts'] or o['gapStart'] == w:
                print(w, o['cls'], o['starts'][:300])
    print('wrote', a.out)

if __name__ == '__main__':
    main()
