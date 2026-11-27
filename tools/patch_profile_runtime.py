#!/usr/bin/env python3
"""Patch the Clang PGO runtime's getCurFilename() in libmain.so.

The Android toolchain ships a compiler-rt profile runtime whose constructor is
not linked into the shared object. StartProfileWriter() calls
__llvm_profile_initialize(), but parseAndSetFilename() leaves lprofCurFilename
empty when it cannot establish a filename pattern, so getCurFilename() returns
null and __llvm_profile_write_file() fails with "Filename not set".

This post-link patch replaces the first 12 bytes of getCurFilename() with a
three-instruction stub that returns a local "default.profraw" string. The rest
of the runtime still handles substitution, merging and flushing.

Run by CMake on the unstripped build output. The build script strips the
library afterwards, so the symbol table must still be present here.
"""

import struct
import sys

PACIASP = 0xD503233F
RET = 0xD65F03C0
GET_CUR_FILENAME = b"getCurFilename"
DEFAULT_NAME = b"kProfileDefaultName"


def fail(message):
    print(f"patch_profile_runtime: {message}", file=sys.stderr)
    raise SystemExit(1)


def parse_elf(data):
    data = bytearray(data)
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        fail("expected an ELF64 little-endian file")
    if data[18] != 0xB7:  # EM_AARCH64
        fail("expected an AArch64 ELF file")
    e_shoff = struct.unpack_from("<Q", data, 0x28)[0]
    e_shentsize = struct.unpack_from("<H", data, 0x3A)[0]
    e_shnum = struct.unpack_from("<H", data, 0x3C)[0]
    e_shstrndx = struct.unpack_from("<H", data, 0x3E)[0]
    sections = []
    for index in range(e_shnum):
        offset = e_shoff + index * e_shentsize
        fields = struct.unpack_from("<IIQQQQIIQQ", data, offset)
        sections.append(
            {
                "name_offset": fields[0],
                "type": fields[1],
                "addr": fields[3],
                "offset": fields[4],
                "size": fields[5],
                "link": fields[6],
                "entsize": fields[9],
            }
        )
    return data, sections, e_shstrndx


def section_name(data, sections, shstrndx, index):
    table = sections[shstrndx]
    start = table["offset"] + sections[index]["name_offset"]
    end = data.find(b"\0", start)
    return data[start:end].decode("utf-8", "replace")


def find_symbol(data, sections, shstrndx, want_name, want_type):
    symtab = None
    strtab = None
    for section in sections:
        if section["type"] == 2:  # SHT_SYMTAB
            symtab = section
            strtab = sections[section["link"]]
            break
    if symtab is None or strtab is None:
        fail("no .symtab section")
    entsize = symtab["entsize"] or 24
    count = symtab["size"] // entsize
    for index in range(count):
        offset = symtab["offset"] + index * entsize
        name, info, _other, shndx, value, size = struct.unpack_from(
            "<IBBHQQ", data, offset
        )
        start = strtab["offset"] + name
        end = data.find(b"\0", start)
        symbol = data[start:end].decode("utf-8", "replace")
        if symbol != want_name:
            continue
        if (info & 0xF) != want_type:
            continue
        return {"name": symbol, "info": info, "shndx": shndx, "value": value, "size": size}
    return None


def symbol_offset(sections, symbol):
    section = sections[symbol["shndx"]]
    return section["offset"] + (symbol["value"] - section["addr"])


def main(argv):
    if len(argv) != 2:
        fail(f"usage: {argv[0]} <libmain.so>")
    path = argv[1]
    with open(path, "rb") as handle:
        data, sections, shstrndx = parse_elf(handle.read())

    function = find_symbol(data, sections, shstrndx, GET_CUR_FILENAME.decode(), 2)
    if function is None:
        fail("getCurFilename is not in the symbol table")
    default_name = find_symbol(data, sections, shstrndx, DEFAULT_NAME.decode(), 1)
    if default_name is None:
        fail("kProfileDefaultName is not in the symbol table")

    function_offset = symbol_offset(sections, function)
    original = data[function_offset : function_offset + 4]
    if struct.unpack_from("<I", original)[0] != PACIASP:
        fail(f"unexpected getCurFilename prologue at {function_offset:#x}")

    function_page = function["value"] & ~0xFFF
    name_page = default_name["value"] & ~0xFFF
    page_delta = (name_page - function_page) >> 12
    if abs(page_delta) > 0x100000:
        fail(f"getCurFilename to kProfileDefaultName page delta out of range: {page_delta:#x}")
    imm_signed = page_delta & 0x1FFFFF
    immlo = imm_signed & 0x3
    immhi = (imm_signed >> 2) & 0x7FFFFF
    adrp = 0x90000000 | (immlo << 29) | (immhi << 5)
    imm12 = default_name["value"] & 0xFFF
    add = 0x91000000 | (imm12 << 10)
    patch = struct.pack("<III", adrp, add, RET)
    data[function_offset : function_offset + 12] = patch

    with open(path, "wb") as handle:
        handle.write(data)

    print(
        f"patch_profile_runtime: {path}: "
        f"getCurFilename@{function['value']:#x} -> {default_name['value']:#x}"
    )


if __name__ == "__main__":
    main(sys.argv)