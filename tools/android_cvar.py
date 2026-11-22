#!/usr/bin/env python3
"""Idempotently update simple CVAR assignments in a Borderlands TOML copy."""

import argparse
import re
from pathlib import Path
import sys
import tomllib


NAME_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*\Z")


def assignment(line):
    match = re.match(r"^\s*([A-Za-z_][A-Za-z0-9_]*)\s*=", line)
    return match.group(1) if match else None


def parse_assignment(value):
    if "=" not in value:
        raise ValueError(f"expected NAME=VALUE, got {value!r}")
    name, setting = value.split("=", 1)
    name = name.strip()
    setting = setting.strip()
    if not NAME_RE.fullmatch(name):
        raise ValueError(f"invalid CVAR name {name!r}")
    if not setting or "\n" in setting or "\r" in setting:
        raise ValueError(f"invalid single-line value for {name}")
    return name, setting


def validate_flat_toml(text):
    parsed = tomllib.loads(text)
    tables = [name for name, value in parsed.items() if isinstance(value, dict)]
    if tables:
        raise ValueError(f"nested/table TOML is unsupported: {', '.join(tables)}")
    return parsed


def reject_unsupported_syntax(text):
    if '"""' in text or "'''" in text:
        raise ValueError("multiline TOML strings are unsupported")
    for line in text.splitlines():
        if re.match(r"^\s*\[", line):
            raise ValueError("TOML tables are unsupported; flat root CVAR config required")


def update(text, assignments):
    reject_unsupported_syntax(text)
    updates = dict(parse_assignment(value) for value in assignments)
    lines = text.splitlines(keepends=True)
    seen = set()
    output = []
    for line in lines:
        name = assignment(line)
        if name not in updates:
            output.append(line)
            continue
        if name in seen:
            continue
        newline = ("\r\n" if line.endswith("\r\n") else
                   "\n" if line.endswith("\n") else "")
        output.append(f"{name} = {updates[name]}{newline}")
        seen.add(name)
    if output and not output[-1].endswith("\n"):
        output[-1] += "\n"
    for name, setting in updates.items():
        if name not in seen:
            output.append(f"{name} = {setting}\n")
    result = "".join(output)
    parsed = validate_flat_toml(result)
    missing = set(updates) - set(parsed)
    if missing:
        raise ValueError(f"CVARs missing after update: {', '.join(sorted(missing))}")
    return result


def selftest():
    source = "# comment\nbl_test = false\nbl_test = true\nother = 1\n"
    expected = "# comment\nbl_test = false\nother = 1\nbl_new = 2\n"
    actual = update(source, ["bl_test=false", "bl_new=2"])
    assert actual == expected, repr(actual)
    assert update(actual, ["bl_test=false", "bl_new=2"]) == expected
    for invalid in ("missing", "bad-name=1", "bl_test="):
        try:
            update(source, [invalid])
        except ValueError:
            pass
        else:
            raise AssertionError(f"accepted invalid assignment {invalid}")
    for invalid_scope in ("[table]\nbl_test = true\n",
                          'bl_text = """\nbl_test = true\n"""\n'):
        try:
            update(invalid_scope, ["bl_test=false"])
        except ValueError:
            pass
        else:
            raise AssertionError("accepted nested or multiline TOML")
    print("selftest: 7 checks passed")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--assign", action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args(argv)
    if args.selftest:
        selftest()
        return 0
    if not args.input or not args.output or not args.assign:
        parser.error("--input, --output, and at least one --assign are required")
    try:
        result = update(args.input.read_text(encoding="utf-8"), args.assign)
        args.output.write_text(result, encoding="utf-8")
    except (OSError, UnicodeError, ValueError, tomllib.TOMLDecodeError) as exc:
        print(f"android_cvar: error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
