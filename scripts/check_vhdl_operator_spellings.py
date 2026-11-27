#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Ratchet for VHDL operator decisions made by the operator's spelling.

Gate BD2 E7: the parser stores every VHDL operator's lexical identity once
(support::VhdlOperator, Expression::operator_symbol; IEEE 1076-2019 9.2,
15.3) and typing stores which operation the node applies (12.5;
semantic::vhdl::applied_operator: a predefined operation, an explicitly
declared function, or undecided).  Code under src/elaboration, src/semantic
and src/app decides what an operator does from those stored results, never
by comparing Expression::text (or any string) with an operator symbol.

The script counts, per file (comments stripped), the comparisons of a string
with one of the 35 VHDL operator symbols (`text == "+"`, `"and" != op`,
`equal_ignoring_ascii_case(text, "mod")`, `.contains("xor")`), and the
operator symbols listed in a brace-enclosed literal list (`{ "=", "/=" }`).
A file over its CEILINGS entry, or a file with no entry that has a hit,
fails the check (exit 1); a file under its ceiling passes (lower the ceiling
with --update).  `--sites` lists every hit, `--uncounted` the operator
spellings the patterns cannot see.

The symbols VHDL shares with SystemVerilog (+ - * / < <= > >= & =) are
counted in shared helpers too: such a helper keeps its count until it is
split by language (the SystemVerilog arm moves with E7-SV).  Files that only
handle SystemVerilog are not scanned (EXEMPT_GLOBS).

Usage: check_vhdl_operator_spellings.py [--root DIR] [--update] [--sites] [--uncounted]
"""

from __future__ import annotations

import argparse
import fnmatch
import re
import sys
from pathlib import Path

SCAN_DIRS = ("src/elaboration", "src/semantic", "src/app")
SCAN_SUFFIXES = (".cpp", ".hpp")

# SystemVerilog-only files (IEEE 1800 operators, not VHDL's; E7-SV) and
# Tcl/UI text.
EXEMPT_GLOBS = (
    "src/elaboration/hierarchy_sv_*.cpp",
    "src/elaboration/hierarchy_specify*.cpp",
    "src/semantic/systemverilog_*.cpp",
    "src/app/application_systemverilog*.cpp",
    "src/app/tcl*.cpp",
)

# The operator symbols of IEEE 1076-2019 9.2 (support::vhdl_operator_texts).
OPERATORS = (
    "??", "and", "or", "nand", "nor", "xor", "xnor",
    "=", "/=", "<", "<=", ">", ">=",
    "?=", "?/=", "?<", "?<=", "?>", "?>=",
    "sll", "srl", "sla", "sra", "rol", "ror",
    "+", "-", "&", "*", "/", "mod", "rem", "**", "abs", "not",
)

_ops = "|".join(re.escape(op) for op in sorted(OPERATORS, key=len, reverse=True))
_lit = r'"(?:{})"'.format(_ops)
# A comparison with an operator literal on either side, or an operator
# literal passed to a string-compare or set-membership helper.
RE_COMPARE = re.compile(
    r'(?:(?:==|!=)\s*{lit}|{lit}\s*(?:==|!=)'
    r'|\b(?:equal_ignoring_ascii_case|same_hir_identifier|compiled_vhdl_name_equal'
    r'|contains|starts_with|ends_with|find)\s*\(\s*(?:[^;()]*?,\s*)?{lit}\s*[,)])'.format(lit=_lit),
    re.IGNORECASE)
# Two or more operator literals in a comma-separated list (an array or set
# of spellings): every literal of the list counts.
RE_LIST = re.compile(r'{lit}(?:\s*,\s*{lit})+'.format(lit=_lit), re.IGNORECASE)
RE_LIT = re.compile(_lit, re.IGNORECASE)

NOT_COUNTED = (
    "A spelling compared through a named constant or variable (the constant's"
    " definition counts only when it is a literal list).",
    "Operator symbols assembled at run time, or a symbol table indexed by an"
    " enumeration (support::vhdl_operator_texts, the typing designator"
    " table): LRM-lexical, read only to display or to look a designator up.",
    "src/frontend (not scanned): the parser assigns the identity there once.",
    "Display: an operator's text written into a message or a VHPI name is"
    " not a comparison and is not counted.",
)

# Today's counts (generated with --update); the remaining sites fall as they
# are converted to the stored identities (re-run --update after each).
CEILINGS: dict[str, int] = {
    "src/app/application_class_hir_execution.cpp": 33,
    "src/app/application_compiled_environment_sv.cpp": 1,
    "src/app/application_constraint_lowering.cpp": 26,
    "src/app/application_debugger.cpp": 7,
    "src/app/application_sdf_control.cpp": 1,
    "src/app/application_sdf_session.cpp": 3,
    "src/app/application_sdf_vital_generics.cpp": 3,
    "src/app/application_vhdl_executable_hir.cpp": 1,
    "src/app/application_vhdl_hir_projection.cpp": 3,
    "src/app/application_vhdl_psl.cpp": 13,
    "src/app/application_vpi.cpp": 1,
    "src/app/application_vpi_foreign.cpp": 1,
    "src/app/application_vpi_statements.cpp": 2,
    "src/elaboration/dpi_c_type.cpp": 16,
    "src/elaboration/elaboration_vhdl_configuration_hir.cpp": 5,
    "src/elaboration/hierarchy_packages.cpp": 13,
    "src/elaboration/lowerer_hir_callable.cpp": 1,
    "src/elaboration/lowerer_hir_capability.cpp": 41,
    "src/elaboration/lowerer_hir_container.cpp": 8,
    "src/elaboration/lowerer_hir_expression.cpp": 36,
    "src/elaboration/lowerer_hir_process.cpp": 2,
    "src/elaboration/lowerer_hir_statement.cpp": 14,
    "src/elaboration/vhdl_hir_type_validation.cpp": 82,
    "src/semantic/compiled_design_normalization.cpp": 10,
    "src/semantic/compiled_design_resolver.cpp": 2,
    "src/semantic/compiled_design_specialization.cpp": 23,
    "src/semantic/compiled_design_vhdl_analysis.cpp": 17,
    "src/semantic/compiled_design_vhdl_analysis_regions.cpp": 71,
    "src/semantic/vhdl_hir.cpp": 16,
}


def strip_comments(text: str) -> list[str]:
    """Return the file lines with comments blanked (string literals kept)."""
    out: list[str] = []
    in_block = False
    for line in text.split("\n"):
        res = []
        i = 0
        in_str = False
        quote = ""
        while i < len(line):
            ch = line[i]
            two = line[i:i + 2]
            if in_block:
                if two == "*/":
                    in_block = False
                    i += 2
                else:
                    i += 1
                continue
            if in_str:
                res.append(ch)
                if ch == "\\" and i + 1 < len(line):
                    res.append(line[i + 1])
                    i += 2
                    continue
                if ch == quote:
                    in_str = False
                i += 1
                continue
            if two == "//":
                break
            if two == "/*":
                in_block = True
                i += 2
                continue
            if ch in "\"'":
                in_str = True
                quote = ch
            res.append(ch)
            i += 1
        out.append("".join(res))
    return out


def count_line(line: str) -> int:
    count = len(RE_COMPARE.findall(line))
    for match in RE_LIST.finditer(line):
        count += len(RE_LIT.findall(match.group(0)))
    return count


def scan_file(path: Path) -> list[tuple[int, str]]:
    try:
        text = path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return []
    hits: list[tuple[int, str]] = []
    for n, line in enumerate(strip_comments(text), 1):
        count = count_line(line)
        if count:
            hits.append((n, line.strip()))
            hits.extend([(n, "")] * (count - 1))
    return hits


def candidate_files(root: Path) -> list[Path]:
    files: list[Path] = []
    for rel in SCAN_DIRS:
        base = root / rel
        if not base.is_dir():
            continue
        for p in sorted(base.iterdir()):
            if p.is_file() and p.suffix in SCAN_SUFFIXES:
                relpath = p.relative_to(root).as_posix()
                if any(fnmatch.fnmatch(relpath, g) for g in EXEMPT_GLOBS):
                    continue
                files.append(p)
    return files


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument("--update", action="store_true", help="print the current ceiling table")
    ap.add_argument("--sites", action="store_true", help="list every hit")
    ap.add_argument("--uncounted", action="store_true",
                    help="print the operator spellings this check cannot count")
    args = ap.parse_args()
    if args.uncounted:
        for line in NOT_COUNTED:
            print(f"- {line}")
        return 0
    root = Path(args.root)

    counts: dict[str, int] = {}
    for path in candidate_files(root):
        hits = scan_file(path)
        rel = path.relative_to(root).as_posix()
        if hits:
            counts[rel] = len(hits)
        if args.sites:
            for n, text in hits:
                if text:
                    print(f"{rel}:{n}: {text[:160]}")

    if args.update:
        print("CEILINGS: dict[str, int] = {")
        for rel in sorted(counts):
            print(f'    "{rel}": {counts[rel]},')
        print("}")
        return 0
    if args.sites:
        return 0

    failures = []
    for rel in sorted(counts):
        ceiling = CEILINGS.get(rel, 0)
        if counts[rel] > ceiling:
            failures.append(f"{rel}: {counts[rel]} operator spelling sites, ceiling {ceiling}")
    for line in failures:
        print(f"check_vhdl_operator_spellings: {line}", file=sys.stderr)
    if failures:
        print("Decide what a VHDL operator does from Expression::operator_symbol "
              "(lexical) or semantic::vhdl::applied_operator (typing), not by spelling.",
              file=sys.stderr)
        return 1
    print(f"check_vhdl_operator_spellings: OK ({sum(counts.values())} sites in {len(counts)} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
