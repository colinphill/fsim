#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Export files for the shipped copies of fsim's subsystem libraries.

The build tree's libraries export every symbol, so tests may call anything.
The copies that are installed and packaged (owner 2026-12-08) export only:

  - the functions that shipped binaries call in the library: every target
    the build compiles outside tests/, objects of the same target excluded;
  - every data object, so an inline function's static locals and an
    inline variable stay one object across libraries;
  - every symbol without C++ mangling (C entry points and plug-in ABIs).

Every process that loads a library reads its export names, and most of an
fsim library's functions are called only inside it. The export file is a
version script (ELF) or a module-definition file (Windows), computed by each
build from its own objects, so it matches that platform and configuration.

usage: fsim_export_list.py --nm NM --objects export-lists/objects.tsv
           --library fsim_runtime --format elf|def --output FILE
"""

import argparse
import os
import subprocess
import sys


def read_objects(path):
    """{target: (kind, [object])} from the build's objects file, whose lines
    are "<target>\\t<ship|test>\\t<object>"."""
    targets = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            target, kind, obj = (line.rstrip("\n").split("\t") + ["", ""])[:3]
            entry = targets.setdefault(target, (kind, []))
            if obj:
                entry[1].append(obj)
    return targets


def global_symbols(nm, objects, undefined):
    """{name: type letter} of the objects' global symbols: the defined ones,
    or the undefined ones when `undefined`."""
    flags = ["-P", "--no-sort"] + (["-u"] if undefined else ["--defined-only", "-g"])
    symbols = {}
    for start in range(0, len(objects), 400):
        listing = subprocess.run([nm] + flags + objects[start:start + 400],
                                 capture_output=True, text=True, check=True).stdout
        for line in listing.splitlines():
            fields = line.split(" ")
            # "<name> <type> ..." lines; "<object>:" headers have one field.
            if len(fields) >= 2 and len(fields[1]) == 1:
                symbols.setdefault(fields[0], fields[1])
    return symbols


def is_data(kind):
    return kind in ("B", "D", "R", "V", "u")


def is_function(kind):
    return kind in ("T", "W", "i")


def write_if_changed(path, text):
    try:
        with open(path, encoding="utf-8") as f:
            if f.read() == text:
                return
    except FileNotFoundError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".new", "w", encoding="utf-8") as f:
        f.write(text)
    os.replace(path + ".new", path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--nm", required=True)
    parser.add_argument("--objects", required=True)
    parser.add_argument("--library", required=True)
    parser.add_argument("--format", choices=["elf", "def"], required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    targets = read_objects(args.objects)
    if args.library not in targets or not targets[args.library][1]:
        sys.exit(f"{args.library}: no objects in {args.objects}")
    defined = global_symbols(args.nm, targets[args.library][1], undefined=False)

    called = set()
    for target, (kind, objects) in targets.items():
        if target == args.library or kind != "ship":
            continue
        # Objects of targets outside the default build are never built.
        objects = [o for o in objects if os.path.exists(o)]
        if not objects:
            continue
        own = global_symbols(args.nm, objects, undefined=False)
        called.update(name for name in global_symbols(args.nm, objects, undefined=True)
                      if name not in own)

    exported = []
    for name, kind in sorted(defined.items()):
        if is_data(kind) or not name.startswith("_Z"):
            exported.append((name, is_data(kind)))
        elif is_function(kind) and name in called:
            exported.append((name, False))
    if args.format == "elf":
        text = ("{\n  global:\n" + "".join(f"    {name};\n" for name, _ in exported)
                + "  local: *;\n};\n")
    else:
        text = "EXPORTS\n" + "".join(
            f"  {name}{' DATA' if data else ''}\n" for name, data in exported)
    write_if_changed(args.output, text)


if __name__ == "__main__":
    main()
