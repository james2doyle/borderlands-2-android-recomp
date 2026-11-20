#!/usr/bin/env python3
"""Decode raw tiled big-endian Xbox 360 guest-memory dumps to PNG.

A dump is produced on the *device* (no host/device changes needed here) by the
Vulkan frame-trace dumper in
  tools/rexglue-sdk-android/src/graphics/vulkan/command_processor.cpp
with the cvar set, e.g.:

    gpu_traco_despejo_extra="139EE000:3686400,12F18000:3686400"

(together with GPU readback_resolve so the resolve has landed in guest memory).
It writes, next to the executable on the device, one raw file per entry:

    traco_despejo/extra_<ADDR>_<BYTES>.bin

The bytes are the *tiled* guest-memory image of the resolve destination, i.e.
XG 32x32 macro-tile / micro-tile swizzle, big-endian, 4 bytes per pixel.
This script undoes the tiling (no extra byte-swap needed -- see "channel
order" below) and writes PNGs:

    extra_139EE000_3686400.bin  (fmt23 = k_24_8_FLOAT, depth)
        -> extra_139EE000_3686400_depth.png      (linear-normalised grayscale)
        -> extra_139EE000_3686400_depth_log.png  (log-normalised grayscale)
    extra_12F18000_3686400.bin  (fmt6 = k_8_8_8_8, color)
        -> extra_12F18000_3686400_color.png      (RGBA)

Usage (batch, default): any directory holding the .bin dumps
    python3 tools/despejo_png.py [DIR] [--width 1280] [--height 720]
        [--pitch 1280] [--linear] [--reverse] [--outdir DIR]

Usage (single file, explicit format):
    python3 tools/despejo_png.py INPUT.bin --fmt {6,23} --out OUT.png
        [--w W] [--h H] [--raw-linear-control]   # --raw-linear-control == --linear

DIR defaults to the current directory (then ./traco_despejo if the files are
not found there). Pull the .bin files off the device first, e.g. with adb.
Requires Pillow; numpy is used for speed when available, with a pure-Python
fallback (slower). `--selftest` round-trips a synthetic tiled image.

Tiling formula below is the XG 2D tiled offset from the SDK itself
(tools/rexglue-sdk-android/src/graphics/pipeline/texture/util.cpp
`GetTiledOffset2D`, cross-checked against `texture/conversion.cpp`
`TiledOffset2DRow`/`TiledOffset2DColumn`: they agree on all 1280x720 pixels).
Note this is NOT "row-major inside 32x32 tiles": the micro-tile XOR/interleave
is essential (row-major-in-tile misplaces 93.8% of pixels). Both dumps are
1280*720*4 = 3686400 bytes, so pitch defaults to the width (1280 blocks)
and log2_bytes_per_block is 2 (both formats are 32 bpp, 1x1).

Caveat (important): a *tiled* 1280x720 image occupies 1280*736*4 = 3768320
bytes (720 rounds up to 23 tile rows of 32), so a 3686400-byte dump is
81920 bytes short. 10240 of the 921600 visible pixels (1.11%, all in the last
16 rows) map past end-of-file; they are filled magenta/black and the decoder
warns. Re-dump with size 3768320 for a complete frame.

Channel order: the SDK maps fmt6 to VK_FORMAT_R8G8B8A8_UNORM with a pure
32-bit endian swap (texture_cache.cpp), which means file bytes are already
[R,G,B,A] per pixel after untiling -- no miscellaneous "v>>16, v>>8, v"
reordering. If the image looks channel-swapped, retry with `--reverse`
(reverses the 4 bytes, treating them as [A,B,G,R]).

Depth: fmt23 (k_24_8_FLOAT) stores D24S8: bits 31:8 = depth (24 bit),
bits 7:0 = stencil. The grayscale PNG is the 24-bit depth from the HIGH
bits (not the low 24 -- those are stencil + low depth bits), robustly
normalised (2nd..98th percentile) to 0..255; `_log` uses log1p so the
float-encoded near field stays readable.
"""

import argparse
import math
import os
import struct
import sys

try:
    from PIL import Image
except ImportError:
    print("error: Pillow is required (pip install pillow)", file=sys.stderr)
    sys.exit(2)

try:
    import numpy as np
except ImportError:
    np = None

DEFAULT_WIDTH = 1280
DEFAULT_HEIGHT = 720
BITS = 4  # bytes per pixel (both fmt6 and fmt23 are 32 bpp)


def tiled_offset_2d(x, y, pitch, log2_bpp):
    """XG 2D tiled byte offset, mirroring util.cpp GetTiledOffset2D."""
    pitch = (pitch + 31) & ~31
    macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (log2_bpp + 7)
    micro = ((x & 7) + ((y & 0xE) << 2)) << log2_bpp
    offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4)
    return (
        ((offset & ~0x1FF) << 3)
        + ((y & 16) << 7)
        + ((offset & 0x1C0) << 2)
        + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)
        + (offset & 0x3F)
    )


class Decoder:
    def __init__(self, data, width, height, pitch, linear=False):
        self.data = data
        self.width = width
        self.height = height
        self.pitch = pitch
        self.linear = linear
        self.nbytes = len(data)
        self.missing = 0

    def _offset(self, x, y):
        if self.linear:
            return (y * self.width + x) * 4
        return tiled_offset_2d(x, y, self.pitch, 2)

    def pixel_index(self, x, y):
        """Block index into the flat file of 4-byte pixels, or -1 if OOB."""
        off = self._offset(x, y)
        if off + 4 > self.nbytes:
            return -1
        return off // 4

    def read_pixels(self):
        """Return list-of-rows of (b0,b1,b2,b3) file bytes per pixel."""
        npx = self.nbytes // 4
        rows = []
        for y in range(self.height):
            row = []
            for x in range(self.width):
                idx = self.pixel_index(x, y)
                if idx < 0 or idx >= npx:
                    self.missing += 1
                    row.append((255, 0, 255, 255))
                else:
                    row.append(tuple(self.data[idx * 4 : idx * 4 + 4]))
            rows.append(row)
        return rows


def read_pixels_numpy(dec: Decoder):
    """Vectorised variant; returns (pixels (H,W,4) uint8, valid (H,W) bool)."""
    w, h = dec.width, dec.height
    xs = np.tile(np.arange(w, dtype=np.int64), (h, 1))
    ys = np.tile(np.arange(h, dtype=np.int64)[:, None], (1, w))
    if dec.linear:
        off = (ys * w + xs) * 4
    else:
        pitch = (dec.pitch + 31) & ~31
        macro = ((xs >> 5) + (ys >> 5) * (pitch >> 5)) << 9
        micro = ((xs & 7) + ((ys & 0xE) << 2)) << 2
        off = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((ys & 1) << 4)
        off = (
            ((off & ~0x1FF) << 3)
            + ((ys & 16) << 7)
            + ((off & 0x1C0) << 2)
            + (((((ys & 8) >> 2) + (xs >> 3)) & 3) << 6)
            + (off & 0x3F)
        )
    block = off // 4
    valid = off + 4 <= dec.nbytes
    dec.missing = int(np.count_nonzero(~valid))
    flat = np.frombuffer(dec.data, dtype=np.uint8)
    flat = flat[: (len(flat) // 4) * 4].reshape(-1, 4)
    out = np.full((h, w, 4), (255, 0, 255, 255), dtype=np.uint8)
    # Clip indices so OOB blocks (truncated tail) don't index out of range.
    safe = np.clip(block, 0, max(len(flat) - 1, 0))
    out[valid] = flat[safe[valid]]
    return out, valid


def decode_color(data, width, height, pitch, linear, reverse):
    dec = Decoder(data, width, height, pitch, linear)
    if np is not None:
        rgba, _ = read_pixels_numpy(dec)
    else:
        rows = dec.read_pixels()
        arr = bytearray(width * height * 4)
        for y, row in enumerate(rows):
            for x, b in enumerate(row):
                arr[(y * width + x) * 4 : (y * width + x) * 4 + 4] = bytes(b)
        rgba = bytearray(arr)  # save_rgba handles via Image.frombytes
    if reverse and np is not None:
        rgba = rgba[:, :, ::-1].copy()
    return rgba, dec.missing


def robust_normalise(values, valid_mask):
    """Map float values to 0..255 using the 2nd..98th percentile of valid data."""
    if np is not None:
        v = values[valid_mask] if valid_mask is not None else values.ravel()
        if v.size == 0:
            return np.zeros_like(values, dtype=np.uint8)
        lo, hi = np.percentile(v, [2, 98])
        if hi <= lo:
            hi = lo + 1
        scaled = (values - lo) * 255.0 / (hi - lo)
        return np.clip(scaled, 0, 255).astype(np.uint8)
    vals = sorted(values)
    lo = vals[int(0.02 * len(vals))]
    hi = vals[min(len(vals) - 1, int(0.98 * len(vals)))]
    if hi <= lo:
        hi = lo + 1
    return [max(0, min(255, int((v - lo) * 255.0 / (hi - lo)))) for v in values]


def decode_depth(data, width, height, pitch, linear):
    """Return (linear_gray, log_gray, stats, missing)."""
    dec = Decoder(data, width, height, pitch, linear)
    if np is not None:
        rgba, valid = read_pixels_numpy(dec)
        # Big-endian word: depth = high 24 bits (bytes 0..2 as >u24).
        depth = (
            rgba[:, :, 0].astype(np.uint32) << 16
            | rgba[:, :, 1].astype(np.uint32) << 8
            | rgba[:, :, 2].astype(np.uint32)
        )
        d = depth.astype(np.float64)
        stats = {
            "min": int(depth[valid].min()) if valid.any() else 0,
            "max": int(depth[valid].max()) if valid.any() else 0,
            "mean": float(depth[valid].mean()) if valid.any() else 0.0,
        }
        lin = robust_normalise(d, valid)
        log = robust_normalise(np.log1p(d), valid)
        return lin, log, stats, dec.missing
    rows = dec.read_pixels()
    vals = [(b[0] << 16) | (b[1] << 8) | b[2] for row in rows for b in row]
    stats = {
        "min": min(vals),
        "max": max(vals),
        "mean": sum(vals) / len(vals),
    }
    lin = robust_normalise(vals, None)
    log = robust_normalise([math.log1p(v) for v in vals], None)
    return lin, log, stats, dec.missing


def save_gray(arr, path, width, height):
    if np is not None and isinstance(arr, np.ndarray):
        Image.fromarray(arr, "L").save(path)
    else:
        Image.frombytes("L", (width, height), bytes(arr)).save(path)


def save_rgba(arr, path, width, height):
    if np is not None and isinstance(arr, np.ndarray):
        Image.fromarray(arr, "RGBA").save(path)
    else:
        Image.frombytes("RGBA", (width, height), bytes(arr)).save(path)


KNOWN = {
    "extra_139EE000_3686400.bin": "depth",  # fmt23 k_24_8_FLOAT
    "extra_12F18000_3686400.bin": "color",  # fmt6  k_8_8_8_8
}


def kind_of(name):
    if name in KNOWN:
        return KNOWN[name]
    low = name.lower()
    if "139ee000" in low or "depth" in low:
        return "depth"
    return "color"


def process(path, width, height, pitch, linear, reverse, outdir):
    with open(path, "rb") as f:
        data = f.read()
    stem = os.path.splitext(os.path.basename(path))[0]
    kind = kind_of(os.path.basename(path))
    os.makedirs(outdir, exist_ok=True)
    if kind == "color":
        rgba, missing = decode_color(data, width, height, pitch, linear, reverse)
        out = os.path.join(outdir, stem + "_color.png")
        save_rgba(rgba, out, width, height)
        print(
            f"  color: {width}x{height} -> {out} "
            f"({missing} missing pixels filled magenta)"
        )
        _warn_truncated(missing, width, height, len(data))
    else:
        lin, log, stats, missing = decode_depth(data, width, height, pitch, linear)
        out_lin = os.path.join(outdir, stem + "_depth.png")
        out_log = os.path.join(outdir, stem + "_depth_log.png")
        save_gray(lin, out_lin, width, height)
        save_gray(log, out_log, width, height)
        print(
            f"  depth: {width}x{height} -> {out_lin}, {out_log} "
            f"(missing={missing}, d24 min={stats['min']:#08x} "
            f"max={stats['max']:#08x} mean={stats['mean']:.0f})"
        )
        _warn_truncated(missing, width, height, len(data))
    return outdir


def _warn_truncated(missing, width, height, filesize):
    if missing:
        extent = width * math.ceil(height / 32) * 32 * 4
        print(
            f"  warning: dump is smaller than the tiled extent "
            f"({width}*{math.ceil(height/32)*32}*4={extent} bytes "
            f"vs file {filesize}); re-dump with {extent} "
            f"bytes for {width}x{height} for a full frame."
        )


def process_single(inp, fmt, out, width, height, pitch, linear):
    with open(inp, "rb") as f:
        data = f.read()
    kind = "depth" if fmt == 23 else "color"
    parent = os.path.dirname(os.path.abspath(out))
    os.makedirs(parent, exist_ok=True)
    if linear:
        dec = Decoder(data, width, height, pitch, linear=True)
        if np is not None:
            rgba, _ = read_pixels_numpy(dec)
        else:
            rows = dec.read_pixels()
            arr = bytearray(width * height * 4)
            for y, row in enumerate(rows):
                for x, b in enumerate(row):
                    arr[(y * width + x) * 4 : (y * width + x) * 4 + 4] = bytes(b)
            rgba = bytearray(arr)
        save_rgba(rgba, out, width, height)
    elif kind == "color":
        rgba, missing = decode_color(data, width, height, pitch, False, False)
        save_rgba(rgba, out, width, height)
        _warn_truncated(missing, width, height, len(data))
    else:
        lin, log, stats, missing = decode_depth(data, width, height, pitch, False)
        base, ext = os.path.splitext(out)
        save_gray(lin, out, width, height)
        log_out = base + "_log.png"
        save_gray(log, log_out, width, height)
        print(
            f"  depth {width}x{height} -> {out}, {log_out} "
            f"(missing={missing}, d24 min={stats['min']:#08x} "
            f"max={stats['max']:#08x} mean={stats['mean']:.0f})"
        )
        _warn_truncated(missing, width, height, len(data))
        out = out
    print(f"wrote {out}")
    return 0


def selftest(width=64, height=64):
    """Round-trip a synthetic tiled image; exits non-zero on mismatch."""
    pitch = width
    npx = width * height
    # Synthetic linear RGBA gradient.
    linear_px = bytearray(npx * 4)
    for y in range(height):
        for x in range(width):
            i = (y * width + x) * 4
            linear_px[i : i + 4] = bytes(
                (x * 255 // max(width - 1, 1), y * 255 // max(height - 1, 1), 128, 255)
            )
    # Tile-encode into a full-extent buffer.
    extent = width * (((height + 31) // 32) * 32) * 4
    tiled = bytearray(extent)
    for y in range(height):
        for x in range(width):
            off = tiled_offset_2d(x, y, pitch, 2)
            src = (y * width + x) * 4
            tiled[off : off + 4] = linear_px[src : src + 4]
    rgba, missing = decode_color(bytes(tiled), width, height, pitch, False, False)
    if np is not None:
        got = rgba.reshape(-1).tobytes()
        assert missing == 0 and got == bytes(linear_px), "selftest FAILED: tiled round-trip mismatch"
    else:
        assert missing == 0 and bytes(rgba) == bytes(linear_px), "selftest FAILED: tiled round-trip mismatch"
    # Depth path: depth 0..(1<<24)-1 gradient must survive at reduced size.
    depth_words = bytearray(npx * 4)
    for i in range(npx):
        d = (i * 0xFFF) & 0xFFFFFF
        depth_words[i * 4 : i * 4 + 4] = struct.pack(">I", (d << 8) | 0x7F)
    tiled_depth = bytearray(extent)
    for y in range(height):
        for x in range(width):
            off = tiled_offset_2d(x, y, pitch, 2)
            src = (y * width + x) * 4
            tiled_depth[off : off + 4] = depth_words[src : src + 4]
    lin, log, stats, miss = decode_depth(bytes(tiled_depth), width, height, pitch, False)
    assert miss == 0 and stats["max"] == (npx - 1) * 0xFFF, "depth selftest FAILED"
    print(f"selftest OK ({width}x{height} tiled, both formats)")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("inpdir", nargs="?", default=None, help="directory with .bin dumps, or a single .bin with --fmt/--out")
    ap.add_argument("--width", type=int, default=DEFAULT_WIDTH)
    ap.add_argument("--height", type=int, default=DEFAULT_HEIGHT)
    ap.add_argument("--pitch", type=int, default=None, help="tiled pitch in pixels (default: width)")
    ap.add_argument("--linear", action="store_true", help="treat input as linear, not tiled")
    ap.add_argument("--reverse", action="store_true", help="reverse byte order (BGRA instead of RGBA)")
    ap.add_argument("--outdir", default=None, help="PNG output dir (default: input dir)")
    ap.add_argument("--selftest", action="store_true", help="run synthetic round-trip test and exit")
    # Single-file compat flags: --fmt {6,23} --out OUT.png [--w/--h/--raw-linear-control]
    ap.add_argument("--fmt", type=int, default=None, choices=[6, 23], help="single-file mode: texture format 6 (color) or 23 (depth)")
    ap.add_argument("--out", default=None, help="single-file mode: output PNG path")
    ap.add_argument("--w", type=int, default=None, help="single-file mode: width (alias of --width)")
    ap.add_argument("--h", type=int, default=None, help="single-file mode: height (alias of --height)")
    ap.add_argument("--raw-linear-control", action="store_true", help="alias of --linear (linear control image)")
    args = ap.parse_args(argv)

    if args.selftest:
        selftest()
        return 0

    width = args.w if args.w is not None else args.width
    height = args.h if args.h is not None else args.height
    pitch = args.pitch if args.pitch is not None else width
    linear = args.linear or args.raw_linear_control

    # Single-file mode.
    if args.fmt is not None or args.out is not None:
        if args.inpdir is None or args.fmt is None or args.out is None:
            ap.error("single-file mode requires INPUT.bin, --fmt {6,23} and --out OUT.png")
        if not os.path.isfile(args.inpdir):
            print(f"error: no file {args.inpdir!r}", file=sys.stderr)
            return 1
        return process_single(
            args.inpdir, args.fmt, args.out, width, height, pitch, linear
        )

    directory = args.inpdir or "."
    if not os.path.isdir(directory):
        print(
            f"error: no directory {directory!r}. Pull the dumps from the device "
            "(traco_despejo/ next to the executable) into a folder, or pass that folder as argument.\n"
            "Expected e.g. extra_139EE000_3686400.bin (fmt23 depth) and "
            "extra_12F18000_3686400.bin (fmt6 color), 3686400 bytes each.",
            file=sys.stderr,
        )
        return 1
    files = [os.path.join(directory, f) for f in sorted(os.listdir(directory)) if f.endswith(".bin")]
    if not files and directory != "traco_despejo" and os.path.isdir("traco_despejo"):
        directory = "traco_despejo"
        files = [os.path.join(directory, f) for f in sorted(os.listdir(directory)) if f.endswith(".bin")]
    if not files:
        print(
            f"error: no .bin dumps in {directory!r}. Pull them from the device "
            "(traco_despejo/ next to the executable) into this folder, or pass the folder as argument.\n"
            "Expected e.g. extra_139EE000_3686400.bin (fmt23 depth) and "
            "extra_12F18000_3686400.bin (fmt6 color), 3686400 bytes each.",
            file=sys.stderr,
        )
        return 1
    outdir = args.outdir or directory
    print(f"decoding {len(files)} file(s) from {directory!r} as {width}x{height} "
          f"pitch={pitch} {'linear' if linear else 'tiled'}")
    for path in files:
        print(f"{path}: {os.path.getsize(path)} bytes")
        process(path, width, height, pitch, linear, args.reverse, outdir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
