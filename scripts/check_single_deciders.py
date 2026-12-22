#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Ratchet for facts decided in more than one place.

Owner rule 2026-12-20 (CLAUDE.md, "One source of truth"): each fact is
computed by one function or table and every consumer asks it. The audit of
that date (one-source-of-truth audit, 14 findings) found facts decided by
many paths. Until each fact has its single owner, this script counts the
fingerprints of a decider per file under src/ and include/fsim/, and the
counts may only go down:

  definition   a function definition starting a line whose name marks it as
               deciding the fact (FACTS: VHDL index ranges and shapes,
               SystemVerilog layout, constant folding, type tests); bodies
               written inside a class definition are not counted;
  raw          a raw use that re-implements a rule (RAW: reads of
               RangeKind::array_index, CompiledDesignResolver constructions
               and resolve_systemverilog calls in elaboration, verify-mode
               branches);
  clause       a file whose comments cite a standard clause whose rule should
               have one implementation (CLAUSES).

A fact's OWNER file, once it exists, is not counted: the owner is where the
fact is decided. Every count must equal its ceiling: a file over it, a file
with no ceiling and a hit, and a file under it (a deleted site leaves no
slack for a new one) all fail (exit 1). --update rewrites CEILINGS in place
but only lowers them; it refuses while any count is over. Raising a ceiling
is a hand edit, reviewed with its reason in the commit. --sites lists every
hit; --report prints the totals per fact (reported after each push).

Usage: check_single_deciders.py [--root DIR] [--update] [--sites] [--report]
                                [--self-test]
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_elaboration_text_matching import strip_comments  # noqa: E402

SCAN_DIRS = ("src", "include/fsim")
SCAN_SUFFIXES = (".cpp", ".hpp", ".h", ".inc")

# fact -> (name pattern of a deciding function, owner file or None)
FACTS: dict[str, tuple[re.Pattern[str], str | None]] = {
    "vhdl-range": (re.compile(
        r"^(?:hir_vhdl_\w*(?:range|bounds|shape|left_of|index_base)\w*"
        r"|hir_expression(?:_direct)?_range)$"), None),
    "sv-layout": (re.compile(
        r"(?:type_(?:bit_)?width|member_(?:offset|lsb)|four_state"
        r"|type_signed|array_query|range_bound)"), None),
    "constant-eval": (re.compile(
        r"(?:static_integer|constant_integer|^fold_|_fold_)"), None),
    "type-test": (re.compile(
        r"(?:root_type|types?_(?:match|equivalent|compatible)|assignable)"),
        None),
}

# fact -> (pattern of a raw use, directories counted, owner file or None)
RAW: dict[str, tuple[re.Pattern[str], tuple[str, ...], str | None]] = {
    "range-kind-read": (re.compile(r"\bRangeKind::array_index\b"),
                        ("src", "include/fsim"), None),
    "sv-resolver": (re.compile(
        r"\bCompiledDesignResolver\s*[{(]|\bresolve_systemverilog\w*\s*\("),
        ("src/elaboration",), None),
    "verify-branch": (re.compile(r"\blookup_verify_enabled\s*\("),
                      ("src/elaboration",), None),
}

# clause -> owner file or None; a file counts once per clause it cites.
CLAUSES: dict[str, str | None] = {
    "9.2.5": None,      # VHDL adding operators: "&" result bounds
    "9.3.3.3": None,    # VHDL array aggregates: bounds of the result
    "4.2.2.2": None,    # VHDL constant and variable class formals
}
_CLAUSE_CITE = r"(?<![\d.]){}(?![\d])"

_DEFINITION = re.compile(
    r"^(?:template\s*<[^;{}]*>\s*)?"
    r"(?:(?:static|inline|constexpr|virtual|explicit|\[\[\w+\]\])\s+)*"
    r"[\w:<>,\s\*&]*?[\s\*&]"
    r"(?:[A-Za-z_]\w*::)*(?P<name>[A-Za-z_]\w*)\s*\(", re.M)

# file -> {key: ceiling}; key is "def:FACT", "raw:FACT" or "clause:N".
CEILINGS: dict[str, dict[str, int]] = {
    "include/fsim/runtime/simir.hpp": {"clause:9.2.5": 1},
    "include/fsim/runtime/simir_operations_extended.hpp": {"clause:4.2.2.2": 1},
    "include/fsim/runtime/simir_vital.hpp": {"clause:4.2.2.2": 1},
    "include/fsim/semantic/compiled_design.hpp": {"def:type-test": 1},
    "include/fsim/semantic/compiled_design_specialization.hpp": {"clause:4.2.2.2": 1},
    "include/fsim/semantic/systemverilog_type_state.hpp": {"def:sv-layout": 2},
    "include/fsim/semantic/vhdl_intrinsic_signatures.hpp": {"clause:4.2.2.2": 1},
    "include/fsim/support/systemverilog_builtin_type.hpp": {"def:sv-layout": 1},
    "include/fsim/support/vhdl_operator.hpp": {"clause:9.2.5": 1},
    "include/fsim/support/vhdl_reflection_declarations.hpp": {"clause:9.2.5": 1},
    "src/app/application_class_hir_execution.cpp": {"def:sv-layout": 3, "def:type-test": 2},
    "src/app/application_design_artifact_codec_internal.hpp": {"raw:range-kind-read": 1},
    "src/app/application_vhdl_hir_projection.cpp": {"def:constant-eval": 1, "raw:range-kind-read": 4},
    "src/app/application_vhdl_hir_types.cpp": {"raw:range-kind-read": 3},
    "src/app/application_vpi_statements.cpp": {"def:sv-layout": 2},
    "src/compiler/static_kernel_codegen.cpp": {"def:constant-eval": 1},
    "src/elaboration/dpi_c_type.cpp": {"def:sv-layout": 1},
    "src/elaboration/elaborated_design.cpp": {"raw:verify-branch": 1},
    "src/elaboration/elaboration_constants.cpp": {"raw:verify-branch": 2},
    "src/elaboration/elaboration_vhdl_configuration_hir.cpp": {"clause:9.2.5": 1, "def:constant-eval": 2, "def:sv-layout": 1, "raw:range-kind-read": 1},
    "src/elaboration/elaborator_internal.hpp": {"def:sv-layout": 1, "raw:range-kind-read": 1},
    "src/elaboration/hierarchy_builder.cpp": {"raw:sv-resolver": 4, "raw:verify-branch": 3},
    "src/elaboration/hierarchy_builder_internal.hpp": {"raw:verify-branch": 2},
    "src/elaboration/hierarchy_coverage_monitors.cpp": {"raw:verify-branch": 2},
    "src/elaboration/hierarchy_packages.cpp": {"clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:sv-layout": 1, "def:type-test": 1, "raw:range-kind-read": 39, "raw:sv-resolver": 75, "raw:verify-branch": 21},
    "src/elaboration/hierarchy_resolution.cpp": {"raw:sv-resolver": 2, "raw:verify-branch": 1},
    "src/elaboration/hierarchy_specify.cpp": {"raw:sv-resolver": 3},
    "src/elaboration/hierarchy_sv_constant_evaluator.cpp": {"def:sv-layout": 3, "raw:sv-resolver": 34, "raw:verify-branch": 2},
    "src/elaboration/hierarchy_sv_declarations.cpp": {"raw:verify-branch": 1},
    "src/elaboration/hierarchy_sv_interface_ports.cpp": {"raw:verify-branch": 4},
    "src/elaboration/hierarchy_sv_parameters.cpp": {"raw:sv-resolver": 4, "raw:verify-branch": 1},
    "src/elaboration/hierarchy_sv_ports.cpp": {"raw:sv-resolver": 1, "raw:verify-branch": 6},
    "src/elaboration/hierarchy_sv_type_layout.cpp": {"def:sv-layout": 1, "raw:sv-resolver": 4},
    "src/elaboration/hierarchy_systemc.cpp": {"raw:verify-branch": 1},
    "src/elaboration/hierarchy_vhdl_elaboration_evaluation.cpp": {"raw:range-kind-read": 1},
    "src/elaboration/hierarchy_vhdl_resolution.cpp": {"raw:verify-branch": 1},
    "src/elaboration/lowerer_body_cache.cpp": {"raw:verify-branch": 1},
    "src/elaboration/lowerer_hir_callable.cpp": {"clause:4.2.2.2": 1, "clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:constant-eval": 1, "def:sv-layout": 1, "def:vhdl-range": 17, "raw:range-kind-read": 24, "raw:sv-resolver": 41, "raw:verify-branch": 31},
    "src/elaboration/lowerer_hir_capability.cpp": {"clause:4.2.2.2": 1, "clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:constant-eval": 6, "def:sv-layout": 9, "def:type-test": 1, "def:vhdl-range": 25, "raw:range-kind-read": 93, "raw:sv-resolver": 24, "raw:verify-branch": 55},
    "src/elaboration/lowerer_hir_container.cpp": {"raw:sv-resolver": 3, "raw:verify-branch": 2},
    "src/elaboration/lowerer_hir_expression.cpp": {"clause:4.2.2.2": 1, "clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:constant-eval": 2, "def:sv-layout": 4, "def:vhdl-range": 14, "raw:range-kind-read": 39, "raw:sv-resolver": 3, "raw:verify-branch": 18},
    "src/elaboration/lowerer_hir_file.cpp": {"clause:4.2.2.2": 1, "raw:range-kind-read": 1, "raw:verify-branch": 2},
    "src/elaboration/lowerer_hir_file_image.cpp": {"clause:9.3.3.3": 1, "raw:range-kind-read": 1},
    "src/elaboration/lowerer_hir_let.cpp": {"raw:sv-resolver": 1},
    "src/elaboration/lowerer_hir_process.cpp": {"clause:4.2.2.2": 1, "def:vhdl-range": 3, "raw:range-kind-read": 10, "raw:sv-resolver": 3, "raw:verify-branch": 3},
    "src/elaboration/lowerer_hir_shared_subprogram.cpp": {"clause:4.2.2.2": 1, "def:constant-eval": 2},
    "src/elaboration/lowerer_hir_statement.cpp": {"clause:4.2.2.2": 1, "clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:constant-eval": 5, "def:sv-layout": 1, "def:vhdl-range": 7, "raw:range-kind-read": 23, "raw:sv-resolver": 12, "raw:verify-branch": 10},
    "src/elaboration/lowerer_hir_synchronization.cpp": {"raw:sv-resolver": 3},
    "src/elaboration/lowerer_hir_value_path.cpp": {"raw:sv-resolver": 1, "raw:verify-branch": 1},
    "src/elaboration/lowerer_hir_vhdl_access.cpp": {"clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:constant-eval": 1, "def:sv-layout": 1, "def:vhdl-range": 9, "raw:range-kind-read": 23, "raw:verify-branch": 1},
    "src/elaboration/lowerer_hir_vhdl_fixed.cpp": {"clause:4.2.2.2": 1, "def:vhdl-range": 6, "raw:range-kind-read": 3},
    "src/elaboration/lowerer_hir_vhdl_float.cpp": {"def:constant-eval": 2, "def:vhdl-range": 1, "raw:range-kind-read": 1},
    "src/elaboration/lowerer_hir_vhdl_shape.cpp": {"clause:4.2.2.2": 1, "clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:vhdl-range": 8, "raw:range-kind-read": 16, "raw:verify-branch": 3},
    "src/elaboration/lowerer_hir_vhdl_shaped.cpp": {"clause:4.2.2.2": 1, "clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:vhdl-range": 64, "raw:range-kind-read": 16, "raw:verify-branch": 1},
    "src/elaboration/lowerer_hir_vhdl_shaped_record.cpp": {"clause:4.2.2.2": 1, "clause:9.3.3.3": 1, "def:vhdl-range": 10, "raw:range-kind-read": 3, "raw:verify-branch": 2},
    "src/elaboration/lowerer_hir_vhdl_shaped_result.cpp": {"def:vhdl-range": 2},
    "src/elaboration/lowerer_hir_vhdl_special.cpp": {"clause:9.3.3.3": 1, "raw:range-kind-read": 1, "raw:sv-resolver": 1, "raw:verify-branch": 10},
    "src/elaboration/lowerer_hir_vhdl_synopsys_misc.cpp": {"raw:range-kind-read": 1},
    "src/elaboration/lowerer_hir_vhdl_vital.cpp": {"clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:vhdl-range": 1, "raw:verify-branch": 1},
    "src/elaboration/lowerer_hir_vhdl_vital_state.cpp": {"raw:verify-branch": 1},
    "src/elaboration/lowerer_hir_vhdl_vital_timing.cpp": {"clause:4.2.2.2": 1},
    "src/elaboration/lowerer_internal.hpp": {"clause:4.2.2.2": 1, "clause:9.2.5": 1, "clause:9.3.3.3": 1, "raw:verify-branch": 1},
    "src/elaboration/systemverilog_template_bindings.hpp": {"raw:sv-resolver": 1},
    "src/elaboration/vhdl_analysis_rules_choice.cpp": {"clause:9.3.3.3": 1, "raw:range-kind-read": 2},
    "src/elaboration/vhdl_hir_type_validation.cpp": {"clause:4.2.2.2": 1, "clause:9.3.3.3": 1, "def:constant-eval": 1, "def:sv-layout": 2, "def:type-test": 3, "raw:range-kind-read": 15, "raw:sv-resolver": 29, "raw:verify-branch": 4},
    "src/frontend/class_expression_resolution_calls.cpp": {"def:type-test": 1},
    "src/frontend/class_expression_resolution_core.cpp": {"def:type-test": 1},
    "src/frontend/common.cpp": {"def:type-test": 2},
    "src/frontend/verilog_parser_coverage.cpp": {"def:constant-eval": 1},
    "src/runtime/acc_handle.cpp": {"def:type-test": 1},
    "src/runtime/acc_timing.cpp": {"def:type-test": 1},
    "src/runtime/fst_reader.cpp": {"def:type-test": 1},
    "src/runtime/fst_value_encoder.cpp": {"def:sv-layout": 1},
    "src/runtime/simir_container_algorithms.cpp": {"def:constant-eval": 1},
    "src/runtime/simir_containers_shaped.cpp": {"clause:9.2.5": 1},
    "src/runtime/simir_process_program.cpp": {"clause:4.2.2.2": 1},
    "src/runtime/simir_static_kernel_analysis.cpp": {"clause:4.2.2.2": 1},
    "src/runtime/simir_static_kernel_behavioral.cpp": {"clause:4.2.2.2": 1},
    "src/runtime/simir_static_kernel_compiled.cpp": {"clause:4.2.2.2": 1},
    "src/runtime/simir_static_kernel_native.hpp": {"clause:4.2.2.2": 1},
    "src/runtime/uvm_sequence.cpp": {"def:type-test": 1},
    "src/runtime/uvm_tlm1_execution.cpp": {"def:type-test": 1},
    "src/semantic/compiled_design_normalization.cpp": {"clause:4.2.2.2": 1, "clause:9.2.5": 1, "def:constant-eval": 7},
    "src/semantic/compiled_design_class_scope_ranges.cpp": {"def:constant-eval": 1},
    "src/semantic/compiled_design_resolver.cpp": {"clause:4.2.2.2": 1, "clause:9.3.3.3": 1, "raw:range-kind-read": 11},
    "src/semantic/compiled_design_specialization.cpp": {"clause:4.2.2.2": 1, "clause:9.2.5": 1, "clause:9.3.3.3": 1, "def:sv-layout": 3, "raw:range-kind-read": 30},
    "src/semantic/compiled_design_vhdl_analysis.cpp": {"clause:4.2.2.2": 1, "raw:range-kind-read": 9},
    "src/semantic/compiled_design_vhdl_analysis_lookup.cpp": {"def:type-test": 1},
    "src/semantic/compiled_design_vhdl_analysis_walk.cpp": {"clause:9.3.3.3": 1},
    "src/semantic/compiled_design_vhdl_object_subtype.cpp": {"raw:range-kind-read": 4},
    "src/semantic/compiled_design_vhdl_typing.cpp": {"clause:4.2.2.2": 1, "clause:9.3.3.3": 1, "def:sv-layout": 1, "raw:range-kind-read": 1},
    "src/semantic/compiled_design_vhdl_typing_operations.cpp": {"clause:9.2.5": 1},
    "src/semantic/systemverilog_class_specialization.cpp": {"def:constant-eval": 2},
    "src/semantic/systemverilog_type_descriptor.cpp": {"def:type-test": 1},
    "src/semantic/vhdl_hir.cpp": {"raw:range-kind-read": 1},
}


def matching_paren(text: str, start: int) -> int:
    depth = 0
    for index in range(start, len(text)):
        if text[index] == "(":
            depth += 1
        elif text[index] == ")":
            depth -= 1
            if depth == 0:
                return index
    return -1


def definitions(code: str) -> list[tuple[int, str]]:
    """Function definitions at the start of a line: name and line."""
    found = []
    for match in _DEFINITION.finditer(code):
        name = match.group("name")
        if name in ("if", "for", "while", "switch", "return", "sizeof",
                    "catch", "decltype", "alignof", "static_assert"):
            continue
        close = matching_paren(code, match.end() - 1)
        if close < 0:
            continue
        rest = re.match(r"[^;{}]*", code[close + 1:])
        after = close + 1 + (rest.end() if rest else 0)
        if after < len(code) and code[after] == "{":
            found.append((code.count("\n", 0, match.start("name")) + 1, name))
    return found


def count_file(relative: str, text: str) -> tuple[dict[str, int],
                                                  list[tuple[str, int, str]]]:
    code = strip_comments(text)
    counts: dict[str, int] = {}
    sites: list[tuple[str, int, str]] = []
    for line, name in definitions(code):
        for fact, (pattern, owner) in FACTS.items():
            if owner != relative and pattern.search(name):
                key = "def:" + fact
                counts[key] = counts.get(key, 0) + 1
                sites.append((key, line, name))
    for fact, (pattern, directories, owner) in RAW.items():
        if owner == relative or not any(
                relative.startswith(d + "/") for d in directories):
            continue
        for match in pattern.finditer(code):
            key = "raw:" + fact
            counts[key] = counts.get(key, 0) + 1
            sites.append((key, code.count("\n", 0, match.start()) + 1,
                          match.group(0)))
    comments = _comment_text(text)
    for clause, owner in CLAUSES.items():
        if owner == relative:
            continue
        if re.search(_CLAUSE_CITE.format(re.escape(clause)), comments):
            key = "clause:" + clause
            counts[key] = 1
            sites.append((key, 0, clause))
    return counts, sites


def _comment_text(text: str) -> str:
    return "\n".join(re.findall(r"//[^\n]*|/\*.*?\*/", text, re.S))


def scan(root: Path) -> dict[str, tuple[dict[str, int],
                                        list[tuple[str, int, str]]]]:
    result = {}
    for directory in SCAN_DIRS:
        for path in sorted((root / directory).rglob("*")):
            if not path.is_file() or not path.name.endswith(SCAN_SUFFIXES):
                continue
            relative = path.relative_to(root).as_posix()
            counts, sites = count_file(
                relative, path.read_text(encoding="utf-8", errors="replace"))
            if counts:
                result[relative] = (counts, sites)
    return result


def problems(found: dict[str, dict[str, int]],
             ceilings: dict[str, dict[str, int]]) -> list[str]:
    out = []
    for relative in sorted(set(found) | set(ceilings)):
        have = found.get(relative, {})
        allowed = ceilings.get(relative, {})
        for key in sorted(set(have) | set(allowed)):
            count, ceiling = have.get(key, 0), allowed.get(key, 0)
            if count > ceiling:
                out.append(f"{relative}: {key} {count}, over its ceiling "
                           f"{ceiling}: ask the fact's existing decider "
                           "instead of adding another")
            elif count < ceiling:
                out.append(f"{relative}: {key} {count}, under its ceiling "
                           f"{ceiling}: run --update to lower it")
    return out


def rewrite(script: Path, ceilings: dict[str, dict[str, int]]) -> None:
    text = script.read_text(encoding="utf-8")
    body = "".join(
        f'    "{name}": {{'
        + ", ".join(f'"{k}": {v}' for k, v in sorted(keys.items()))
        + "},\n"
        for name, keys in sorted(ceilings.items()) if keys)
    text = re.sub(r"CEILINGS: dict\[str, dict\[str, int\]\] = \{\n.*?\n?\}\n",
                  "CEILINGS: dict[str, dict[str, int]] = {\n" + body + "}\n",
                  text, count=1, flags=re.S)
    script.write_text(text, encoding="utf-8")


def totals(found: dict[str, dict[str, int]]) -> dict[str, tuple[int, int]]:
    out: dict[str, tuple[int, int]] = {}
    for counts in found.values():
        for key, count in counts.items():
            total, files = out.get(key, (0, 0))
            out[key] = (total + count, files + 1)
    return out


def self_test() -> int:
    sample = (
        "// IEEE 1076-2019 9.2.5 gives the bounds\n"
        "std::optional<Range> Lowerer::hir_vhdl_open_array_range(\n"
        "    const Expression& e) const\n{\n"
        "    if (x) { return RangeKind::array_index; }\n}\n"
        "bool hir_vhdl_shape(int a);\n"
        "static int fold_add(int a, int b) { return a + b; }\n"
        "int types_match(int a) { return lookup_verify_enabled() ? 1 : 0; }\n"
        "void g() { CompiledDesignResolver {d, u}.resolve_systemverilog(n); }\n"
        "/* 9.3.3.3 */ int unrelated(int a) { return a; }\n")
    counts, _ = count_file("src/elaboration/sample.cpp", sample)
    expected = {"def:vhdl-range": 1, "def:constant-eval": 1,
                "def:type-test": 1, "raw:range-kind-read": 1,
                "raw:sv-resolver": 2, "raw:verify-branch": 1,
                "clause:9.2.5": 1, "clause:9.3.3.3": 1}
    failed = 0
    if counts != expected:
        failed += 1
        print(f"self-test counts: {counts} != {expected}")
    outside, _ = count_file("src/runtime/sample.cpp", sample)
    if "raw:sv-resolver" in outside or outside.get("raw:range-kind-read") != 1:
        failed += 1
        print(f"self-test directory limits: {outside}")
    ceilings = {"src/a.cpp": {"def:vhdl-range": 2}}
    cases = [({"src/a.cpp": {"def:vhdl-range": 3}}, "over its ceiling"),
             ({"src/a.cpp": {"def:vhdl-range": 1}}, "under its ceiling"),
             ({"src/a.cpp": {"def:vhdl-range": 2}}, None),
             ({"src/a.cpp": {"def:vhdl-range": 2},
               "src/b.cpp": {"raw:verify-branch": 1}}, "over its ceiling")]
    for found, expected_text in cases:
        out = problems(found, ceilings)
        ok = (not out) if expected_text is None else (
            len(out) == 1 and expected_text in out[0])
        if not ok:
            failed += 1
            print(f"self-test failed for {found}: {out}")
    print("self-test " + ("failed" if failed else "passed"))
    return 1 if failed else 0


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", default=Path(__file__).resolve().parents[1],
                        type=Path)
    parser.add_argument("--update", action="store_true")
    parser.add_argument("--sites", action="store_true")
    parser.add_argument("--report", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    arguments = parser.parse_args()
    if arguments.self_test:
        return self_test()
    scanned = scan(arguments.root)
    found = {name: counts for name, (counts, _) in scanned.items()}
    if arguments.update:
        over = [p for p in problems(found, CEILINGS) if "over its" in p]
        if over and CEILINGS:
            print("refusing to update while over:\n  " + "\n  ".join(over))
            return 1
        rewrite(Path(__file__).resolve(), found if not CEILINGS else {
            name: {k: min(v, CEILINGS.get(name, {}).get(k, v))
                   for k, v in counts.items()}
            for name, counts in found.items()})
        print(f"{len(found)} files with deciders recorded")
        return 0
    if arguments.sites:
        for name, (_, sites) in sorted(scanned.items()):
            for key, line, what in sites:
                print(f"{name}:{line}: {key} {what}")
    if arguments.report:
        for key, (total, files) in sorted(totals(found).items()):
            print(f"{key:28s} {total:6d} in {files} files")
    out = problems(found, CEILINGS)
    for line in out:
        print(line)
    print(f"single deciders: {sum(sum(c.values()) for c in found.values())} "
          f"sites in {len(found)} files"
          + ("" if not out else f"; {len(out)} problems"))
    return 1 if out else 0


if __name__ == "__main__":
    sys.exit(main())
