// SPDX-License-Identifier: Apache-2.0
// The parser library's entry table (parser_library.hpp).

#include "parser_library.hpp"

const fsim::frontend::ParserEntriesV1* fsim_parser_entries_v1()
{
    using namespace fsim::frontend::parser_library;
    static constexpr fsim::frontend::ParserEntriesV1 entries {
        &parse,
        &parse_vhdl,
        &parse_verilog,
        &lex,
        &preprocess_verilog_file,
        &preprocess_verilog_compilation_unit,
        &record_uvm_library_roles,
        &resolve_systemverilog_classes,
        &resolve_systemverilog_covergroups,
        &validate_systemverilog_class_inheritance,
        &uvm_run_test_statement,
    };
    return &entries;
}
