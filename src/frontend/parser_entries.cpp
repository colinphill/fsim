// SPDX-License-Identifier: Apache-2.0
// The public parser entry points of the design model: each calls the parser
// library (parser_library.hpp), loaded from beside this library on the first
// call, so only a command that reads source text maps the parsers.

#include "parser_library.hpp"

#include "fsim/platform/dynamic_library.hpp"

#include <stdexcept>
#include <string>
#include <utility>

#if !defined(FSIM_PARSER_MODULE) && !defined(FSIM_PARSER_STATIC)
#error "FSIM_PARSER_MODULE names the parser library"
#endif

namespace fsim::frontend {
namespace {

const ParserEntriesV1& parsers()
{
#if defined(FSIM_PARSER_STATIC)
    // A static build of model and parsers together (the fuzz subject).
    return *fsim_parser_entries_v1();
#else
    static const ParserEntriesV1* const entries = [] {
        static constexpr char anchor { };
        std::string error;
        auto* const symbol = platform::DynamicLibrary::open_beside(
            &anchor, FSIM_PARSER_MODULE, "fsim_parser_entries_v1", error);
        if (symbol == nullptr) {
            throw std::runtime_error { "cannot load the parsers: " + error };
        }
        // The loader's symbol address is the entry's (dlsym/GetProcAddress).
        const auto entry = reinterpret_cast<decltype(&fsim_parser_entries_v1)>(symbol);
        return entry();
    }();
    return *entries;
#endif
}

} // namespace

ParseResult parse(SourceText source, Language language, VhdlStandard vhdl_standard)
{
    return parsers().parse(std::move(source), language, vhdl_standard);
}

ParseResult parse_vhdl(SourceText source, VhdlStandard vhdl_standard,
    const VhdlConditionalIdentifiers& identifiers)
{
    return parsers().parse_vhdl(std::move(source), vhdl_standard, identifiers);
}

ParseResult parse_verilog(LexResult lexed, StandardRevision standard_revision,
    std::string_view compatibility_profile,
    SystemVerilogPackageMemberLookup package_member_lookup,
    SystemVerilogPackageAssertionLookup package_assertion_lookup)
{
    return parsers().parse_verilog(std::move(lexed), standard_revision,
        compatibility_profile, std::move(package_member_lookup),
        std::move(package_assertion_lookup));
}

LexResult lex(SourceText source, Language language, VhdlStandard vhdl_standard)
{
    return parsers().lex(std::move(source), language, vhdl_standard);
}

PreprocessResult preprocess_verilog_file(const std::filesystem::path& path,
    Language language, const PreprocessorOptions& options)
{
    return parsers().preprocess_verilog_file(path, language, options);
}

PreprocessCompilationUnitResult preprocess_verilog_compilation_unit(
    const std::vector<std::filesystem::path>& paths, Language language,
    const PreprocessorOptions& options)
{
    return parsers().preprocess_verilog_compilation_unit(paths, language, options);
}

void record_uvm_library_roles(DesignUnit& package)
{
    parsers().record_uvm_library_roles(package);
}

bool resolve_systemverilog_classes(
    ParsedDesign& design, std::vector<Diagnostic>& diagnostics)
{
    return parsers().resolve_systemverilog_classes(design, diagnostics);
}

bool resolve_systemverilog_covergroups(
    ParsedDesign& design, std::vector<Diagnostic>& diagnostics)
{
    return parsers().resolve_systemverilog_covergroups(design, diagnostics);
}

bool validate_systemverilog_class_inheritance(
    const ParsedDesign& design, std::vector<Diagnostic>& diagnostics)
{
    return parsers().validate_systemverilog_class_inheritance(design, diagnostics);
}

std::optional<Statement> uvm_run_test_statement(const SourceSpan& call,
    std::optional<Expression> test_name, const UvmRunTestNames& names,
    StandardRevision standard_revision, std::string& diagnostic)
{
    return parsers().uvm_run_test_statement(
        call, std::move(test_name), names, standard_revision, diagnostic);
}

} // namespace fsim::frontend
