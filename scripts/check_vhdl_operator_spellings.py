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

Three kinds of line are not VHDL operator decisions and are not counted
(gate BD2 E7, wave m42 classification of every site):

- Files that only handle SystemVerilog (EXEMPT_GLOBS; each glob says why it
  is SystemVerilog-only): their operators are IEEE 1800's, converted with
  E7-SV, not VHDL's.
- The SystemVerilog arm of a helper shared by both languages
  (SV_ARM_SITES): the exact trimmed line and how many such lines the file
  holds.  The VHDL arm of the same helper reads the stored identities; a
  further identical line (a copy pasted into a VHDL arm) is counted.
- Lead-approved exemptions (EXEMPT_SITES: file | exact trimmed line |
  count | class | reason), class (a) LRM-lexical token: a word-operator
  list (15.10), an implicit-operation designator table (5.x), a PSL token
  (IEEE 1850), or a string that is not an operator symbol at all (the
  wildcard sensitivity sentinel, the SDF INSTANCE wildcard); class (b)
  foreign name API; class (c) output text only.

An SV_ARM_SITES or EXEMPT_SITES entry that matches no line is reported
(stale) so the table is trimmed when the code moves.

Usage: check_vhdl_operator_spellings.py [--root DIR] [--update] [--sites]
       [--all-sites] [--uncounted]
"""

from __future__ import annotations

import argparse
import fnmatch
import re
import sys
from pathlib import Path

SCAN_DIRS = ("src/elaboration", "src/semantic", "src/app")
SCAN_SUFFIXES = (".cpp", ".hpp")

# Files whose operator strings are not VHDL operators (E7-SV converts the
# SystemVerilog ones); each glob with why it holds no VHDL operator decision.
EXEMPT_GLOBS = (
    # SystemVerilog constant evaluation and specify blocks (IEEE 1800 11.x, 30).
    "src/elaboration/hierarchy_sv_*.cpp",
    "src/elaboration/hierarchy_specify*.cpp",
    # SystemVerilog semantic passes (class specialization, type descriptors).
    "src/semantic/systemverilog_*.cpp",
    "src/app/application_systemverilog*.cpp",
    # The SystemVerilog compiled environment (package import/export *::*).
    "src/app/application_compiled_environment_sv*.cpp",
    # SystemVerilog class methods executed on the class HIR (IEEE 1800 8).
    "src/app/application_class_hir_execution.cpp",
    # randomize() constraints (IEEE 1800 18): SystemVerilog only.
    "src/app/application_constraint_lowering.cpp",
    # DPI-C argument types (IEEE 1800 35): a SystemVerilog interface.
    "src/elaboration/dpi_c_type.cpp",
    # VPI / PLI (IEEE 1800 36-38): SystemVerilog objects and statements; the
    # VHDL foreign interface is VHPI (application_vhpi_*).
    "src/app/application_vpi*.cpp",
    # The interactive debugger: its strings are command-path syntax ("*",
    # "/"), not operators of either language.
    "src/app/application_debugger.cpp",
    # Tcl/UI text.
    "src/app/tcl*.cpp",
)

SV_ARM_SITES: dict[str, tuple[tuple[str, int], ...]] = {
    # sv::Expression defaults/enum literals; 11076/11086 SV export *::*
    "src/elaboration/hierarchy_packages.cpp": (
        ('&& (record.text == "/" || record.text == "%")', 1),
        ('if (exported.package.spelling == "*" && exported.member) {', 1),
        ('= exported.package.spelling == "*"', 1),
        ('&& value_view->systemverilog->text == "+"', 1),
        ('&& (source.text == "-" || source.text == "+"', 1),
        ('&& (value.text == "+" || value.text == "-"))', 1),
        ('&& (value.text == "+" || value.text == "-"', 1),
        ('|| value.text == "*" || value.text == "/"', 1),
        ('|| value.text == "**")) {', 1),
    ),
    # SV DPI formal dimension token [*]
    "src/elaboration/lowerer_hir_callable.cpp": (
        ('return token.text == "$" || token.text == "*";', 1),
    ),
    # systemverilog_reduction_operator/systemverilog_integer_fold/supported_binary_operator (SV arm); sv::Expression scalar kind/width
    "src/elaboration/lowerer_hir_capability.cpp": (
        ('return operation == "&" || operation == "|"', 1),
        ('return operation.empty() || operation == "+" ? IntegerFold::identity', 1),
        (': operation == "-" ? IntegerFold::negate', 1),
        ('return operation == "+" ? IntegerFold::add', 1),
        (': operation == "-" ? IntegerFold::subtract', 1),
        (': operation == "*" ? IntegerFold::multiply', 1),
        (': operation == "**" ? IntegerFold::power', 1),
        (': operation == "/" || operation == "div" ? IntegerFold::divide', 1),
        (': operation == "<" ? IntegerFold::less', 1),
        (': operation == "<=" ? IntegerFold::less_equal', 1),
        (': operation == ">" ? IntegerFold::greater', 1),
        (': operation == ">=" ? IntegerFold::greater_equal', 1),
        (': operation == "&" ? IntegerFold::bitwise_and', 1),
        ('return operation == "+" || operation == "-" || operation == "*"', 1),
        ('|| operation == "/" || operation == "%"', 1),
        ('|| operation == "<" || operation == "<="', 2),
        ('|| operation == ">" || operation == ">="', 2),
        ('|| operation == "&" || operation == "|" || operation == "^"', 1),
        ('|| operation == "**";', 1),
        ('if (source.text == "+" || source.text == "-" || source.text == "*"', 1),
        ('|| source.text == "/" || source.text == "**") {', 1),
        ('|| source.text == "<" || source.text == "<="', 2),
        ('|| source.text == ">" || source.text == ">="', 2),
        ('|| source.text == "**") {', 1),
    ),
    # SV container predicate (sv::ExpressionKind)
    "src/elaboration/lowerer_hir_container.cpp": (
        ('|| source.text == "<" || source.text == "<="', 1),
        ('|| source.text == ">" || source.text == ">=";', 1),
        ('} else if (source.text == "<") {', 1),
        ('} else if (source.text == "<=") {', 1),
        ('} else if (source.text == ">") {', 1),
        ('} else if (source.text == ">=") {', 1),
    ),
    # sv_text arms of two-armed helpers; sv::Expression context ops; SV packed update
    "src/elaboration/lowerer_hir_expression.cpp": (
        ('return operation == "&" || operation == "|"', 1),
        ('|| operation == "<" || operation == "<="', 1),
        ('|| operation == ">" || operation == ">=";', 1),
        ('&& (source.text == "+" || source.text == "-"', 2),
        ('&& (folded.text == "+" || folded.text == "-"', 1),
        ('|| folded.text == "*" || folded.text == "/"', 1),
        ('|| folded.text == "%" || folded.text == "&"', 1),
        ('|| folded.text == ">>>" || folded.text == "**")', 1),
        ('&& folded.text != "+" && folded.text != "-"', 1),
        ('&& (expression->systemverilog->text == "<"', 1),
        ('|| expression->systemverilog->text == "<="', 1),
        ('|| expression->systemverilog->text == ">"', 1),
        ('|| expression->systemverilog->text == ">=")', 1),
        ('text == "<"    ? BinaryOperator::less_signed', 1),
        (': text == "<=" ? BinaryOperator::less_equal_signed', 1),
        (': text == ">"  ? BinaryOperator::greater_signed', 1),
        ('if (operation == "+") {', 2),
        ('} else if (operation == "-") {', 2),
        ('} else if (operation == "*") {', 2),
        ('} else if (operation == "/") {', 2),
        ('} else if (operation == "&") {', 1),
    ),
    # sv::Expression arithmetic / SV container key predicate
    "src/elaboration/lowerer_hir_statement.cpp": (
        ('&& (text == "+" || text == "-" || text == "*"', 1),
        ('|| text == "**" || text == "<<"', 1),
        ('&& (text == "-" || text == "~"))) {', 1),
        ('|| key_expression.text == "<"', 1),
        ('|| key_expression.text == "<="', 1),
        ('|| key_expression.text == ">"', 1),
        ('|| key_expression.text == ">=";', 1),
        ('} else if (key_expression.text == "<") {', 1),
        ('} else if (key_expression.text == "<=") {', 1),
        ('} else if (key_expression.text == ">") {', 1),
        ('} else if (key_expression.text == ">=") {', 1),
    ),
    # SV fold_unary/fold_integers (VHDL folds by fold_vhdl_* on stored operation)
    "src/semantic/compiled_design_normalization.cpp": (
        ('if (operation == "+") {', 2),
        ('if (operation == "-") {', 1),
        ('} else if (operation == "-") {', 1),
        ('} else if (operation == "*") {', 1),
        ('} else if (operation == "/") {', 1),
        ('} else if (operation == "<") {', 1),
        ('} else if (operation == "<=") {', 1),
        ('} else if (operation == ">") {', 1),
        ('} else if (operation == ">=") {', 1),
    ),
    # SV package export *::*
    "src/semantic/compiled_design_resolver.cpp": (
        ('if ((exported.package.spelling == "*" && exported.member)', 1),
        ('if ((exported.package.spelling != "*"', 1),
    ),
    # SV evaluate_unary/evaluate_binary/sv::Expression width/sign; 19136 SV .* port
    "src/semantic/compiled_design_specialization.cpp": (
        ('|| view->systemverilog->text != "*"', 1),
        ('if (operation.empty() || operation == "+") {', 1),
        ('if (operation == "-") {', 2),
        ('if (operation == "+") {', 1),
        ('if (operation == "*") {', 1),
        ('if (operation == "/") {', 1),
        ('if (operation == "<") {', 1),
        ('if (operation == "<=") {', 1),
        ('if (operation == ">") {', 1),
        ('if (operation == ">=") {', 1),
        ('if (operation == "&") {', 1),
        ('if (operation == "**") {', 1),
        ('if (operation != "==" && operation != "!=" && operation != "<"', 1),
        ('&& operation != "<=" && operation != ">" && operation != ">=") {', 1),
        ('&& (record.text == "-" || record.text == "+")) {', 2),
        ('|| unary->systemverilog->text != "-"', 1),
        ('&& *actual.formal == "*";', 1),
    ),
}

EXEMPT_SITES: dict[str, tuple[tuple[str, int, str, str], ...]] = {
    "src/elaboration/lowerer_hir_process.cpp": (
        ('if (sensitivity.signal == "*") {', 2, "a", "not an operator symbol (sentinel/wildcard)"),
    ),
    "src/elaboration/lowerer_hir_statement.cpp": (
        ('&& sensitivities.front().signal == "*") {', 1, "a", "not an operator symbol (sentinel/wildcard)"),
    ),
    "src/semantic/compiled_design_vhdl_analysis.cpp": (
        ('static constexpr std::string_view words[] { "and", "or", "nand", "nor", "xor",', 1, "a", "word operator list (15.10 reserved words)"),
        ('"xnor", "not", "abs", "mod", "rem", "sll", "srl", "sla", "sra", "rol", "ror" };', 1, "a", "word operator list (15.10 reserved words)"),
    ),
    "src/semantic/compiled_design_vhdl_analysis_regions.cpp": (
        ('add({ "=", "/=", "deallocate" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "=", "/=" });', 2, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "=", "/=", "<", "<=", ">", ">=", "+", "-", "*", "/", "abs",', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('"**", "mod", "rem" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "=", "/=", "<", "<=", ">", ">=", "+", "-", "*", "/", "abs" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "mod", "rem" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "=", "/=", "<", "<=", ">", ">=" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "?=", "?/=", "?<", "?<=", "?>", "?>=" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "<", "<=", ">", ">=", "&" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "and", "or", "nand", "nor", "xor", "not" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "xnor", "sll", "srl", "sla", "sra", "rol", "ror" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('add({ "?=", "?/=" });', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
        ('for (const std::string_view designator : { "=", "/=", "&", "<", "<=", ">",', 1, "a", "implicit-operation designator (5.x implicit declarations)"),
    ),
    "src/semantic/vhdl_hir.cpp": (
        ('"and", "or", "nand", "nor", "xor", "xnor", "not", "abs", "mod",', 1, "a", "word operator list (15.10 reserved words)"),
        ('"rem", "sll", "srl", "sla", "sra", "rol", "ror",', 1, "a", "word operator list (15.10 reserved words)"),
    ),
    "src/app/application_sdf_control.cpp": (
        ('&& (revision.root == input.root || input.root == "*" || nested)', 1, "a", "not an operator symbol (sentinel/wildcard)"),
    ),
    "src/app/application_sdf_session.cpp": (
        ('if (input.root != "*" && instance != input.root', 1, "a", "not an operator symbol (sentinel/wildcard)"),
        ('const auto relative = input.root != "*"', 1, "a", "not an operator symbol (sentinel/wildcard)"),
        ('scope_request.selection = input.root == "*"', 1, "a", "not an operator symbol (sentinel/wildcard)"),
    ),
    "src/app/application_sdf_vital_generics.cpp": (
        ('if (input.root != "*" && instance != input.root', 1, "a", "not an operator symbol (sentinel/wildcard)"),
        ('const auto relative = input.root != "*"', 1, "a", "not an operator symbol (sentinel/wildcard)"),
        ('scope_request.selection = input.root == "*"', 1, "a", "not an operator symbol (sentinel/wildcard)"),
    ),
    "src/app/application_vhdl_executable_hir.cpp": (
        ('if (!output.expression && !input.signal.empty() && input.signal != "*"', 1, "a", "not an operator symbol (sentinel/wildcard)"),
    ),
    "src/app/application_vhdl_psl.cpp": (
        ('&& tokens[index + 1U] == "-"', 1, "a", "PSL token (IEEE 1850 VHDL flavor)"),
        ('&& tokens[index + 2U] == ">") {', 2, "a", "PSL token (IEEE 1850 VHDL flavor)"),
        ('|| tokens[index - 1U] == "<") {', 1, "a", "PSL token (IEEE 1850 VHDL flavor)"),
        ('if (index + 1U < tokens.size() && tokens[index] == "-"', 1, "a", "PSL token (IEEE 1850 VHDL flavor)"),
        ('&& tokens[index + 1U] == ">") {', 1, "a", "PSL token (IEEE 1850 VHDL flavor)"),
        ('if (tokens[index + 1U] == "*") {', 1, "a", "PSL token (IEEE 1850 VHDL flavor)"),
        ('if (tokens[index + 1U] == "=") {', 1, "a", "PSL token (IEEE 1850 VHDL flavor)"),
        ('if (index + 3U < right && tokens[index + 1U] == "-"', 1, "a", "PSL token (IEEE 1850 VHDL flavor)"),
        ('if (tokens.front() == "not") {', 1, "a", "PSL token (IEEE 1850 VHDL flavor)"),
    ),
}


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
CEILINGS: dict[str, int] = {}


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


def scan_file(path: Path) -> list[tuple[int, str, int]]:
    """Every line with a hit: (line number, trimmed text, hits on it)."""
    try:
        text = path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return []
    hits: list[tuple[int, str, int]] = []
    for n, line in enumerate(strip_comments(text), 1):
        count = count_line(line)
        if count:
            hits.append((n, line.strip(), count))
    return hits


def classify(rel: str, hits: list[tuple[int, str, int]],
             stale: list[str]) -> list[tuple[int, str, int, str]]:
    """Each hit line with its exemption ("" when counted): "sv" for an
    SV_ARM_SITES line, "(<class>) <reason>" for an EXEMPT_SITES line, up to
    each entry's count of lines."""
    budget: dict[str, list] = {}
    for text, count in SV_ARM_SITES.get(rel, ()):
        budget[text] = [count, "sv"]
    for text, count, cls, reason in EXEMPT_SITES.get(rel, ()):
        budget[text] = [count, f"({cls}) {reason}"]
    out = []
    for n, text, count in hits:
        entry = budget.get(text)
        if entry and entry[0] > 0:
            entry[0] -= 1
            out.append((n, text, count, entry[1]))
        else:
            out.append((n, text, count, ""))
    for text, (left, _) in budget.items():
        if left > 0:
            stale.append(f"{rel}: {left} unmatched table line(s): {text}")
    return out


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
    ap.add_argument("--sites", action="store_true", help="list every counted hit")
    ap.add_argument("--all-sites", action="store_true",
                    help="list every hit, with its exemption")
    ap.add_argument("--uncounted", action="store_true",
                    help="print the operator spellings this check cannot count")
    args = ap.parse_args()
    if args.uncounted:
        for line in NOT_COUNTED:
            print(f"- {line}")
        return 0
    root = Path(args.root)

    counts: dict[str, int] = {}
    stale: list[str] = []
    scanned: set[str] = set()
    for path in candidate_files(root):
        rel = path.relative_to(root).as_posix()
        scanned.add(rel)
        lines = classify(rel, scan_file(path), stale)
        counted = sum(count for _, _, count, exempt in lines if not exempt)
        if counted:
            counts[rel] = counted
        for n, text, _, exempt in lines:
            if args.all_sites:
                print(f"{rel}:{n}: [{exempt or 'counted'}] {text[:160]}")
            elif args.sites and not exempt:
                print(f"{rel}:{n}: {text[:160]}")
    for rel in sorted(set(SV_ARM_SITES) | set(EXEMPT_SITES)):
        if rel not in scanned:
            stale.append(f"{rel}: table entry for a file that is not scanned")

    if args.update:
        print("CEILINGS: dict[str, int] = {")
        for rel in sorted(counts):
            print(f'    "{rel}": {counts[rel]},')
        print("}")
        return 0
    if args.sites or args.all_sites:
        return 0

    for line in stale:
        print(f"check_vhdl_operator_spellings: stale: {line}", file=sys.stderr)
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
