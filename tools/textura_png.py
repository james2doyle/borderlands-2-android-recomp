#!/usr/bin/env python3
"""Decode raw Xenos-tiled guest-texture dumps to PNG (Borderlands 2 / ReXGlue).

Companion to tools/despejo_png.py. despejo_png.py decodes *resolve/EDRAM
destination* dumps (GPU-written, XG 32x32 macro/micro tiling per pixel, fmt 6
color / fmt 23 depth). This tool decodes *texture data as the game stores it*
in guest memory -- big-endian words, Xenos 2D texture tiling in blocks (a
4x4-pixel block per DXT unit, one pixel per block for uncompressed formats) --
i.e. the bytes a fetch instruction samples after the texture load shader.

Decode logic ported from Lazaer-YZY/ff13-lr-recomp tools/lr_gui_tex.py
(validated against real Xenos-tiled DXT1/3/5 game textures). The 32bpp offset
formula is additionally cross-checked in --selftest against the
GetTiledOffset2D-mirroring formula used by despejo_png.py. Known-block DXT
tests cover both endpoint orders and every selector (lesson mined from
FulGerNet/rePOP's device-graphics regression suite). Hashes and nonzero counts
are printed in the [PROBE] log format (FNV-1a-64, matching
ResolveProbeFnv1a64 in render_target_cache.cpp) so a host decode can be
compared directly with device probe lines.

Formats are xenos.h TextureFormat numbers, exactly as the [quadro] carga log
lines print them, e.g.:

    [quadro] carga 12F18000 322x182x1 formato 26
        -> python3 tools/textura_png.py dump.bin --fmt 26 --width 322 --height 182

Supported: 2 k_8, 3 k_1_5_5_5, 4 k_5_6_5, 5 k_6_5_5, 6 k_8_8_8_8,
7 k_2_10_10_10, 10 k_8_8, 14 k_8_8_8_8_A, 15 k_4_4_4_4, 18 DXT1, 19 DXT2_3
(DXT3), 20 DXT4_5 (DXT5), 25 k_16_16, 26 k_16_16_16_16, 31 k_16_16_FLOAT,
32 k_16_16_16_16_FLOAT, 49 k_DXN (BC5), 59 k_DXT5A (BC4).

Channel order: Xenos multi-component formats are stored as big-endian words;
this tool reads the first word byte as the first (alpha, for ARGB-style
formats) component, matching lr_gui_tex's validated behaviour. Resolve dumps
(GPU-written) use a different byte order -- decode those with
despejo_png.py. If a decoded game texture looks channel-swapped, retry with
--reverse (reverses the bytes of each pixel word).

Only the first mip level is decoded. A tiled extent is larger than the image
(pitch and height round up to 32 blocks); bytes beyond EOF are zero-filled
and reported. `--selftest` round-trips synthetic tiled images, checks the
known DXT blocks, the 8-in-16 word swap and the FNV vectors; run it before
trusting any output. Requires numpy and Pillow.
"""

import argparse
import os
import struct
import sys

try:
    import numpy as np
except ImportError:
    print("error: numpy is required (pip install numpy)", file=sys.stderr)
    sys.exit(2)

try:
    from PIL import Image
except ImportError:
    print("error: Pillow is required (pip install pillow)", file=sys.stderr)
    sys.exit(2)

FNV1A64_OFFSET = 0xCBF29CE484222325
FNV1A64_PRIME = 0x100000001B3

# fmt number -> (kind, bytes per element, element width in pixels)
FMT_INFO = {
    2: ("u8", 1, 1),
    3: ("1555", 2, 1),
    4: ("565", 2, 1),
    5: ("655", 2, 1),
    6: ("argb8888", 4, 1),
    7: ("a2r10g10b10", 4, 1),
    10: ("rg88", 2, 1),
    14: ("argb8888", 4, 1),  # xenos.h: likely same as k_8_8_8_8
    15: ("4444", 2, 1),
    18: ("dxt1", 8, 4),
    19: ("dxt3", 16, 4),
    20: ("dxt5", 16, 4),
    25: ("unorm16x2", 4, 1),
    26: ("unorm16x4", 8, 1),
    31: ("f16x2", 4, 1),
    32: ("f16x4", 8, 1),
    49: ("dxn", 16, 4),
    59: ("dxt5a", 8, 4),
}
DEPTH_FMTS = (22, 23)  # k_24_8 / k_24_8_FLOAT: use despejo_png.py instead


def fnv1a64(data):
    """FNV-1a-64 over raw bytes, bit-identical to ResolveProbeFnv1a64."""
    h = FNV1A64_OFFSET
    for b in data:
        h = ((h ^ b) * FNV1A64_PRIME) & 0xFFFFFFFFFFFFFFFF
    return h


def fnv1a64_np(arr):
    """Same hash over a numpy uint8 array (fast enough for tens of MB)."""
    h = FNV1A64_OFFSET
    for b in arr.tolist():
        h = ((h ^ b) * FNV1A64_PRIME) & 0xFFFFFFFFFFFFFFFF
    return h


def tiled_offsets(bw, bh, bpb):
    """Xenos XGAddress2DTiledOffset for every (x, y) block; result in blocks.

    Ported from ff13-lr-recomp tools/lr_gui_tex.py (validated on real
    Xenos-tiled DXT1/3/5 textures); the 32bpp case is cross-checked against
    despejo_png.py's per-pixel formula in --selftest.
    """
    aw = (bw + 31) & ~31
    log_bpp = (bpb >> 2) + ((bpb >> 1) >> (bpb >> 2))
    y, x = np.mgrid[0:bh, 0:bw].astype(np.int64)
    macro = ((x >> 5) + (y >> 5) * (aw >> 5)) << (log_bpp + 7)
    micro = ((x & 7) + ((y & 6) << 2)) << log_bpp
    off = macro + ((micro & ~15) << 1) + (micro & 15) + ((y & 8) << (3 + log_bpp)) + ((y & 1) << 4)
    off = (((off & ~511) << 3) + ((off & 448) << 2) + (off & 63) + ((y & 16) << 7)
           + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)) >> log_bpp
    return off


def _tiled_extent_bytes(bw, bh, bpb):
    """Full tiled guest extent: width and height aligned to 32 blocks.
    Matches the resolve extents in [quadro] log lines (e.g. 328x184 fmt 26
    -> 352x192x8 = 540672) and despejo_png.py's 1280x736x4 caveat."""
    aw = (bw + 31) & ~31
    ah = (bh + 31) & ~31
    return aw * ah * bpb


def untile(data, bw, bh, bpb, tiled=True):
    """(bh, bw, bpb) elements out of raw bytes (zero-padded if short)."""
    raw = np.frombuffer(data, dtype=np.uint8)
    if tiled:
        offs = tiled_offsets(bw, bh, bpb)
        need = (int(offs.max()) + 1) * bpb
        if len(raw) < need:
            raw = np.concatenate([raw, np.zeros(need - len(raw), np.uint8)])
        blocks = raw.reshape(-1, bpb)[offs.reshape(-1)]
    else:
        aw = (bw + 31) & ~31
        pitch = aw if len(raw) >= aw * bh * bpb else bw
        blocks = raw[: pitch * bh * bpb].reshape(bh, pitch, bpb)[:, :bw].reshape(-1, bpb)
    return blocks.reshape(bh, bw, bpb)


def tile_blocks(blocks, bw, bh, bpb):
    """Inverse of untile for --selftest round-trips."""
    offs = tiled_offsets(bw, bh, bpb)
    tiled = np.zeros((int(offs.max()) + 1) * bpb, np.uint8).reshape(-1, bpb)
    tiled[offs.reshape(-1)] = np.ascontiguousarray(blocks.reshape(-1, bpb))
    return tiled.reshape(-1)


def _swap_8in16(blocks):
    """Undo the big-endian 16-bit word storage of DXT blocks."""
    bh, bw, bpb = blocks.shape
    return blocks.reshape(bh, bw, bpb // 2, 2)[..., ::-1].reshape(bh, bw, bpb)


def rgb565(c):
    r = ((c >> 11) & 31).astype(np.uint32) * 255 // 31
    g = ((c >> 5) & 63).astype(np.uint32) * 255 // 63
    b = (c & 31).astype(np.uint32) * 255 // 31
    return np.stack([r, g, b], -1)


def dxt_color(blk, dxt1):
    """blk: (..., 8) little-endian color block -> (..., 16, 4) RGBA."""
    c0 = blk[..., 0].astype(np.uint16) | (blk[..., 1].astype(np.uint16) << 8)
    c1 = blk[..., 2].astype(np.uint16) | (blk[..., 3].astype(np.uint16) << 8)
    bits = (blk[..., 4].astype(np.uint32) | (blk[..., 5].astype(np.uint32) << 8)
            | (blk[..., 6].astype(np.uint32) << 16) | (blk[..., 7].astype(np.uint32) << 24))
    p0, p1 = rgb565(c0), rgb565(c1)
    four = np.broadcast_to((c0 > c1) | (not dxt1), c0.shape)[..., None]
    p2 = np.where(four, (2 * p0 + p1) // 3, (p0 + p1) // 2)
    p3 = np.where(four, (p0 + 2 * p1) // 3, 0)
    pal = np.stack([p0, p1, p2, p3], -2)  # (..., 4, 3)
    alpha = np.full(pal.shape[:-1] + (1,), 255, np.uint32)
    if dxt1:
        alpha[..., 3, 0] = np.where(four[..., 0], 255, 0)
    pal = np.concatenate([pal, alpha], -1)
    idx = (bits[..., None] >> (2 * np.arange(16))) & 3
    return np.take_along_axis(pal, idx[..., None].astype(np.int64).repeat(4, -1), -2)


def dxt5_alpha(blk):
    """blk: (..., 8) little-endian alpha block -> (..., 16) alpha."""
    a0 = blk[..., 0].astype(np.int32)
    a1 = blk[..., 1].astype(np.int32)
    bits = np.zeros(blk.shape[:-1], np.uint64)
    for i in range(6):
        bits |= blk[..., 2 + i].astype(np.uint64) << np.uint64(8 * i)
    idx = ((bits[..., None] >> (np.uint64(3) * np.arange(16, dtype=np.uint64))) & np.uint64(7)).astype(np.int64)
    pal = [a0, a1]
    for i in range(1, 7):
        pal.append(np.where(a0 > a1, ((7 - i) * a0 + i * a1) // 7, 0))
    six = [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)] + [np.zeros_like(a0), np.full_like(a0, 255)]
    for i in range(6):
        pal[2 + i] = np.where(a0 > a1, ((6 - i) * a0 + (1 + i) * a1) // 7, six[i])
    pal = np.stack(pal, -1)
    return np.take_along_axis(pal, idx, -1)


def _be16(px2):
    return (px2[..., 0].astype(np.uint32) << 8) | px2[..., 1]


def _be32(px4):
    return ((px4[..., 0].astype(np.uint32) << 24) | (px4[..., 1].astype(np.uint32) << 16)
            | (px4[..., 2].astype(np.uint32) << 8) | px4[..., 3])


def _expand5(v):
    return (v.astype(np.uint32) * 255 // 31).astype(np.uint8)


def _expand6(v):
    return (v.astype(np.uint32) * 255 // 63).astype(np.uint8)


def _expand10(v):
    return (v.astype(np.uint32) * 255 // 1023).astype(np.uint8)


def _expand16(v):
    return (v.astype(np.uint32) * 255 // 65535).astype(np.uint8)


def robust_normalise(values):
    """2nd..98th percentile normalisation to 0..255 (from despejo_png.py)."""
    v = values.ravel()
    if v.size == 0:
        return np.zeros_like(values, dtype=np.uint8)
    lo, hi = np.percentile(v, [2, 98])
    if hi <= lo:
        hi = lo + 1
    scaled = (values - lo) * 255.0 / (hi - lo)
    return np.clip(scaled, 0, 255).astype(np.uint8)


def decode_dxt(data, w, h, tiled, kind):
    bpb = 8 if kind in ("dxt1", "dxt5a") else 16
    bw, bh = (w + 3) // 4, (h + 3) // 4
    blocks = _swap_8in16(untile(data, bw, bh, bpb, tiled))
    if kind == "dxt1":
        px = dxt_color(blocks, True)
    elif kind == "dxt3":
        a = blocks[..., :8]
        nib = np.stack([a & 15, a >> 4], -1).reshape(bh, bw, 16).astype(np.uint32) * 17
        px = dxt_color(blocks[..., 8:], False)
        px[..., 3] = nib
    elif kind == "dxt5":
        px = dxt_color(blocks[..., 8:], False)
        px[..., 3] = dxt5_alpha(blocks[..., :8])
    elif kind == "dxn":
        r = dxt5_alpha(blocks[..., :8])
        g = dxt5_alpha(blocks[..., 8:])
        px = np.stack([r, g, np.zeros_like(r), np.full_like(r, 255)], -1)
    elif kind == "dxt5a":
        a = dxt5_alpha(blocks)
        px = np.stack([a, a, a, np.full_like(a, 255)], -1)
    else:
        raise ValueError(kind)
    img = px.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)
    return img[:h, :w].astype(np.uint8)


def decode(data, w, h, tiled, kind):
    """Return an (h, w, 4) RGBA uint8 image, or raise for unsupported kinds."""
    if kind in ("dxt1", "dxt3", "dxt5", "dxn", "dxt5a"):
        return decode_dxt(data, w, h, tiled, kind)
    if kind == "u8":
        px = untile(data, w, h, 1, tiled)
        g = px[..., 0]
        return np.stack([g, g, g, np.full_like(g, 255)], -1)
    if kind in ("1555", "565", "655", "4444", "rg88"):
        px = untile(data, w, h, 2, tiled)
        if kind == "rg88":
            r, g = px[..., 0], px[..., 1]
            return np.stack([r, g, np.zeros_like(r), np.full_like(r, 255)], -1)
        v = _be16(px)
        if kind == "565":
            rgb = np.stack([_expand5(v >> 11), _expand6((v >> 5) & 63), _expand5(v & 31)], -1)
            a = np.full_like(rgb[..., 0], 255)
        elif kind == "1555":
            rgb = np.stack([_expand5((v >> 10) & 31), _expand5((v >> 5) & 31), _expand5(v & 31)], -1)
            a = (((v >> 15) & 1) * 255).astype(np.uint8)
        elif kind == "655":
            rgb = np.stack([((v >> 10) & 63).astype(np.uint32) * 255 // 63, _expand5((v >> 5) & 31), _expand5(v & 31)], -1).astype(np.uint8)
            a = np.full_like(rgb[..., 0], 255)
        else:  # 4444 (A4R4G4B4, MSB first)
            e = lambda x: ((x & 15) * 17).astype(np.uint8)  # noqa: E731
            rgb = np.stack([e((v >> 8) & 15), e((v >> 4) & 15), e(v & 15)], -1)
            a = e(v >> 12)
        return np.concatenate([rgb, a[..., None]], -1)
    if kind in ("argb8888", "a2r10g10b10"):
        px = untile(data, w, h, 4, tiled)
        # Big-endian words: first stored byte is the first (MSB) component.
        if kind == "argb8888":
            return np.stack([px[..., 1], px[..., 2], px[..., 3], px[..., 0]], -1)
        v = _be32(px)
        rgb = np.stack([
            _expand10((v >> 20) & 0x3FF),
            _expand10((v >> 10) & 0x3FF),
            _expand10(v & 0x3FF),
        ], -1)
        a = (((v >> 30) & 3) * 85).astype(np.uint8)
        return np.concatenate([rgb, a[..., None]], -1)
    if kind in ("unorm16x2", "unorm16x4", "f16x2", "f16x4"):
        bpb = 8 if kind in ("unorm16x4", "f16x4") else 4
        px = untile(data, w, h, bpb, tiled)
        comps = [px[..., 2 * i].astype(np.uint32) << 8 | px[..., 2 * i + 1] for i in range(bpb // 2)]
        if kind == "unorm16x2":
            rg = np.stack([_expand16(comps[0]), _expand16(comps[1])], -1)
            return np.concatenate([rg, np.zeros_like(rg[..., :1]), np.full_like(rg[..., :1], 255)], -1)
        if kind == "unorm16x4":
            return np.stack([_expand16(c) for c in comps], -1)
        halves = [np.asarray(c, dtype=np.uint16).view(np.float16).astype(np.float32) for c in comps]
        if kind == "f16x2":
            rg = np.stack([robust_normalise(halves[0]), robust_normalise(halves[1])], -1)
            return np.concatenate([rg, np.zeros_like(rg[..., :1]), np.full_like(rg[..., :1], 255)], -1)
        return np.stack([robust_normalise(h) for h in halves], -1)
    raise ValueError(kind)


def element_geometry(fmt, w, h):
    kind, bpb, epw = FMT_INFO[fmt]
    if epw == 4:  # DXT: elements are blocks
        return kind, bpb, (w + 3) // 4, (h + 3) // 4
    return kind, bpb, w, h


def process(inp, fmt, width, height, offset, linear, reverse, out):
    with open(inp, "rb") as f:
        data = f.read()
    if fmt not in FMT_INFO:
        if fmt in DEPTH_FMTS:
            print(f"error: fmt {fmt} is a depth resolve format; use tools/despejo_png.py "
                  f"for resolve/EDRAM dumps", file=sys.stderr)
            return 1
        print(f"error: unsupported fmt {fmt}; supported: "
              f"{', '.join(str(k) for k in sorted(FMT_INFO))}", file=sys.stderr)
        return 1
    if offset:
        data = data[offset:]
    kind, bpb, ew, eh = element_geometry(fmt, width, height)
    need = _tiled_extent_bytes(ew, eh, bpb) if not linear else max(ew, 1) * max(eh, 1) * bpb
    window = np.frombuffer(data, dtype=np.uint8)
    pad = 0
    if len(window) < need:
        pad = need - len(window)
        window = np.concatenate([window, np.zeros(pad, np.uint8)])
    fnv = fnv1a64_np(window[:need])
    words = window[: (need // 4) * 4].view("<u4") if need >= 4 else np.zeros(0, "<u4")
    print(f"{os.path.basename(inp)}: fmt {fmt} ({kind}) {width}x{height} "
          f"{'linear' if linear else 'tiled'} offset={offset} "
          f"extent={need} file={len(data) + offset}"
          + (f" (+{pad} zero-filled)" if pad else ""))
    print(f"  hash={fnv:016X} nzbyte={int(np.count_nonzero(window[:need]))} "
          f"nzu32={int(np.count_nonzero(words))}")
    img = decode(data, width, height, not linear, kind)
    if reverse:
        img = img[:, :, ::-1].copy()
        print("  (--reverse applied: pixel bytes reversed)")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    Image.fromarray(img, "RGBA").save(out)
    print(f"  wrote {out}")
    return 0


def _despejo_tiled_offset_2d(x, y, pitch, log2_bpp):
    """tools/despejo_png.py's formula (mirrors SDK util.cpp GetTiledOffset2D),
    inlined for the --selftest cross-check (kept independent on purpose)."""
    pitch = (pitch + 31) & ~31
    macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (log2_bpp + 7)
    micro = ((x & 7) + ((y & 0xE) << 2)) << log2_bpp
    off = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4)
    return (
        ((off & ~0x1FF) << 3)
        + ((y & 16) << 7)
        + ((off & 0x1C0) << 2)
        + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)
        + (off & 0x3F)
    )


def _le_dxt1_color_block(c0, c1, selectors):
    b = bytearray(8)
    b[0:2] = struct.pack("<H", c0)
    b[2:4] = struct.pack("<H", c1)
    bits = 0
    for i in range(16):
        bits |= int(selectors[i // 4][i % 4]) << (2 * i)
    b[4:8] = struct.pack("<I", bits)
    return bytes(b)


def _store_be_words(le_block):
    """Big-endian 16-bit word storage, as the game writes DXT data."""
    out = bytearray(len(le_block))
    for i in range(0, len(le_block), 2):
        out[i] = le_block[i + 1]
        out[i + 1] = le_block[i]
    return bytes(out)


def selftest():
    # 1. FNV-1a-64 vectors (canonical).
    assert fnv1a64(b"") == FNV1A64_OFFSET, "selftest FAILED: fnv empty"
    assert fnv1a64(b"a") == 0xAF63DC4C8601EC8C, "selftest FAILED: fnv 'a'"
    assert fnv1a64(b"foobar") == 0x85944171F73967E8, "selftest FAILED: fnv 'foobar'"

    # 2. Tiling round-trip over element sizes incl. non-aligned extents.
    rng = np.random.default_rng(20261117)
    for bw, bh, bpb in [(9, 7, 4), (3, 2, 8), (3, 2, 16), (130, 50, 2), (130, 50, 1), (33, 3, 8)]:
        blocks = rng.integers(0, 256, (bh, bw, bpb), dtype=np.uint8)
        rt = untile(tile_blocks(blocks, bw, bh, bpb), bw, bh, bpb, True)
        assert np.array_equal(rt, blocks), f"selftest FAILED: round-trip {bw}x{bh}x{bpb}"

    # 3. Cross-check the 32bpp block offsets against despejo_png's formula.
    w, h = 130, 50
    ours = tiled_offsets(w, h, 4)
    theirs = np.zeros((h, w), np.int64)
    for yy in range(h):
        for xx in range(w):
            theirs[yy, xx] = _despejo_tiled_offset_2d(xx, yy, w, 2) // 4
    assert np.array_equal(ours, theirs), "selftest FAILED: 32bpp offset formulas disagree"

    # 4. Known DXT blocks: both endpoint orders, every selector.
    # DXT1 four-colour: c0=red > c1=green.
    p0, p1 = (255, 0, 0), (0, 255, 0)
    p2 = tuple((2 * p0[i] + p1[i]) // 3 for i in range(3))
    p3 = tuple((p0[i] + 2 * p1[i]) // 3 for i in range(3))
    sel = [[0, 1, 2, 3], [3, 2, 1, 0], [1, 1, 2, 2], [0, 3, 0, 3]]
    blk = _store_be_words(_le_dxt1_color_block(0xF800, 0x07E0, sel))
    img = decode(blk, 4, 4, False, "dxt1")
    for r in range(4):
        for c in range(4):
            s = sel[r][c]
            exp = [p0, p1, p2, p3][s] + (255,)
            assert tuple(img[r, c]) == tuple(exp), f"selftest FAILED: dxt1 4c sel {s}"
    # DXT1 three-colour: c0=green <= c1=red, selector 3 is transparent black.
    p0, p1 = (0, 255, 0), (255, 0, 0)
    p2 = tuple((p0[i] + p1[i]) // 2 for i in range(3))
    blk = _store_be_words(_le_dxt1_color_block(0x07E0, 0xF800, sel))
    img = decode(blk, 4, 4, False, "dxt1")
    for r in range(4):
        for c in range(4):
            s = sel[r][c]
            exp = ([p0, p1, p2, (0, 0, 0)][s]) + (0 if s == 3 else 255,)
            assert tuple(img[r, c]) == tuple(exp), f"selftest FAILED: dxt1 3c sel {s}"
    # DXT3: explicit nibble alphas (standard byte order: byte i holds
    # pixels 2i low / 2i+1 high), opaque four-colour RGB.
    a_nib = [[(r * 4 + c) % 16 for c in range(4)] for r in range(4)]
    flat = [a_nib[r][c] for r in range(4) for c in range(4)]
    a_blk = bytearray(flat[2 * i] | (flat[2 * i + 1] << 4) for i in range(8))
    blk = _store_be_words(bytes(a_blk) + _le_dxt1_color_block(0xF800, 0x07E0, [[0] * 4] * 4))
    img = decode(blk, 4, 4, False, "dxt3")
    for r in range(4):
        for c in range(4):
            assert img[r, c, 3] == a_nib[r][c] * 17, "selftest FAILED: dxt3 alpha"
            assert tuple(img[r, c, :3]) == (255, 0, 0), "selftest FAILED: dxt3 color"

    def _dxt5_block(a0, a1, sels):
        b = bytearray(8)
        b[0] = a0
        b[1] = a1
        bits = 0
        for i in range(16):
            bits |= int(sels[i // 4][i % 4]) << (3 * i)
        for i in range(6):
            b[2 + i] = (bits >> (8 * i)) & 0xFF
        return bytes(b)

    for a0, a1 in ((200, 100), (100, 200)):
        if a0 > a1:
            pal = [a0, a1] + [((6 - i) * a0 + (1 + i) * a1) // 7 for i in range(6)]
        else:
            pal = [a0, a1] + [((4 - i) * a0 + (1 + i) * a1) // 5 for i in range(4)] + [0, 255]
        sels = [[(r * 2 + c) % 8 for c in range(4)] for r in range(4)]
        blk = _store_be_words(_dxt5_block(a0, a1, sels) + _le_dxt1_color_block(0xF800, 0x07E0, [[0] * 4] * 4))
        img = decode(blk, 4, 4, False, "dxt5")
        for r in range(4):
            for c in range(4):
                assert img[r, c, 3] == pal[sels[r][c]], f"selftest FAILED: dxt5 a0={a0} a1={a1}"
                assert tuple(img[r, c, :3]) == (255, 0, 0), "selftest FAILED: dxt5 color"
        img4 = decode(blk, 4, 4, False, "dxt5a")
        for r in range(4):
            for c in range(4):
                assert img4[r, c, 0] == pal[sels[r][c]], "selftest FAILED: dxt5a"

    # 5. End-to-end tiled DXT1 through decode(): constant-colour image.
    bw, bh = 2, 2
    lin = b"".join(_store_be_words(_le_dxt1_color_block(0xF800, 0x07E0, [[0] * 4] * 4)) for _ in range(bw * bh))
    blocks = np.frombuffer(lin, np.uint8).reshape(bh, bw, 8)
    tiled_data = tile_blocks(blocks, bw, bh, 8).tobytes()
    img = decode(tiled_data, 8, 8, True, "dxt1")
    assert (img == (255, 0, 0, 255)).all(), "selftest FAILED: tiled dxt1 end-to-end"

    # 6. 16bpp expansion vectors.
    px = np.array([[0xF8, 0x00]], np.uint8).reshape(1, 1, 2)  # big-endian 0xF800
    assert tuple(decode(px.tobytes(), 1, 1, False, "565")[0, 0]) == (255, 0, 0, 255), "selftest FAILED: 565"
    px = np.array([[0x80, 0x00]], np.uint8).reshape(1, 1, 2)
    assert tuple(decode(px.tobytes(), 1, 1, False, "1555")[0, 0]) == (0, 0, 0, 255), "selftest FAILED: 1555 alpha"
    px = np.array([[0xF0, 0x00]], np.uint8).reshape(1, 1, 2)
    img = decode(px.tobytes(), 1, 1, False, "4444")
    assert img[0, 0, 3] == 255 and tuple(img[0, 0, :3]) == (0, 0, 0), "selftest FAILED: 4444"

    print("selftest OK (fnv, tiling round-trip + despejo cross-check, "
          "dxt1/3/5 both orders + all selectors, dxt5a, tiled end-to-end, 16bpp)")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("input", nargs="?", default=None,
                    help="raw dump .bin (guest bytes as the game stores them)")
    ap.add_argument("--fmt", type=int, default=None,
                    help="xenos.h TextureFormat number (as in [quadro] carga lines)")
    ap.add_argument("--width", type=int, default=1280)
    ap.add_argument("--height", type=int, default=720)
    ap.add_argument("--offset", type=int, default=0,
                    help="byte offset into the dump (guest texture base - region base)")
    ap.add_argument("--linear", action="store_true", help="input is linear, not tiled")
    ap.add_argument("--reverse", action="store_true",
                    help="reverse the bytes of each pixel word (channel-swap escape hatch)")
    ap.add_argument("--out", default=None, help="output PNG path")
    ap.add_argument("--selftest", action="store_true", help="run tests and exit")
    args = ap.parse_args(argv)

    if args.selftest:
        selftest()
        return 0

    if not args.input or args.fmt is None:
        ap.error("decoding requires INPUT.bin and --fmt N (run --selftest first)")
    out = args.out
    if out is None:
        stem = os.path.splitext(os.path.basename(args.input))[0]
        out = f"{stem}_fmt{args.fmt}_{args.width}x{args.height}.png"
    return process(args.input, args.fmt, args.width, args.height,
                   args.offset, args.linear, args.reverse, out)


if __name__ == "__main__":
    raise SystemExit(main())
