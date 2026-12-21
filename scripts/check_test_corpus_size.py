#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Ratchet for the number of VHDL/SystemVerilog test files.

Owner decision 2026-12-20: the regression corpus holds at most TARGET
VHDL/SystemVerilog files under tests/. A new regression check goes into the
existing test file for its topic and language edition as one more assertion
(CLAUDE.md, "Test corpus"). Until the existing tests are consolidated the
count has a CEILING that may only go down: a count over it fails, and a count
LOWER_BY or more under it fails too, so the freed room cannot be spent again
(run --update to lower the ceiling). Raising the ceiling is a hand edit,
reviewed with its reason in the commit.

The files counted are those under tests/ with an HDL suffix, or an HDL suffix
followed by ".in" (sources a test configures before use; owner decision
2026-12-21: renaming a source to .in must not lower the count), outside
third-party source trees the tests import whole (EXCLUDED_DIRS).

Usage: check_test_corpus_size.py [--root DIR] [--update] [--report]
                                 [--self-test]
"""

from __future__ import annotations

import argparse
import re
import sys
from collections import Counter
from pathlib import Path

TARGET = 1000
LOWER_BY = 10
SUFFIXES = (".vhd", ".vhdl", ".sv", ".svh", ".v", ".vh")
COUNTED_SUFFIXES = SUFFIXES + tuple(suffix + ".in" for suffix in SUFFIXES)
EXCLUDED_DIRS: tuple[str, ...] = ()

CEILING = 1000


def corpus(root: Path) -> list[str]:
    names = []
    for path in (root / "tests").rglob("*"):
        if not path.is_file() or not path.name.endswith(COUNTED_SUFFIXES):
            continue
        relative = path.relative_to(root).as_posix()
        if any(relative.startswith(d + "/") for d in EXCLUDED_DIRS):
            continue
        names.append(relative)
    return sorted(names)


def problems(count: int, ceiling: int) -> list[str]:
    if count > ceiling:
        return [f"{count} VHDL/SystemVerilog test files, over the ceiling "
                f"{ceiling}: add the check to its topic's existing file"]
    if count <= ceiling - LOWER_BY:
        return [f"{count} test files, {ceiling - count} under the ceiling "
                f"{ceiling}: run --update to lower it"]
    return []


def update(root: Path, script: Path) -> int:
    count = len(corpus(root))
    if CEILING and count > CEILING:
        print(problems(count, CEILING)[0])
        return 1
    ceiling = count if not CEILING else min(count, CEILING)
    text = script.read_text(encoding="utf-8")
    text = re.sub(r"^CEILING = \d+$", f"CEILING = {ceiling}", text, count=1,
                  flags=re.M)
    script.write_text(text, encoding="utf-8")
    print(f"ceiling {ceiling} (target {TARGET})")
    return 0


def self_test() -> int:
    cases = [(101, 100, "over the ceiling"), (100, 100, None),
             (91, 100, None), (90, 100, "under the ceiling")]
    failed = 0
    for count, ceiling, expected in cases:
        found = problems(count, ceiling)
        ok = (not found) if expected is None else (
            len(found) == 1 and expected in found[0])
        if not ok:
            failed += 1
            print(f"self-test failed for {count}/{ceiling}: {found}")
    print("self-test " + ("failed" if failed else "passed"))
    return 1 if failed else 0


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", default=Path(__file__).resolve().parents[1],
                        type=Path)
    parser.add_argument("--update", action="store_true")
    parser.add_argument("--report", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    arguments = parser.parse_args()
    if arguments.self_test:
        return self_test()
    if arguments.update:
        return update(arguments.root, Path(__file__).resolve())
    names = corpus(arguments.root)
    if arguments.report:
        groups = Counter("/".join(n.split("/")[:3]) for n in names)
        for group, count in groups.most_common():
            print(f"{count:6d} {group}")
    found = problems(len(names), CEILING)
    for line in found:
        print(line)
    print(f"test corpus: {len(names)} VHDL/SystemVerilog files, ceiling "
          f"{CEILING}, target {TARGET}")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
