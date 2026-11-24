#!/usr/bin/env python3
"""Compute and optionally register the 3-way safe closure for runtime-proven
MISSING_FUNC addresses in borderlands_goty_manifest.toml (AGENTS.md rule).

Given one or more guest VAs (--addr) or a device log (--log), finds:
  1. Unregistered *exec* pairs from active classes in 0x83960000-0x83980000
     (excluding AWillowPawn bulk natives).
  2. Adjacent unregistered .rdata vtable slots (whole .rdata section,
     0x82000600-0x822C5000) for any vtable containing a seed address.
  3. Direct `b` tail-branch targets in [0x82340000, 0x83560000) of candidate
     functions (1-level closure).

Default mode is dry-run; pass --apply to insert into borderlands_goty_manifest.toml
and validate with tomllib.
"""

from __future__ import annotations

import argparse
import glob
import re
import struct
import subprocess
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "borderlands_goty_manifest.toml"
PE_IMAGE = ROOT / "artifacts" / "gaps" / "default_image.pe"

CODE_LO = 0x82340000
CODE_HI = 0x83560000
RDATA_LO = 0x82000600  # .rdata VA from the PE section table (base 0x82000000)
RDATA_HI = 0x822C5000
STR_LO = 0x82000600
STR_HI = 0x822C5000
NATIVE_LO = 0x83960000
NATIVE_HI = 0x83980000
ANCHOR = '[entrypoint.functions.0x823AC800]\nname = "sub_823AC800"\n'


def load_registered() -> set[int]:
    reg: set[int] = set()
    m = tomllib.loads(MANIFEST.read_text(encoding="utf-8"))
    for k in m.get("entrypoint", {}).get("functions", {}):
        reg.add(int(k, 16))
    for g in ("functions_gaps.toml", "functions_gaps_goty.toml"):
        p = ROOT / g
        if p.exists():
            d = tomllib.loads(p.read_text(encoding="utf-8"))
            for k in d.get("functions", {}):
                reg.add(int(k, 16))
    for p in glob.glob(str(ROOT / "generated/default/borderlands_register*.cpp")):
        text = Path(p).read_text(encoding="utf-8", errors="ignore")
        for h in re.findall(r"SetFunction\(0x([0-9A-Fa-f]+),", text):
            reg.add(int(h, 16))
    return reg


def read_u32(data: bytes, va: int) -> int:
    off = va - 0x82000000
    if off < 0 or off + 4 > len(data):
        return 0
    return struct.unpack(">I", data[off : off + 4])[0]


def scan_native_tables(data: bytes) -> dict[int, list[str]]:
    fp_to_names: dict[int, list[str]] = {}
    for va in range(NATIVE_LO, NATIVE_HI, 8):
        np = read_u32(data, va)
        fp = read_u32(data, va + 4)
        if STR_LO <= np < STR_HI and CODE_LO <= fp < CODE_HI:
            off = np - 0x82000000
            nm = data[off : off + 96].split(b"\x00", 1)[0]
            if nm and all(32 <= c < 127 for c in nm) and b"exec" in nm:
                fp_to_names.setdefault(fp, []).append(nm.decode("ascii"))
    return fp_to_names


def find_vtables_for_seed(data: bytes, seed: int) -> list[tuple[int, int, list[int]]]:
    vtables: list[tuple[int, int, list[int]]] = []
    seen_starts: set[int] = set()
    for va in range(RDATA_LO, RDATA_HI, 4):
        if read_u32(data, va) != seed:
            continue
        s = va
        while s > RDATA_LO and CODE_LO <= read_u32(data, s - 4) < CODE_HI:
            s -= 4
        if s in seen_starts:
            continue
        e = va + 4
        while e < RDATA_HI and CODE_LO <= read_u32(data, e) < CODE_HI:
            e += 4
        seen_starts.add(s)
        slots = [read_u32(data, p) for p in range(s, e, 4)]
        vtables.append((s, e, slots))
    return vtables


def find_tail_targets(data: bytes, addrs: set[int], reg: set[int]) -> set[int]:
    tails: set[int] = set()
    for fp in sorted(addrs):
        for i in range(16):
            va = fp + i * 4
            w = read_u32(data, va)
            if w == 0x4E800020 and i > 0:
                break
            if (w >> 26) == 18 and (w & 1) == 0:
                li = w & 0x03FFFFFC
                if li & 0x02000000:
                    li -= 0x04000000
                tgt = va + li if (w & 2) == 0 else li
                if CODE_LO <= tgt < CODE_HI and tgt not in reg and tgt not in addrs:
                    tails.add(tgt)
    return tails


def parse_missing_from_log(log_path: Path) -> list[int]:
    seen: list[int] = []
    text = log_path.read_text(encoding="utf-8", errors="ignore")
    for m in re.finditer(r"MISSING_FUNC 0x([0-9A-Fa-f]+)", text):
        va = int(m.group(1), 16)
        if va not in seen:
            seen.append(va)
    return seen


def disasm_preview(data: bytes, va: int, count: int = 6) -> list[str]:
    off = va - 0x82000000
    chunk = data[off : off + count * 4]
    try:
        p = subprocess.run(
            ["llvm-mc", "--disassemble", "--triple=powerpc"],
            input=" ".join(f"0x{b:02x}" for b in chunk),
            text=True,
            capture_output=True,
            check=False,
        )
        if p.returncode == 0:
            return [l.strip() for l in p.stdout.strip().splitlines() if l.strip()]
    except FileNotFoundError:
        pass
    return []


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--addr", action="append", default=[], help="Guest VA (hex, repeatable)")
    ap.add_argument("--log", type=Path, help="Extract unique MISSING_FUNC VAs from log")
    ap.add_argument("--no-vtable", action="store_true", help="Skip adjacent .rdata vtable scan")
    ap.add_argument("--no-exec-class", action="store_true", help="Skip sibling *exec* class scan")
    ap.add_argument("--comment", default="", help="Optional header comment for manifest block")
    ap.add_argument("--disasm", action="store_true", help="Print llvm-mc preview for seeds")
    ap.add_argument("--apply", action="store_true", help="Write entries to borderlands_goty_manifest.toml")
    args = ap.parse_args()

    seeds: list[int] = []
    for a in args.addr:
        va = int(a, 16)
        if va not in seeds:
            seeds.append(va)
    if args.log:
        for va in parse_missing_from_log(args.log):
            if va not in seeds:
                seeds.append(va)
    if not seeds:
        ap.error("Provide at least one --addr or --log with MISSING_FUNC entries")

    if not PE_IMAGE.exists():
        print(f"error: missing {PE_IMAGE}", file=sys.stderr)
        return 1

    data = PE_IMAGE.read_bytes()
    reg = load_registered()
    fp_to_names = scan_native_tables(data)

    exec_notes: dict[int, str] = {}
    candidates: set[int] = set()
    vtable_hits: list[str] = []
    exec_classes: list[str] = []

    for seed in seeds:
        if not (CODE_LO <= seed < CODE_HI):
            print(f"error: seed 0x{seed:08X} outside code range 0x{CODE_LO:08X}..0x{CODE_HI:08X}", file=sys.stderr)
            return 1
        if seed not in reg:
            candidates.add(seed)
        if args.disasm:
            insns = disasm_preview(data, seed)
            print(f"disasm 0x{seed:08X}: {insns}")

        if not args.no_exec_class and seed in fp_to_names:
            for full_name in fp_to_names[seed]:
                cls = full_name.split("exec", 1)[0]
                if cls == "AWillowPawn":
                    continue
                prefix = cls + "exec"
                if prefix not in exec_classes:
                    exec_classes.append(prefix)
                for fp, names in fp_to_names.items():
                    if fp not in reg and any(n.startswith(prefix) for n in names):
                        candidates.add(fp)
                        exec_notes[fp] = names[0]

        if not args.no_vtable:
            for s, e, slots in find_vtables_for_seed(data, seed):
                unreg = [fp for fp in slots if fp not in reg]
                vtable_hits.append(f"0x{s:08X}..0x{e:08X} ({len(slots)} slots, {len(unreg)} unreg)")
                candidates.update(unreg)

    candidates -= reg
    tails = find_tail_targets(data, candidates, reg)
    final_addrs = sorted(candidates | tails)

    print(f"Seeds: {[f'0x{s:08X}' for s in seeds]}")
    if exec_classes:
        print(f"Active *exec* classes: {exec_classes}")
    if vtable_hits:
        print(f"Vtables: {vtable_hits}")
    print(f"New candidates: {len(candidates)}, tail targets: {len(tails)}, total to add: {len(final_addrs)}")
    for va in final_addrs[:20]:
        tag = exec_notes.get(va, "tail" if va in tails else "vtable/seed")
        print(f"  0x{va:08X} ({tag})")
    if len(final_addrs) > 20:
        print(f"  ... ({len(final_addrs) - 20} more)")

    if not args.apply or not final_addrs:
        return 0

    lines = ["\n"]
    if args.comment:
        lines.append(f"# {args.comment}\n")
    else:
        lines.append(f"# Gap closure for {', '.join(f'0x{s:08X}' for s in seeds)}:\n")
    for va in final_addrs:
        if va in exec_notes:
            lines.append(f"# {exec_notes[va]}\n")
        elif va in tails:
            lines.append("# tail target\n")
        lines.append(f'[entrypoint.functions.0x{va:08X}]\nname = "sub_{va:08X}"\n\n')

    txt = MANIFEST.read_text(encoding="utf-8")
    if ANCHOR not in txt:
        print("error: anchor missing in borderlands_goty_manifest.toml", file=sys.stderr)
        return 1
    new_txt = txt.replace(ANCHOR, ANCHOR + "".join(lines), 1)
    parsed = tomllib.loads(new_txt)
    MANIFEST.write_text(new_txt, encoding="utf-8")
    print(f"Updated {MANIFEST.name}: {len(parsed['entrypoint']['functions'])} entrypoint.functions")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
