#!/usr/bin/env python3
"""Split the generated 59k-entry registration file into parallel chunks.

ReXGlue emits one `borderlands_register.cpp` with every SetFunction call. A
single translation unit that size takes minutes to compile and serializes every
gap-fix rebuild. Split it into N equally sized files; the original file keeps
the public entry point and calls the chunk functions.
"""
import re
import sys
from pathlib import Path

COUNT = 8


def main() -> int:
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(
        "generated/default/borderlands_register.cpp")
    text = path.read_text()
    calls = re.findall(r"^\s*registrar->SetFunction\(.*\);$", text, re.MULTILINE)
    if not calls:
        print(f"{path}: no SetFunction calls", file=sys.stderr)
        return 1

    # Remove old chunks so a shorter function list cannot leave stale ones.
    for old in path.parent.glob("borderlands_register_part*.cpp"):
        old.unlink()

    chunks = [calls[i::COUNT] for i in range(COUNT)]
    includes = ('#include "borderlands_init.h"\n'
                "#include <rex/system/function_dispatcher.h>\n\n")

    declarations = []
    for index, chunk in enumerate(chunks):
        name = f"borderlands_RegisterFunctions_part{index}"
        declarations.append(
            f"void {name}(rex::runtime::IModuleRegistrar* registrar);")
        body = "\n".join("  " + call.strip() for call in chunk)
        (path.parent / f"borderlands_register_part{index}.cpp").write_text(
            includes
            + f"void {name}(rex::runtime::IModuleRegistrar* registrar) {{\n"
            + body + "\n}\n")

    # The public entry point stays in the original file.
    path.write_text(
        includes
        + "\n".join(declarations)
        + "\n\nvoid borderlands_RegisterFunctions("
          "rex::runtime::IModuleRegistrar* registrar) {\n"
        + "".join(
            f"  borderlands_RegisterFunctions_part{i}(registrar);\n"
            for i in range(COUNT))
        + "}\n")

    print(f"{path}: {len(calls)} registrations -> {COUNT} chunks")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
