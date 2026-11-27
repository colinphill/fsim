#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Ratchet for spelling-based identification of the native VHDL packages.

STD.TEXTIO, STD.ENV, IEEE.STD_LOGIC_1164, NUMERIC_BIT, NUMERIC_STD,
NUMERIC_BIT_UNSIGNED, NUMERIC_STD_UNSIGNED, MATH_REAL, FIXED_FLOAT_TYPES,
FIXED_GENERIC_PKG (and its instances), FLOAT_GENERIC_PKG (and its instances),
the Synopsys STD_LOGIC_ARITH, STD_LOGIC_UNSIGNED, STD_LOGIC_SIGNED,
STD_LOGIC_MISC and STD_LOGIC_TEXTIO and the VITAL_TIMING, VITAL_PRIMITIVES and
VITAL_MEMORY packages are real precompiled declarations with native identities
(include/fsim/semantic/vhdl_native_identity.hpp; gate BD2 build E2 added the
last three groups).
Code under src/elaboration, src/semantic and src/app must identify their types,
functions and packages through that identity, not by spelling.

The script counts banned spellings per file (comments stripped) and compares
the counts with the CEILINGS table.  A file over its ceiling, or a file with no
ceiling that has any hit, fails the check (exit 1).  Files under their ceiling
pass (lower the ceiling with --update).  `--update` prints the current table in
a form that can be pasted over CEILINGS; `--sites` lists every hit.

Counted: whole-literal type/package/function names, qualified literals
("ieee.std_logic_1164.std_logic", "std.env.directory", ...), generic words in a
comparison, the stub-visibility queries and the STD.ENV spelling APIs,
package predicates naming a native package, and (F-K-V71) a STD.STANDARD
type name compared with an object's spelled type (`type_name == "integer"`,
`nominal_type == "time"`, `is_builtin_nominal(x, "time")`) or with a string
lowercased just before (`lowercase_ascii(name); ... name == "bit"`).  A
site the lead reviewed is listed in EXEMPT_SITES with its reason class
(a) LRM-lexical token, (b) a foreign name API (VHPI/VPI name queries), or
(c) output text only (an explicit exemption: --sites prints it, a stale
entry fails the check).  NOT counted (see NOT_COUNTED,
printed by --uncounted): a native spelling held in a named constant is counted
once at its definition, not at each use; spellings assembled at run time or
read from tables keyed elsewhere; and code outside SCAN_DIRS (the frontend's
pre-resolution domain hints).  A zero count therefore means no counted
pattern is left, not that no name matching is left.

Usage: check_vhdl_native_spellings.py [--root DIR] [--update] [--sites] [--uncounted]
                                      [--standard-census] [--self-test]
"""

from __future__ import annotations

import argparse
import fnmatch
import re
import sys
from pathlib import Path

SCAN_DIRS = ("src/elaboration", "src/semantic", "src/app")
SCAN_SUFFIXES = (".cpp", ".hpp")

# Artifact assembly selects units by unit name (13.1); Tcl/VPI UI text and the
# SystemVerilog hierarchy files only share spellings such as "signed"/"width".
EXEMPT_GLOBS = (
    "src/app/application_standard_library*.cpp",
    "src/app/tcl*.cpp",
    "src/app/application_trace_api.cpp",
    "src/app/application_time.cpp",
    "src/app/application_vpi_*.cpp",
    "src/elaboration/hierarchy_sv_*.cpp",
    "src/app/application_debugger.cpp",
    "src/app/application_sdf_condition_timing.cpp",
)

# Type names of the 8 packages (plus the VITAL-style subtype spellings X01...).
TYPE_NAMES = (
    "std_ulogic", "std_logic", "std_ulogic_vector", "std_logic_vector",
    "unsigned", "signed", "unresolved_unsigned", "unresolved_signed",
    "u_unsigned", "u_signed", "x01", "x01z", "ux01", "ux01z",
    "sfixed", "ufixed", "unresolved_sfixed", "unresolved_ufixed",
    "unresolved_float", "float32", "float64", "float128",
)
# Package names (library names "ieee"/"std" alone are reserved identities, not banned).
PACKAGE_NAMES = (
    "std_logic_1164", "numeric_std", "numeric_bit", "textio", "env",
    "math_real", "numeric_std_unsigned", "numeric_bit_unsigned",
    "fixed_float_types", "fixed_generic_pkg", "fixed_pkg", "float_generic_pkg",
    "float_pkg", "std_logic_arith", "std_logic_unsigned", "std_logic_signed",
    "std_logic_misc", "std_logic_textio", "vital_timing", "vital_primitives",
    "vital_memory",
)
# Function/procedure names that are distinctive enough to count anywhere as a literal.
FUNCTION_NAMES = (
    "to_integer", "to_unsigned", "to_signed", "resize", "rising_edge",
    "falling_edge", "to_x01", "to_x01z", "to_ux01", "to_ux01z", "to_bit",
    "to_bitvector", "to_stdulogic", "to_stdlogicvector", "to_stdulogicvector",
    "is_x", "std_match", "resolved", "readline", "writeline", "hread", "hwrite",
    "oread", "owrite", "sread", "swrite", "tee", "endline", "shift_left",
    "shift_right", "rotate_left", "rotate_right", "to_hstring", "to_ostring",
    "ceil", "floor", "sqrt", "cbrt", "exp", "log2", "log10", "sin", "cos", "tan",
    "arcsin", "arccos", "arctan", "sinh", "cosh", "tanh", "arcsinh", "arccosh",
    "arctanh", "realmax", "realmin", "math_pi", "math_e", "dir_separator",
    "vhdl_getenv", "getenv", "uniform", "call_path", "call_path_element",
    "call_path_vector", "current_call_path", "get_call_path", "time_record",
    "conv_integer", "conv_std_logic_vector", "conv_unsigned", "conv_signed",
    "to_sfixed", "to_ufixed", "to_float", "vitalpathdelay", "vitalpathdelay01",
    "vitalpathdelay01z", "vitalwiredelay", "vitalsetupholdcheck",
    "vitalperiodpulsecheck", "vitalrecoveryremovalcheck", "vitalstatetable",
    "vitalmemorytable", "vitalmemorypathdelay", "vitaltimingdatainit",
)
# Generic words: counted only as the operand of a comparison / name helper.
GENERIC_NAMES = (
    "line", "text", "side", "width", "read", "write", "flush", "input",
    "output", "stop", "finish", "log", "round", "trunc", "sign",
)

# STD.STANDARD type and subtype names (IEEE 1076-2019 16.3). Too common to
# count as bare literals (messages, SystemVerilog keywords); counted in the
# F-K-V71 forms below, where a decision compares a spelled type with them.
STANDARD_TYPE_NAMES = (
    "bit", "boolean", "character", "severity_level", "integer", "natural",
    "positive", "real", "time", "delay_length", "string", "bit_vector",
    "boolean_vector", "integer_vector", "real_vector", "time_vector",
    "file_open_kind", "file_open_status", "file_open_state",
    "file_origin_kind", "range_direction",
)

CALL_NAMES = (
    "vhdl_builtin_package_member_imported",
    "vhdl_denotes_provided_package_member",
    "builtin_standard_package_exports",
    "vhdl_standard_package_member_visible",
    "vhdl_builtin_type_visible",
    # STD.ENV recognized by spelling (frontend simulator-API table).
    "vhdl_simulator_api",
    "vhdl_environment_type_api",
    "vhdl_environment_status_literal_name",
)
# A literal that qualifies a name by a native package ("ieee.numeric_std.",
# "std.env.dayofweek", "std.textio.line").
_native_packages = (
    "std_logic_1164|numeric_std_unsigned|numeric_bit_unsigned|numeric_std"
    "|numeric_bit|math_real|textio|env|fixed_float_types|fixed_generic_pkg"
    "|fixed_pkg|float_generic_pkg|float_pkg|std_logic_arith|std_logic_unsigned"
    "|std_logic_signed|std_logic_misc|std_logic_textio|vital_timing"
    "|vital_primitives|vital_memory")
RE_QUALIFIED = re.compile(
    r'"(?:ieee|std)\.(?:{})(?:\.|")'.format(_native_packages), re.IGNORECASE)

# Name matching the patterns above cannot see; kept here so a falling count
# is read with it (update when a site is found or retired).
NOT_COUNTED = (
    "Named constants: a native spelling bound to a constant counts once at"
    " its definition. The fsim::bind resolver keywords std_logic/sv_wire are"
    " parsed once into project::BindingResolver (src/project, not scanned).",
    "STD.STANDARD is the library unit STANDARD of library STD"
    " (CompiledDesign::vhdl_scope_in_standard_package, 13.1, 16.3).",
    "Frontend (src/frontend, not scanned): pre-resolution Logic9 domain hints"
    " for std_logic*/signed/unsigned/fixed/float marks; the simulator-API"
    " table behind vhdl_simulator_api.",
    "STD.STANDARD implicit operations without declarations (2008 RISING_EDGE/"
    "FALLING_EDGE of BIT/BOOLEAN) are decided by the STANDARD row analysis"
    " and typing store (Expression::resolved_standard; a generic-map actual"
    " by store_subprogram_actual, gate BD2 E8 round 3); they count when"
    " written as literals. The file READ/WRITE/FLUSH of 5.5.2 are decided by"
    " the stored predefined operation (gate BD2 E8).",
)
# Counted sites that identify nothing (gate BD D7 round 2): they stay in the
# ceilings, so a count is read with them.
#   lowerer_hir_callable.cpp `method.name == "write"`: SystemVerilog UVM
#     analysis-port method (an SV identifier, IEEE 1800-2023 8.20);
# Gate BD2 E5 W3 moved the last two callers of vhdl_scope_in_package (the
# lowerer_hir_callable.cpp and vhdl_hir_type_validation.cpp STD.STANDARD
# checks) to vhdl_scope_in_standard_package; wave m29 (wQ) deleted the
# predicate.
# Gate BD2 E8 retired the kernel container nominal names of
# lowerer_hir_vhdl_special.cpp (composed from the native identity) and the
# specialization hash text (no type spelling).
# Package predicates; a hit whose argument window names STD.STANDARD is a
# keeper and is not counted.
PREDICATE_NAMES = ("vhdl_scope_in_package", "is_package")
KEEPER_WORDS = ('"standard"',)

LITERAL = r'"(?:{})"'
RE_LITERAL = re.compile(
    LITERAL.format("|".join(TYPE_NAMES + PACKAGE_NAMES + FUNCTION_NAMES)), re.IGNORECASE)
_g = "|".join(GENERIC_NAMES)
RE_GENERIC = re.compile(
    r'(?:(?:==|!=)\s*"(?:{g})"|"(?:{g})"\s*(?:==|!=)'
    r'|(?:equal_ignoring_ascii_case|same_hir_identifier|compiled_vhdl_name_equal)'
    r'\s*\([^;]*?"(?:{g})")'.format(g=_g),
    re.IGNORECASE)
RE_CALL = re.compile(r"\b(?:{})\b".format("|".join(CALL_NAMES)))
# F-K-V71 forms: an object's spelled type compared with a STD.STANDARD name
# (`signal.type_name == "integer"`, `nominal_type == "time"`, the
# is_builtin_nominal(x, "time") helper, which is that comparison), a string
# lowercased inline and compared, and a variable lowercased in place or
# initialized lowercased and compared within LOWERED_WINDOW lines after.
_s = "|".join(STANDARD_TYPE_NAMES)
RE_TYPE_FIELD = re.compile(
    r'\b(?:type_name|nominal_type)\s*(?:==|!=)\s*"(?:{s})"'
    r'|"(?:{s})"\s*(?:==|!=)\s*(?:[\w.]|->)*\b(?:type_name|nominal_type)\b'
    r'|\bis_builtin_nominal\s*\([^;]*?"(?:{s})"'
    r'|\blowercase_ascii(?:_copy)?\s*\((?:[^()]|\([^()]*\))*\)\s*(?:==|!=)\s*"(?:{s})"'
    .format(s=_s))
RE_LOWERED_VARIABLE = re.compile(
    r"\blowercase_ascii\s*\(\s*([A-Za-z_]\w*)\s*\)"
    r"|\b([A-Za-z_]\w*)\s*=\s*(?:support::)?lowercase_ascii(?:_copy)?\s*\(")
LOWERED_WINDOW = 60


def lowered_compare(variable: str) -> re.Pattern[str]:
    return re.compile(
        r'\b{v}\s*(?:==|!=)\s*"(?:{s})"|"(?:{s})"\s*(?:==|!=)\s*{v}\b'.format(
            v=re.escape(variable), s=_s))


# Enforced since BD2 wave m39 (owner 11-26, native-spelling gate scope): a
# STD.STANDARD name in any other comparison or name-helper call fails the
# check unless the line is in EXEMPT_SITES. --standard-census lists them.
RE_STANDARD_CENSUS = re.compile(
    r'(?:==|!=)\s*"(?:{s})"|"(?:{s})"\s*(?:==|!=)'
    r'|(?:equal_ignoring_ascii_case|same_hir_identifier|compiled_vhdl_name_equal)'
    r'\s*\([^;]*?"(?:{s})"'.format(s=_s),
    re.IGNORECASE)

# Lead-reviewed exemptions (owner 11-26, native-spelling gate scope), each
# with its reason class: (a) LRM-lexical (the token itself is the rule),
# (b) a foreign name API (VHPI/VPI name queries), (c) output text only (no
# decision reads it). Each entry is the file and the exact comment-stripped,
# whitespace-trimmed line; --sites lists it with its reason, and an entry that
# matches no counted line fails the check, so an edited or moved line is
# reviewed again before it is exempt.
EXEMPT_SITES: dict[tuple[str, str], str] = {
    ("src/elaboration/hierarchy_packages.cpp",
     'return is_signed ? "signed" : "unsigned";'):
        "(c) sign_word: the words of the FSIM-ELAB-BIND-021 message only",
}
RE_PRED = re.compile(r"\b(?:{})\s*\(".format("|".join(PREDICATE_NAMES)))

# Today's counts (generated with --update). Gate BD2 E2 widened the patterns
# to the fixed/float, Synopsys and VITAL packages and re-keyed their lowering
# to the native identity; wave m29 (F-K-V71) added the spelled-type
# comparison forms (lowerer_hir_callable/capability/expression/file rose by
# them). The remaining sites fall as they are converted (re-run --update
# after each conversion).
CEILINGS: dict[str, int] = {
    "src/elaboration/lowerer_hir_callable.cpp": 1,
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


def count_lines(lines: list[str]) -> list[int]:
    """The counted sites of each (comment-stripped) line."""
    counts = [0] * len(lines)
    lowered: dict[int, set[int]] = {}
    for n, line in enumerate(lines):
        for m in RE_LOWERED_VARIABLE.finditer(line):
            variable = m.group(1) or m.group(2)
            compare = lowered_compare(variable)
            for k in range(n, min(n + LOWERED_WINDOW, len(lines))):
                for hit in compare.finditer(lines[k]):
                    lowered.setdefault(k, set()).add(hit.start())
    for n, line in enumerate(lines):
        window = " ".join(lines[n:n + 4])
        count = len(RE_LITERAL.findall(line))
        # a generic word counts only when the comparison is on this line
        count += len(RE_GENERIC.findall(line))
        count += len(RE_CALL.findall(line))
        count += len(RE_QUALIFIED.findall(line))
        for m in RE_PRED.finditer(line):
            tail = window[m.start():]
            end = tail.find(";")
            tail = tail if end < 0 else tail[:end]
            if not any(w in tail.lower() for w in KEEPER_WORDS):
                count += 1
        # one site per compared literal: a lowered variable named type_name
        # matches both V71 forms
        v71 = {line.rfind('"', 0, m.end() - 1) for m in RE_TYPE_FIELD.finditer(line)}
        v71 |= {line.find('"', start) for start in lowered.get(n, ())}
        count += len(v71)
        counts[n] = count
    return counts


def scan_file(path: Path, rel: str = "",
              exempt: list[tuple[int, str]] | None = None) -> list[tuple[int, str]]:
    try:
        text = path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return []
    lines = strip_comments(text)
    hits: list[tuple[int, str]] = []
    for n, count in enumerate(count_lines(lines), 1):
        if not count:
            continue
        line = lines[n - 1].strip()
        if (rel, line) in EXEMPT_SITES:
            if exempt is not None:
                exempt.append((n, line))
            continue
        hits.append((n, line))
        hits.extend([(n, "")] * (count - 1))
    return hits


def standard_census(path: Path) -> list[tuple[int, str]]:
    """STD.STANDARD-name comparisons outside the counted patterns (enforced)."""
    lines = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
    counted = count_lines(lines)
    return [(n, line.strip()) for n, line in enumerate(lines, 1)
            if not counted[n - 1] and RE_STANDARD_CENSUS.search(line)]


SELF_TEST_SOURCE = r'''
    const bool a = signal.type_name == "integer";        // V71 field: 1
    const bool b = "time" != info.nominal_type;          // V71 field: 1
    const bool c = semantic::vhdl::is_builtin_nominal(source, "time"); // 1
    auto type_name = std::string { text };
    lowercase_ascii(type_name);
    const bool d = type_name == "bit" || type_name == "natural"; // 2 (once each)
    const auto mark = lowercase_ascii_copy(spelling);
    const bool e = mark == "severity_level";             // lowered: 1
    const bool f = lowercase_ascii_copy(x) == "real";    // inline: 1
    const bool g = other == "integer";                   // census only: 0
    const bool h = type_name == "logic";                 // not STANDARD: 0
    message += "integer";                                // output text: 0
'''
SELF_TEST_EXPECTED = 7


def self_test() -> int:
    lines = strip_comments(SELF_TEST_SOURCE)
    total = sum(count_lines(lines))
    census = sum(1 for n, line in enumerate(lines)
                 if not count_lines(lines)[n] and RE_STANDARD_CENSUS.search(line))
    if total != SELF_TEST_EXPECTED or census != 1:
        print(f"check_vhdl_native_spellings: self-test counted {total} sites "
              f"(expected {SELF_TEST_EXPECTED}) and {census} census lines "
              "(expected 1)", file=sys.stderr)
        return 1
    print(f"check_vhdl_native_spellings: self-test OK ({total} sites)")
    return 0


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
                    help="print the name matching this check cannot count")
    ap.add_argument("--standard-census", action="store_true",
                    help="list the STD.STANDARD-name comparisons not counted")
    ap.add_argument("--self-test", action="store_true",
                    help="check the patterns against a built-in sample")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    if args.uncounted:
        for line in NOT_COUNTED:
            print(f"- {line}")
        return 0
    root = Path(args.root)

    if args.standard_census:
        total = 0
        for path in candidate_files(root):
            rel = path.relative_to(root).as_posix()
            census = standard_census(path)
            total += len(census)
            for n, text in census:
                print(f"{rel}:{n}: {text[:160]}")
        print(f"check_vhdl_native_spellings: {total} STD.STANDARD-name "
              "comparison lines (enforced: must be 0)")
        return 0

    counts: dict[str, int] = {}
    matched_exemptions: set[tuple[str, str]] = set()
    for path in candidate_files(root):
        rel = path.relative_to(root).as_posix()
        exempt: list[tuple[int, str]] = []
        hits = scan_file(path, rel, exempt)
        if hits:
            counts[rel] = len(hits)
        for n, text in exempt:
            matched_exemptions.add((rel, text))
            if args.sites:
                print(f"{rel}:{n}: [exempt: {EXEMPT_SITES[(rel, text)]}] "
                      f"{text[:120]}")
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
    for path in candidate_files(root):
        rel = path.relative_to(root).as_posix()
        for n, text in standard_census(path):
            if (rel, text.strip()) in EXEMPT_SITES:
                matched_exemptions.add((rel, text.strip()))
                continue
            failures.append(f"{rel}:{n}: STD.STANDARD name compared by spelling "
                            f"(use the stored identity): {text[:120]}")
    for rel, text in sorted(set(EXEMPT_SITES) - matched_exemptions):
        failures.append(f"{rel}: exemption matches no counted line "
                        f"(review it again): {text}")
    for rel in sorted(counts):
        ceiling = CEILINGS.get(rel, 0)
        if counts[rel] > ceiling:
            failures.append(f"{rel}: {counts[rel]} spelling sites, ceiling {ceiling}")
    for line in failures:
        print(f"check_vhdl_native_spellings: {line}", file=sys.stderr)
    if failures:
        print("Identify native VHDL declarations through vhdl_native_of()/vhdl_native_type_of(), "
              "not by spelling.", file=sys.stderr)
        return 1
    print(f"check_vhdl_native_spellings: OK ({sum(counts.values())} sites in {len(counts)} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
