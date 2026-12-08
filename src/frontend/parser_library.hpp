// SPDX-License-Identifier: Apache-2.0
#pragma once

// The parsers (libfsim_parser), loaded on demand. The design model
// (libfsim_frontend) defines the public entry points (parser.hpp, token.hpp,
// preprocessor.hpp, uvm_roles.hpp, class_resolution.hpp,
// coverage_resolution.hpp, class_inheritance.hpp) as calls through the
// entry table the parser library hands out, so a command that parses no
// source (elaborate, simulate) never maps the lexers, preprocessor or
// parsers. The parser library defines them in namespace parser_library.

#include "fsim/frontend/class_inheritance.hpp"
#include "fsim/frontend/class_resolution.hpp"
#include "fsim/frontend/coverage_resolution.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/preprocessor.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/frontend/uvm_roles.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::frontend {

namespace parser_library {

[[nodiscard]] ParseResult parse(
    SourceText source, Language language, VhdlStandard vhdl_standard);
[[nodiscard]] ParseResult parse_vhdl(SourceText source, VhdlStandard vhdl_standard,
    const VhdlConditionalIdentifiers& identifiers);
[[nodiscard]] ParseResult parse_verilog(LexResult lexed,
    StandardRevision standard_revision, std::string_view compatibility_profile,
    SystemVerilogPackageMemberLookup package_member_lookup,
    SystemVerilogPackageAssertionLookup package_assertion_lookup);
[[nodiscard]] LexResult lex(
    SourceText source, Language language, VhdlStandard vhdl_standard);
[[nodiscard]] PreprocessResult preprocess_verilog_file(
    const std::filesystem::path& path, Language language,
    const PreprocessorOptions& options);
[[nodiscard]] PreprocessCompilationUnitResult preprocess_verilog_compilation_unit(
    const std::vector<std::filesystem::path>& paths, Language language,
    const PreprocessorOptions& options);
void record_uvm_library_roles(DesignUnit& package);
[[nodiscard]] bool resolve_systemverilog_classes(
    ParsedDesign& design, std::vector<Diagnostic>& diagnostics);
[[nodiscard]] bool resolve_systemverilog_covergroups(
    ParsedDesign& design, std::vector<Diagnostic>& diagnostics);
[[nodiscard]] bool validate_systemverilog_class_inheritance(
    const ParsedDesign& design, std::vector<Diagnostic>& diagnostics);
[[nodiscard]] std::optional<Statement> uvm_run_test_statement(const SourceSpan& call,
    std::optional<Expression> test_name, const UvmRunTestNames& names,
    StandardRevision standard_revision, std::string& diagnostic);

} // namespace parser_library

/// Version 1 of the boundary between the design model and the parsers.
struct ParserEntriesV1 {
    decltype(&parser_library::parse) parse;
    decltype(&parser_library::parse_vhdl) parse_vhdl;
    decltype(&parser_library::parse_verilog) parse_verilog;
    decltype(&parser_library::lex) lex;
    decltype(&parser_library::preprocess_verilog_file) preprocess_verilog_file;
    decltype(&parser_library::preprocess_verilog_compilation_unit)
        preprocess_verilog_compilation_unit;
    decltype(&parser_library::record_uvm_library_roles) record_uvm_library_roles;
    decltype(&parser_library::resolve_systemverilog_classes)
        resolve_systemverilog_classes;
    decltype(&parser_library::resolve_systemverilog_covergroups)
        resolve_systemverilog_covergroups;
    decltype(&parser_library::validate_systemverilog_class_inheritance)
        validate_systemverilog_class_inheritance;
    decltype(&parser_library::uvm_run_test_statement) uvm_run_test_statement;
};

} // namespace fsim::frontend

extern "C" const fsim::frontend::ParserEntriesV1* fsim_parser_entries_v1();
