// SPDX-License-Identifier: Apache-2.0
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/app/artifact_schema.hpp"
#include "fsim/app/design_artifact.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/class_resolution.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/compiled_design_normalization.hpp"

#include "../../src/app/application_internal.hpp"
#include "../../src/app/application_design_artifact_codec_internal.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

struct TemporaryDirectory {
    std::filesystem::path path;
    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

void append_u32(std::string& bytes, const std::uint32_t value)
{
    for (unsigned shift = 0; shift < 32U; shift += 8U) {
        bytes.push_back(static_cast<char>((value >> shift) & 0xffU));
    }
}

void append_u64(std::string& bytes, const std::uint64_t value)
{
    for (unsigned shift = 0; shift < 64U; shift += 8U) {
        bytes.push_back(static_cast<char>((value >> shift) & 0xffU));
    }
}

template <typename Record>
// `state_fields`: the field count of the state aggregate, which the codec
// writes as a sparse aggregate (a field mask first; only the first field,
// the oversized vector, present); 0 for a bundle's hand-written layout.
std::string oversized_first_vector_state(
    const std::string_view magic,
    const std::uint32_t schema,
    const std::size_t preceding_strings = 0U,
    const std::size_t state_fields = 0U)
{
    std::string bytes { magic };
    append_u32(bytes, schema);
    for (std::size_t index = 0; index < preceding_strings; ++index) {
        append_u64(bytes, 0U);
    }
    for (std::size_t index = 0; index < (state_fields + 7U) / 8U; ++index) {
        bytes.push_back(index == 0U ? '\x01' : '\0');
    }
    const auto count = static_cast<std::uint64_t>(
        fsim::app::kCompiledHirDecodeBudgetBytes
        / sizeof(Record))
        + 1U;
    append_u64(bytes, count);
    bytes.append(static_cast<std::size_t>(count), '\0');
    return bytes;
}

bool has_decode_budget_diagnostic(
    const fsim::diagnostic::Engine& diagnostics)
{
    return std::ranges::any_of(
        diagnostics.diagnostics(), [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ART-0013"
                && diagnostic.message
                == "design state exceeds the aggregate decode allocation budget";
        });
}

std::vector<std::string> semantic_expansion_stack(
    const fsim::semantic::Model& semantics,
    const fsim::semantic::SourceSpanId source)
{
    assert(source.valid() && source.value() < semantics.source_spans().size());
    auto expansion = semantics.source_spans()[source.value()].expansion;
    std::vector<std::string> innermost_to_outermost;
    while (expansion) {
        assert(expansion->valid()
            && expansion->value() < semantics.expansions().size());
        const auto& record = semantics.expansions()[expansion->value()];
        innermost_to_outermost.push_back(record.description);
        expansion = record.parent;
    }
    std::ranges::reverse(innermost_to_outermost);
    return innermost_to_outermost;
}

void assert_projected_source_token(
    const fsim::semantic::sv::SourceToken& source,
    const fsim::frontend::Token& projected,
    const fsim::semantic::Model& semantics)
{
    assert(source.source.valid()
        && source.source.value() < semantics.source_spans().size());
    const auto& semantic_span
        = semantics.source_spans()[source.source.value()];
    assert(semantic_span.file.valid()
        && semantic_span.file.value() < semantics.source_files().size());
    const auto& semantic_file
        = semantics.source_files()[semantic_span.file.value()];
    const auto logical_name = semantic_span.logical_name.empty()
        ? semantic_file.physical_name
        : semantic_span.logical_name;
    const auto expansions = semantic_expansion_stack(
        semantics, source.source);
    assert(static_cast<std::uint16_t>(projected.kind) == source.kind);
    assert(projected.text == source.text);
    assert(static_cast<std::uint8_t>(projected.generated_text)
        == static_cast<std::uint8_t>(source.generated_text));
    assert(projected.span.source_name.str() == logical_name);
    assert(projected.span.physical_source_name.str()
        == semantic_file.physical_name);
    assert(projected.span.begin.offset == semantic_span.begin.offset);
    assert(projected.span.begin.line == semantic_span.begin.line);
    assert(projected.span.begin.column == semantic_span.begin.column);
    assert(projected.span.end.offset == semantic_span.end.offset);
    assert(projected.span.end.line == semantic_span.end.line);
    assert(projected.span.end.column == semantic_span.end.column);
    assert(std::ranges::equal(
        projected.span.expansion_stack, expansions));
    assert(projected.expansion_stack == expansions);
}

// The unary minus applied to the signed literal 987654321.
fsim::semantic::ExpressionId negative_literal(
    const fsim::semantic::sv::Hir& hir)
{
    using fsim::semantic::sv::ExpressionKind;
    const auto negation = std::ranges::find_if(
        hir.expressions(), [&](const auto& candidate) {
            if (candidate.kind != ExpressionKind::unary
                || candidate.text != "-" || candidate.operands.size() != 1U) {
                return false;
            }
            const auto operand = std::ranges::find(hir.expressions(),
                candidate.operands.front(),
                &fsim::semantic::sv::Expression::id);
            return operand != hir.expressions().end()
                && operand->kind == ExpressionKind::integer_literal
                && operand->text == "987654321" && operand->signed_value;
        });
    return negation == hir.expressions().end()
        ? fsim::semantic::ExpressionId { } : negation->id;
}

void assert_signed_expression_retention(
    const fsim::semantic::sv::Hir& hir)
{
    const auto assert_signed = [&](const auto kind,
                                   const std::string_view text) {
        const auto expression = std::ranges::find_if(
            hir.expressions(), [&](const auto& candidate) {
                return candidate.kind == kind && candidate.text == text;
            });
        assert(expression != hir.expressions().end());
        assert(expression->signed_value);
    };
    assert_signed(
        fsim::semantic::sv::ExpressionKind::integer_literal, "987654321");
    // A minus sign is an operator applied to the literal (IEEE 1800-2023
    // 5.7.1).
    assert(negative_literal(hir).valid());
    assert_signed(
        fsim::semantic::sv::ExpressionKind::logic_literal, "16'shbeef");
    assert_signed(fsim::semantic::sv::ExpressionKind::call, "$random");
}

} // namespace

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryDirectory directory {
        std::filesystem::temp_directory_path()
        / ("fsim-systemverilog-hir-" + std::to_string(nonce))
    };
    std::filesystem::create_directories(directory.path);
    const auto class_only_source = directory.path / "class_only.sv";
    {
        std::ofstream output { class_only_source, std::ios::binary };
        output << R"(
interface class hir_contract #(type ITEM = int);
  parameter int ID = 1;
  pure virtual function int observe(input ITEM value);
endclass

interface class hir_side;
  pure virtual function int side();
endclass

interface class hir_combined
    extends hir_contract #(logic [7:0]), hir_side;
endclass

class hir_base #(
    parameter int WIDTH = 8,
    parameter type ITEM = logic [WIDTH-1:0]);
  typedef ITEM item_t;
  protected ITEM value = '0;
  function new(ITEM initial_value = '0);
    begin : initialize
      value = initial_value;
    end
  endfunction
  extern virtual function int observe(input ITEM item = '0);
  extern task deferred();
  class nested;
  endclass
endclass

function int hir_base::observe(input ITEM item = '0);
  typedef ITEM local_item_t;
  local_item_t retained = item;
  return retained;
endfunction

class hir_derived
    extends hir_base #(.WIDTH(4), .ITEM(logic [3:0]))
    implements hir_contract #(logic [3:0]);
endclass

class class_only_coverage;
  int sampled;
  covergroup values;
    sampled_point: coverpoint sampled;
  endgroup
endclass

module generated_class_owner #(parameter int SELECT = 1);
  localparam int MATCH = 1;
  if (1) begin : selected
    class generated_class;
      int value = 7;
      function int read();
        return value;
      endfunction
    endclass
  end
  case (SELECT)
    MATCH: begin : shared_alternative
      class alternative_class;
      endclass
    end
    default: begin : shared_alternative
      class alternative_class;
      endclass
    end
  endcase
endmodule
)";
        assert(output.good());
    }
    fsim::project::Config class_only_config;
    class_only_config.base_directory = directory.path;
    class_only_config.project.name = "systemverilog-class-only-hir";
    fsim::project::SourceSet class_only_sources;
    class_only_sources.language = fsim::project::Language::system_verilog;
    class_only_sources.standard = "2023";
    class_only_sources.library = "work";
    class_only_sources.compilation_unit = "file";
    class_only_sources.files.push_back(class_only_source);
    class_only_config.source_sets.push_back(std::move(class_only_sources));
    fsim::diagnostic::Engine class_only_diagnostics;
    auto class_only = fsim::app::check_project(
        class_only_config, class_only_diagnostics);
    if (!class_only)
        fsim::diagnostic::print_text(std::cerr, class_only_diagnostics);
    assert(class_only && class_only->valid());
    const auto compilation_unit = std::ranges::find(
        class_only->systemverilog_hir.units(),
        fsim::semantic::sv::UnitKind::compilation_unit,
        &fsim::semantic::sv::Unit::kind);
    assert(compilation_unit
        != class_only->systemverilog_hir.units().end());
    assert(compilation_unit->name.starts_with("$unit@"));
    const auto class_declaration = std::ranges::find(
        class_only->systemverilog_hir.classes(),
        std::string { "class_only_coverage" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(class_declaration
        != class_only->systemverilog_hir.classes().end());
    assert(class_declaration->scope.valid());
    assert(class_declaration->origin.valid());
    const auto& class_scope = class_only->semantics.scopes().at(
        class_declaration->scope.value());
    assert(class_scope.unit == compilation_unit->id);
    assert(class_scope.parent == compilation_unit->scope);
    assert(class_declaration->covergroups.size() == 1);
    assert(class_declaration->covergroups.front().items.size() == 1);
    const auto class_base = std::ranges::find(
        class_only->systemverilog_hir.classes(),
        std::string { "hir_base" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(class_base != class_only->systemverilog_hir.classes().end());
    assert(class_base->parameters.size() == 2);
    assert(class_base->parameters.front().default_value);
    assert(class_base->parameters.back().type_parameter);
    assert(class_base->parameters.back().default_type);
    assert(std::ranges::find(
        class_base->parameters.back().dependencies.parameters,
        class_base->parameters.front().declaration)
        != class_base->parameters.back().dependencies.parameters.end());
    assert(std::ranges::find(
        class_base->dependencies.parameters,
        class_base->parameters.front().declaration)
        != class_base->dependencies.parameters.end());
    assert(class_base->type_aliases.size() == 1);
    assert(class_base->properties.size() == 1);
    assert(class_base->properties.front().declaration.valid());
    assert(class_base->properties.front().initializer);
    assert(class_base->methods.size() == 3);
    assert(class_base->methods.front().kind
        == fsim::semantic::sv::ClassMethodKind::constructor);
    assert(class_base->methods.front().declaration.valid());
    const auto observed_method = std::ranges::find(
        class_base->methods, std::string { "observe" },
        &fsim::semantic::sv::ClassMethod::name);
    assert(observed_method != class_base->methods.end());
    assert(observed_method->virtual_method);
    assert(observed_method->out_of_block_definition);
    const auto external_method = std::ranges::find(
        class_base->methods, std::string { "deferred" },
        &fsim::semantic::sv::ClassMethod::name);
    assert(external_method != class_base->methods.end());
    assert(external_method->external && !external_method->defined);
    const auto base_method = std::ranges::find(
        class_only->systemverilog_hir.declarations(),
        observed_method->declaration,
        &fsim::semantic::sv::Declaration::id);
    assert(base_method != class_only->systemverilog_hir.declarations().end());
    assert(base_method->callable);
    assert(base_method->children.size() == 3);
    assert(!base_method->statements.empty());
    assert(class_base->nested_class_identities.size() == 1);
    const auto nested_class = std::ranges::find(
        class_only->systemverilog_hir.classes(),
        class_base->nested_class_identities.front(),
        &fsim::semantic::sv::ClassDeclaration::canonical_identity);
    assert(nested_class != class_only->systemverilog_hir.classes().end());
    assert(nested_class->enclosing_identity
        == class_base->canonical_identity);
    assert(nested_class->origin.valid());
    const auto class_contract = std::ranges::find(
        class_only->systemverilog_hir.classes(),
        std::string { "hir_contract" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(class_contract != class_only->systemverilog_hir.classes().end());
    assert(class_contract->interface_class);
    assert(class_contract->methods.size() == 1);
    assert(class_contract->methods.front().pure);
    assert(class_contract->methods.front().virtual_method);
    assert(class_contract->properties.size() == 1);
    assert(class_contract->properties.front().parameter);
    const auto class_combined = std::ranges::find(
        class_only->systemverilog_hir.classes(),
        std::string { "hir_combined" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(class_combined != class_only->systemverilog_hir.classes().end());
    assert(!class_combined->base);
    assert(class_combined->extended_interfaces.size() == 2);
    assert(class_combined->extended_interfaces.front().actuals.size() == 1);
    const auto class_derived = std::ranges::find(
        class_only->systemverilog_hir.classes(),
        std::string { "hir_derived" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(class_derived != class_only->systemverilog_hir.classes().end());
    assert(class_derived->base);
    assert(class_derived->base->actuals.size() == 2);
    assert(class_derived->implemented_interfaces.size() == 1);
    assert(class_derived->implemented_interfaces.front().actuals.size() == 1);
    const auto generated_class = std::ranges::find(
        class_only->systemverilog_hir.classes(),
        std::string { "generated_class" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(generated_class != class_only->systemverilog_hir.classes().end());
    assert(generated_class->generate_owner);
    assert(generated_class->canonical_identity.starts_with(
        "work::generated_class_owner::"));
    assert(generated_class->properties.size() == 1);
    assert(generated_class->methods.size() == 1);
    const auto generated_unit = std::ranges::find(
        class_only->systemverilog_hir.units(),
        std::string { "generated_class_owner" },
        &fsim::semantic::sv::Unit::name);
    assert(generated_unit != class_only->systemverilog_hir.units().end());
    assert(generated_unit->generates.size() == 2);
    const auto conditional_generate = std::ranges::find_if(
        generated_unit->generates, [](const auto& region) {
            return !region.class_declarations.empty();
        });
    assert(conditional_generate != generated_unit->generates.end());
    assert(conditional_generate->class_declarations.size() == 1);
    const auto selection_generate = std::ranges::find_if(
        generated_unit->generates, [](const auto& region) {
            return !region.alternatives.empty();
        });
    assert(selection_generate != generated_unit->generates.end());
    const auto select_parameter = std::ranges::find(
        class_only->systemverilog_hir.declarations(),
        std::string { "SELECT" },
        &fsim::semantic::sv::Declaration::name);
    const auto match_parameter = std::ranges::find(
        class_only->systemverilog_hir.declarations(),
        std::string { "MATCH" },
        &fsim::semantic::sv::Declaration::name);
    assert(select_parameter
        != class_only->systemverilog_hir.declarations().end());
    assert(match_parameter
        != class_only->systemverilog_hir.declarations().end());
    assert(std::ranges::find(selection_generate->dependencies.parameters,
               select_parameter->id)
        != selection_generate->dependencies.parameters.end());
    assert(std::ranges::find(selection_generate->dependencies.parameters,
               match_parameter->id)
        == selection_generate->dependencies.parameters.end());
    assert(selection_generate->alternatives.size() == 2);
    const auto selected_choice = std::ranges::find_if(
        selection_generate->alternatives, [](const auto& item) {
            return !item.is_default && !item.choices.empty();
        });
    assert(selected_choice != selection_generate->alternatives.end());
    const auto folded_choice = std::ranges::find(
        class_only->systemverilog_hir.expressions(),
        selected_choice->choices.front().left,
        &fsim::semantic::sv::Expression::id);
    assert(folded_choice
        != class_only->systemverilog_hir.expressions().end());
    assert(folded_choice->kind == fsim::semantic::sv::ExpressionKind::name);
    assert(folded_choice->text == "MATCH");
    assert(!folded_choice->folded);
    assert(folded_choice->referenced_name);
    assert(folded_choice->dependencies.parameters.empty());
    assert(folded_choice->dependencies.generics.empty());
    assert(folded_choice->dependencies.types.empty());
    assert(folded_choice->dependencies.packages.empty());
    assert(!folded_choice->dependencies.hierarchy);
    assert(folded_choice->source.valid());
    assert(folded_choice->origin.valid());
    assert(selection_generate->alternatives.front().scope
        != selection_generate->alternatives.back().scope);
    assert(selection_generate->alternatives.front().label
        == selection_generate->alternatives.back().label);
    assert(selection_generate->alternatives.front()
            .alternative_discriminator
        != selection_generate->alternatives.back()
               .alternative_discriminator);
    const auto alternative = std::ranges::find_if(
        selection_generate->alternatives, [](const auto& item) {
            return !item.class_declarations.empty();
        });
    assert(alternative != selection_generate->alternatives.end());
    assert(alternative->class_declarations.size() == 1);
    const auto alternative_class = std::ranges::find_if(
        class_only->systemverilog_hir.classes(),
        [&](const auto& declaration) {
            return fsim::semantic::sv::class_declaration_identity(declaration)
                == alternative->class_declarations.front();
        });
    assert(alternative_class != class_only->systemverilog_hir.classes().end());
    assert(alternative_class->generate_owner);
    assert(alternative_class->alternative_discriminator
        == alternative->alternative_discriminator);
    const auto same_named_alternative_classes = std::ranges::count(
        class_only->systemverilog_hir.classes(),
        std::string { "alternative_class" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(same_named_alternative_classes == 2);
    const auto other_alternative_class = std::ranges::find_if(
        class_only->systemverilog_hir.classes(),
        [&](const auto& declaration) {
            return declaration.name == alternative_class->name
                && declaration.scope != alternative_class->scope;
        });
    assert(other_alternative_class
        != class_only->systemverilog_hir.classes().end());
    assert(other_alternative_class->canonical_identity
        == alternative_class->canonical_identity);
    assert(fsim::semantic::sv::class_declaration_identity(
               *other_alternative_class)
        != fsim::semantic::sv::class_declaration_identity(
            *alternative_class));
    fsim::diagnostic::Engine class_bundle_diagnostics;
    const auto class_source_mappings
        = fsim::app::application_detail::compiled_cache_source_mappings(
            *class_only,
            class_only_config.base_directory,
            class_bundle_diagnostics);
    assert(class_source_mappings);
    assert(fsim::app::application_detail::relocate_compiled_design_sources(
        *class_only,
        *class_source_mappings,
        class_bundle_diagnostics));
    const auto class_bundle = fsim::app::serialize_compiled_hir_bundle(
        *class_only, class_bundle_diagnostics);
    const auto repeated_class_bundle
        = fsim::app::serialize_compiled_hir_bundle(
            *class_only, class_bundle_diagnostics);
    if (!class_bundle || !repeated_class_bundle) {
        fsim::diagnostic::print_text(
            std::cerr, class_bundle_diagnostics);
    }
    assert(class_bundle && repeated_class_bundle);
    assert(*class_bundle == *repeated_class_bundle);
    auto restored_class_bundle
        = fsim::app::deserialize_compiled_hir_bundle(
            *class_bundle, "class-only", class_bundle_diagnostics);
    assert(restored_class_bundle && !class_bundle_diagnostics.has_error());
    const auto restored_generated_class = std::ranges::find(
        restored_class_bundle->systemverilog_hir.classes(),
        generated_class->canonical_identity,
        &fsim::semantic::sv::ClassDeclaration::canonical_identity);
    assert(restored_generated_class
        != restored_class_bundle->systemverilog_hir.classes().end());
    assert(restored_generated_class->generate_owner
        == generated_class->generate_owner);
    assert(restored_generated_class->methods.front().declaration
        == generated_class->methods.front().declaration);
    const auto restored_alternative_classes = std::ranges::count(
        restored_class_bundle->systemverilog_hir.classes(),
        std::string { "alternative_class" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(restored_alternative_classes == 2);
    const auto restored_first_alternative = std::ranges::find(
        restored_class_bundle->systemverilog_hir.classes(),
        std::string { "alternative_class" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(restored_first_alternative
        != restored_class_bundle->systemverilog_hir.classes().end());
    const auto restored_second_alternative = std::ranges::find_if(
        restored_class_bundle->systemverilog_hir.classes(),
        [&](const auto& declaration) {
            return declaration.name == "alternative_class"
                && declaration.scope != restored_first_alternative->scope;
        });
    assert(restored_second_alternative
        != restored_class_bundle->systemverilog_hir.classes().end());
    assert(restored_first_alternative->canonical_identity
        == restored_second_alternative->canonical_identity);
    assert(fsim::semantic::sv::class_declaration_identity(
               *restored_first_alternative)
        != fsim::semantic::sv::class_declaration_identity(
            *restored_second_alternative));
    auto invalid_class_hir = class_only->systemverilog_hir;
    auto invalid_class_base = std::ranges::find(
        invalid_class_hir.mutable_classes(),
        std::string { "hir_base" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(invalid_class_base != invalid_class_hir.mutable_classes().end());
    invalid_class_base->member_declarations.push_back(
        invalid_class_base->member_declarations.front());
    fsim::diagnostic::Engine invalid_class_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        invalid_class_hir, class_only->semantics,
        invalid_class_diagnostics));
    assert(invalid_class_diagnostics.has_error());

    auto wrong_owner_hir = class_only->systemverilog_hir;
    const auto wrong_owner_class = std::ranges::find(
        wrong_owner_hir.mutable_classes(), std::string { "hir_base" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(wrong_owner_class != wrong_owner_hir.mutable_classes().end());
    wrong_owner_class->properties.front().owner_identity = "work::wrong";
    fsim::diagnostic::Engine wrong_owner_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        wrong_owner_hir, class_only->semantics,
        wrong_owner_diagnostics));
    assert(wrong_owner_diagnostics.has_error());

    auto corrupt_scope_hir = class_only->systemverilog_hir;
    const auto corrupt_scope_class = std::ranges::find(
        corrupt_scope_hir.mutable_classes(), std::string { "hir_base" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(corrupt_scope_class != corrupt_scope_hir.mutable_classes().end());
    corrupt_scope_class->scope = compilation_unit->scope;
    fsim::diagnostic::Engine corrupt_scope_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        corrupt_scope_hir, class_only->semantics,
        corrupt_scope_diagnostics));
    assert(corrupt_scope_diagnostics.has_error());

    auto missing_body_hir = class_only->systemverilog_hir;
    const auto missing_body_class = std::ranges::find(
        missing_body_hir.mutable_classes(), std::string { "hir_base" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(missing_body_class != missing_body_hir.mutable_classes().end());
    const auto missing_body_method = std::ranges::find(
        missing_body_class->methods, std::string { "new" },
        &fsim::semantic::sv::ClassMethod::name);
    assert(missing_body_method != missing_body_class->methods.end());
    const auto missing_body_declaration = std::ranges::find(
        missing_body_hir.mutable_declarations(),
        missing_body_method->declaration,
        &fsim::semantic::sv::Declaration::id);
    assert(missing_body_declaration
        != missing_body_hir.mutable_declarations().end());
    assert(!missing_body_declaration->statements.empty());
    const auto body_root = std::ranges::find(
        missing_body_hir.mutable_statements(),
        missing_body_declaration->statements.front(),
        &fsim::semantic::sv::Statement::id);
    assert(body_root != missing_body_hir.mutable_statements().end());
    assert(!body_root->statements.empty());
    const auto missing_statement = body_root->statements.front();
    std::erase_if(missing_body_hir.mutable_statements(),
        [&](const auto& statement) {
            return statement.id == missing_statement;
        });
    fsim::diagnostic::Engine missing_body_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        missing_body_hir, class_only->semantics,
        missing_body_diagnostics));
    assert(missing_body_diagnostics.has_error());

    auto swapped_body_hir = class_only->systemverilog_hir;
    const auto swapped_body_class = std::ranges::find(
        swapped_body_hir.mutable_classes(), std::string { "hir_base" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(swapped_body_class != swapped_body_hir.mutable_classes().end());
    const auto constructor = std::ranges::find(
        swapped_body_class->methods, std::string { "new" },
        &fsim::semantic::sv::ClassMethod::name);
    const auto observer = std::ranges::find(
        swapped_body_class->methods, std::string { "observe" },
        &fsim::semantic::sv::ClassMethod::name);
    assert(constructor != swapped_body_class->methods.end());
    assert(observer != swapped_body_class->methods.end());
    const auto constructor_declaration = std::ranges::find(
        swapped_body_hir.mutable_declarations(), constructor->declaration,
        &fsim::semantic::sv::Declaration::id);
    const auto observer_declaration = std::ranges::find(
        swapped_body_hir.mutable_declarations(), observer->declaration,
        &fsim::semantic::sv::Declaration::id);
    assert(constructor_declaration
        != swapped_body_hir.mutable_declarations().end());
    assert(observer_declaration
        != swapped_body_hir.mutable_declarations().end());
    std::swap(constructor_declaration->statements,
        observer_declaration->statements);
    fsim::diagnostic::Engine swapped_body_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        swapped_body_hir, class_only->semantics,
        swapped_body_diagnostics));
    assert(swapped_body_diagnostics.has_error());

    auto duplicate_method_hir = class_only->systemverilog_hir;
    const auto duplicate_method_class = std::ranges::find(
        duplicate_method_hir.mutable_classes(), std::string { "hir_base" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(duplicate_method_class
        != duplicate_method_hir.mutable_classes().end());
    duplicate_method_class->methods.push_back(
        duplicate_method_class->methods.front());
    fsim::diagnostic::Engine duplicate_method_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        duplicate_method_hir, class_only->semantics,
        duplicate_method_diagnostics));
    assert(duplicate_method_diagnostics.has_error());

    auto duplicate_profile_hir = class_only->systemverilog_hir;
    const auto duplicate_profile_class = std::ranges::find(
        duplicate_profile_hir.mutable_classes(), std::string { "hir_base" },
        &fsim::semantic::sv::ClassDeclaration::name);
    assert(duplicate_profile_class
        != duplicate_profile_hir.mutable_classes().end());
    assert(duplicate_profile_class->methods.size() >= 2);
    duplicate_profile_class->methods[1].profile_identity
        = duplicate_profile_class->methods.front().profile_identity;
    fsim::diagnostic::Engine duplicate_profile_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        duplicate_profile_hir, class_only->semantics,
        duplicate_profile_diagnostics));
    assert(duplicate_profile_diagnostics.has_error());

    auto invalid_generate_hir = class_only->systemverilog_hir;
    auto invalid_generate_unit = std::ranges::find(
        invalid_generate_hir.mutable_units(),
        std::string { "generated_class_owner" },
        &fsim::semantic::sv::Unit::name);
    assert(invalid_generate_unit
        != invalid_generate_hir.mutable_units().end());
    const auto invalid_conditional_generate = std::ranges::find_if(
        invalid_generate_unit->generates, [](const auto& region) {
            return !region.class_declarations.empty();
        });
    assert(invalid_conditional_generate
        != invalid_generate_unit->generates.end());
    invalid_conditional_generate->class_declarations.clear();
    fsim::diagnostic::Engine invalid_generate_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        invalid_generate_hir, class_only->semantics,
        invalid_generate_diagnostics));
    assert(invalid_generate_diagnostics.has_error());

    const auto reject_alternative_corruption = [&](auto mutate) {
        auto invalid_hir = class_only->systemverilog_hir;
        auto unit = std::ranges::find(
            invalid_hir.mutable_units(),
            std::string { "generated_class_owner" },
            &fsim::semantic::sv::Unit::name);
        assert(unit != invalid_hir.mutable_units().end());
        auto selection = std::ranges::find_if(
            unit->generates, [](const auto& region) {
                return !region.alternatives.empty();
            });
        assert(selection != unit->generates.end());
        mutate(*selection);
        fsim::diagnostic::Engine diagnostics;
        assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
            invalid_hir, class_only->semantics, diagnostics));
        assert(diagnostics.has_error());
    };
    reject_alternative_corruption([](auto& selection) {
        selection.alternatives.front().class_declarations.clear();
    });
    reject_alternative_corruption([](auto& selection) {
        selection.alternatives.front().scope = selection.scope;
    });
    reject_alternative_corruption([](auto& selection) {
        selection.alternatives.front().alternative_discriminator
            += "/corrupt";
    });

    const auto generated_unit_id = generated_unit->id;
    // The decoded bundle is self-contained. Destroy the only compilation
    // workspace which ever owned syntax before selecting generated classes.
    class_only.reset();
    const auto generated_class_elaboration = fsim::elaboration::elaborate(
        *restored_class_bundle, "generated_class_owner");
    assert(generated_class_elaboration.ok());
    assert(generated_class_elaboration.selected_systemverilog_classes.size()
        == 2U);
    for (const auto& selection :
        generated_class_elaboration.selected_systemverilog_classes) {
        const auto declaration = std::ranges::find_if(
            restored_class_bundle->systemverilog_hir.classes(),
            [&](const auto& candidate) {
                return fsim::semantic::sv::class_declaration_identity(
                           candidate)
                    == selection.declaration_identity;
            });
        assert(declaration
            != restored_class_bundle->systemverilog_hir.classes().end());
        assert(declaration->generate_owner == selection.generate_owner);
        assert(declaration->scope == selection.declaration_scope);
        assert(declaration->origin == selection.origin);
        assert(selection.unit == generated_unit_id);
    }

    const auto source = directory.path / "semantic_hir.sv";
    {
        std::ofstream output { source, std::ios::binary };
        output << R"(`timescale 1ns/1ps
`default_nettype tri0
`define FSIM_REORDER(A, B) B + A
`define FSIM_COVERGROUP_FORMAL_TYPE int
import "DPI-C" context unit_c_add = function int unit_add(
    input int lhs, input int rhs);
extern module hir_external_probe(input logic value);

module hir_external_probe(input logic value);
endmodule

module port_slot_roundtrip(a, , b,);
  input a;
  output b;
endmodule

package values;
  import "DPI-C" pure function int c_abs(input int value);
  typedef logic signed [3:0] key_t;
  typedef logic [3:0] unsigned_key_t;
  typedef int unsigned_score_array_t[unsigned_key_t];
  typedef enum logic [1:0] {idle = 0, busy = 1} state_t;
  typedef struct packed { logic valid; logic [2:0] data; } packet_t;
  typedef struct {
    logic [3:0] prefix = 4'ha;
    packet_t packet = packet_t'{valid: 1'b1, data: 3'h5};
  } initialized_t;
  typedef union packed {
    logic [15:0] wide;
    logic [15:0] mirror;
  } ordinary_t;
  typedef union tagged packed {
    logic [15:0] wide;
    logic [7:0] narrow;
  } tagged_t;
  function automatic logic [7:0] resolve_byte(
      input logic [7:0] drivers[]);
    return drivers[0];
  endfunction
  nettype logic [7:0] byte_net with resolve_byte;
  let merge_mask(logic [7:0] value,
                 logic [7:0] mask = 8'h0f) = value | mask;
  localparam int VALUE = 3;
  covergroup packet_group(`FSIM_COVERGROUP_FORMAL_TYPE seed = 1)
      with function sample(input int value);
    option.weight = seed;
    type_option.merge_instances = 1;
    value_point: coverpoint value iff (seed > 0) {
      option.at_least = 2;
      bins low = {[0:3]};
      ignore_bins skipped = {4};
      illegal_bins forbidden = {5};
    }
    value_seed: cross value_point, seed {
      bins selected = binsof(value_point) intersect {[1:2]};
    }
  endgroup : packet_group
  class coverage_holder;
    covergroup class_group with function sample(input int value);
      value_point: coverpoint value;
    endgroup : class_group
  endclass
endpackage

interface bus_if #(
    parameter type ITEM = logic [7:0],
    parameter int WIDTH = 4);
  ITEM data;
  logic valid;
  logic clock;
  int dynamic_values[];
  byte bounded_values[$:3];
  logic [15:0] scores[values::key_t];
  logic [15:0] unsigned_scores[values::unsigned_key_t];
  logic [7:0] static_values[3:0];
  function automatic ITEM sample(input ITEM increment);
    return data + increment;
  endfunction
  task automatic drive(input ITEM value);
    data = value;
  endtask
  clocking cb @(posedge clock);
    default input #1step output negedge #2ns;
    input #0 data;
  endclocking
  default clocking cb;
  modport initiator(output data, valid, import function sample,
                    import task drive, clocking cb);
endinterface

program semantic_hir_program(input logic clock);
  integer observed;
  initial observed = clock;
  final observed = 0;
endprogram : semantic_hir_program

module timing_hir_fixture(
    input logic a, data, enable,
    output wire z);
  reg notifier;
  specify
    specparam t_path = 1:2:3;
    specparam PATHPULSE$ = (4, 5);
    (posedge a => (z +: data)) = (1:2:3, 4);
    pulsestyle_ondetect z;
    showcancelled z;
    $setup(posedge data &&& enable, posedge a, 1:2:3, notifier);
  endspecify
endmodule

module semantic_hir_top;
  import values::*;
  bus_if #(.ITEM(logic [3:0])) link();
  integer handle;
  int values[];
  values::packet_group coverage_monitor = new(7);
  logic [7:0] memory[3:0];
  logic ready_signal;
  logic clock;
  logic [7:0] alias_left;
  logic [7:0] alias_right;
  alias alias_left = alias_right;
  let local_bias(value = 8'h01) = value + 1;
  property ready;
    ready_signal;
  endproperty
  sequence request_then_ready(int bound = 2);
    @(posedge clock) ready_signal ##[1:bound] ready_signal[*2];
  endsequence
  checker ready_checker(input logic observed);
  endchecker
  ready_checker checker_instance(.observed(ready_signal));
  ready_check: assert property (ready)
    $display("ready"); else $error("not ready");
  assume property (ready) else $warning("assumption");
  cover property (ready) $display("covered");
  ready_sequence: cover sequence (ready_signal) $display("sequence covered");
  restrict property (ready);
  generate
    if (1) begin : generated
      logic active;
    end
    if (1)
      if (1) begin
        logic directly_nested;
      end
    if (1) begin
      logic implicit_then;
    end else begin
      logic implicit_else;
    end
  endgenerate
  initial begin : executable
    static int local_value = 1;
    local_value = 987654321;
    local_value = -987654321;
    local_value = 16'shbeef;
    local_value = $random();
    local_value = `FSIM_REORDER(
        local_value,
        1);
    handle = $fopen("trace.txt", "w");
    values.push_back(local_value);
    coverage_monitor.sample(local_value);
    memory = '{default: 8'h11, 2: 8'h22};
    fork : workers
      #1 local_value += 1;
      #2 local_value++;
    join_any : workers
    wait fork;
    @(posedge link.valid) local_value = link.data[0];
    unique case (local_value)
      1: local_value = 2;
      default: local_value = 3;
    endcase
    assert (local_value != 0) else $error("zero");
    $fdisplay(handle, "value=%0d", local_value);
    $fflush(handle);
    $fclose(handle);
    disable executable;
  end
endmodule

config semantic_hir_configuration;
  design work.semantic_hir_top;
  default liblist work;
  cell bus_if use work.bus_if;
endconfig : semantic_hir_configuration
`resetall
)";
        assert(output.good());
    }

    fsim::project::Config config;
    config.base_directory = directory.path;
    config.project.name = "systemverilog-hir";
    config.project.top = "sv:work.semantic_hir_top";
    fsim::project::SourceSet sources;
    sources.language = fsim::project::Language::system_verilog;
    sources.standard = "2017";
    sources.library = "work";
    sources.files.push_back(source);
    config.source_sets.push_back(std::move(sources));

    fsim::diagnostic::Engine diagnostics;
    auto checked = fsim::app::check_project(config, diagnostics);
    if (!checked) {
        fsim::diagnostic::print_text(std::cerr, diagnostics);
    }
    assert(checked);
    const auto block_import_source = directory.path / "block_import.sv";
    {
        std::ofstream output { block_import_source, std::ios::binary };
        output << R"(package b58_block_import_pkg;
  parameter int imported_value = 7;
  typedef logic [3:0] nibble_t;
  logic [3:0] imported_data;
endpackage
module b58_block_import_top;
  localparam int imported_value = 100;
  logic [7:0] imported_signal;
  logic [7:0] imported_data;
  always @(imported_signal) begin end
  initial begin : imported_scope
    import b58_block_import_pkg::*;
    nibble_t local_value;
    local_value = imported_data;
    local_value = 4'd3;
    if (imported_value != 7 || $bits(local_value) != 4
        || $bits(imported_signal) != 8)
      $fatal(1, "block import HIR test");
  end
endmodule
)";
        assert(output.good());
    }
    auto block_import_config = config;
    block_import_config.project.name = "systemverilog-block-import-hir";
    block_import_config.project.top = "sv:work.b58_block_import_top";
    block_import_config.source_sets.front().files = { block_import_source };
    fsim::diagnostic::Engine block_import_diagnostics;
    const auto block_import_checked = fsim::app::check_project(
        block_import_config, block_import_diagnostics);
    if (!block_import_checked) {
        fsim::diagnostic::print_text(
            std::cerr, block_import_diagnostics);
    }
    assert(block_import_checked);
    const auto block_import_statement = std::ranges::find_if(
        block_import_checked->systemverilog_hir.statements(),
        [](const auto& statement) {
            return !statement.imports.empty();
        });
    assert(block_import_statement
        != block_import_checked->systemverilog_hir.statements().end());
    assert(block_import_statement->kind
        == fsim::semantic::sv::StatementKind::block);
    assert(block_import_statement->nested_scope);
    assert(block_import_statement->imports.size() == 1U);
    assert(block_import_statement->imports.front().package.spelling
        == "work::b58_block_import_pkg");
    assert(block_import_statement->imports.front().wildcard);
    assert(!block_import_statement->imports.front().member);
    assert(block_import_statement->imports.front().source_order != 0U);
    const auto ordered_block_type = std::ranges::find_if(
        block_import_checked->systemverilog_hir.declarations(),
        [](const auto& declaration) {
            return declaration.name == "local_value" && declaration.type;
        });
    assert(ordered_block_type
        != block_import_checked->systemverilog_hir.declarations().end());
    assert(ordered_block_type->type->source_order
        > block_import_statement->imports.front().source_order);
    const auto imported_data_package = std::ranges::find_if(
        block_import_checked->systemverilog_hir.units(), [](const auto& unit) {
            return unit.kind == fsim::semantic::sv::UnitKind::package
                && unit.name == "b58_block_import_pkg";
        });
    assert(imported_data_package
        != block_import_checked->systemverilog_hir.units().end());
    const auto imported_data_declaration = std::ranges::find_if(
        block_import_checked->systemverilog_hir.declarations(),
        [&](const auto& declaration) {
            return declaration.name == "imported_data"
                && declaration.scope == imported_data_package->scope;
        });
    assert(imported_data_declaration
        != block_import_checked->systemverilog_hir.declarations().end());
    const auto ordered_imported_reference = std::ranges::find_if(
        block_import_checked->systemverilog_hir.expressions(),
        [](const auto& expression) {
            return expression.referenced_name
                && expression.referenced_name->spelling == "imported_data";
        });
    assert(ordered_imported_reference
        != block_import_checked->systemverilog_hir.expressions().end());
    assert(ordered_imported_reference->referenced_name->source_order
        > block_import_statement->imports.front().source_order);
    assert(ordered_imported_reference->referenced_name->selected
        == imported_data_declaration->id);
    const auto block_import_state
        = fsim::app::serialize_systemverilog_constraint_hir_state(
            block_import_checked->systemverilog_hir,
            block_import_checked->semantics,
            block_import_diagnostics);
    assert(block_import_state && !block_import_diagnostics.has_error());
    const auto restored_block_import_state
        = fsim::app::deserialize_systemverilog_constraint_hir_state(
            *block_import_state, "block-import-hir-state",
            block_import_checked->semantics,
            block_import_diagnostics);
    assert(restored_block_import_state
        && !block_import_diagnostics.has_error());
    const auto restored_block_import_statement = std::ranges::find_if(
        restored_block_import_state->statements(), [](const auto& statement) {
            return !statement.imports.empty();
        });
    assert(restored_block_import_statement
        != restored_block_import_state->statements().end());
    assert(restored_block_import_statement->imports.front().package.spelling
        == "work::b58_block_import_pkg");
    assert(restored_block_import_statement->imports.front().wildcard);
    assert(restored_block_import_statement->imports.front().source
        == block_import_statement->imports.front().source);
    assert(restored_block_import_statement->imports.front().source_order
        == block_import_statement->imports.front().source_order);
    const auto restored_ordered_reference = std::ranges::find_if(
        restored_block_import_state->expressions(), [](const auto& expression) {
            return expression.referenced_name
                && expression.referenced_name->spelling == "imported_data";
        });
    assert(restored_ordered_reference
        != restored_block_import_state->expressions().end());
    assert(restored_ordered_reference->referenced_name->source_order
        == ordered_imported_reference->referenced_name->source_order);
    assert(restored_ordered_reference->referenced_name->selected
        == imported_data_declaration->id);
    const auto restored_ordered_block_type = std::ranges::find_if(
        restored_block_import_state->declarations(),
        [](const auto& declaration) {
            return declaration.name == "local_value" && declaration.type;
        });
    assert(restored_ordered_block_type
        != restored_block_import_state->declarations().end());
    assert(restored_ordered_block_type->type->source_order
        == ordered_block_type->type->source_order);
    const auto ordered_sensitivity_process = std::ranges::find_if(
        block_import_checked->systemverilog_hir.processes(),
        [](const auto& process) {
            return std::ranges::any_of(
                process.sensitivities, [](const auto& sensitivity) {
                    return sensitivity.signal == "imported_signal";
                });
        });
    assert(ordered_sensitivity_process
        != block_import_checked->systemverilog_hir.processes().end());
    const auto ordered_sensitivity = std::ranges::find_if(
        ordered_sensitivity_process->sensitivities,
        [](const auto& sensitivity) {
            return sensitivity.signal == "imported_signal";
        });
    assert(ordered_sensitivity != ordered_sensitivity_process->sensitivities.end());
    assert(ordered_sensitivity->source_order != 0U);
    const auto restored_ordered_sensitivity_process = std::ranges::find_if(
        restored_block_import_state->processes(), [](const auto& process) {
            return std::ranges::any_of(
                process.sensitivities, [](const auto& sensitivity) {
                    return sensitivity.signal == "imported_signal";
                });
        });
    assert(restored_ordered_sensitivity_process
        != restored_block_import_state->processes().end());
    const auto restored_ordered_sensitivity = std::ranges::find_if(
        restored_ordered_sensitivity_process->sensitivities,
        [](const auto& sensitivity) {
            return sensitivity.signal == "imported_signal";
        });
    assert(restored_ordered_sensitivity
        != restored_ordered_sensitivity_process->sensitivities.end());
    assert(restored_ordered_sensitivity->source_order
        == ordered_sensitivity->source_order);
    auto malformed_block_import_hir
        = block_import_checked->systemverilog_hir;
    const auto malformed_block_import_statement = std::ranges::find_if(
        malformed_block_import_hir.mutable_statements(),
        [](const auto& statement) {
            return !statement.imports.empty();
        });
    assert(malformed_block_import_statement
        != malformed_block_import_hir.mutable_statements().end());
    malformed_block_import_statement->imports.front().wildcard = false;
    fsim::diagnostic::Engine malformed_block_import_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        malformed_block_import_hir, block_import_checked->semantics,
        malformed_block_import_diagnostics));
    assert(malformed_block_import_diagnostics.has_error());
    const auto missing_block_import_source
        = directory.path / "missing_block_import.sv";
    {
        std::ofstream output {
            missing_block_import_source, std::ios::binary };
        output << R"(module missing_block_import;
  initial begin
    import package_that_does_not_exist::*;
  end
endmodule
)";
    }
    auto missing_block_import_config = block_import_config;
    missing_block_import_config.project.name
        = "systemverilog-missing-block-import-hir";
    missing_block_import_config.project.top
        = "sv:work.missing_block_import";
    missing_block_import_config.source_sets.front().files
        = { missing_block_import_source };
    fsim::diagnostic::Engine missing_block_import_diagnostics;
    const auto missing_block_import_checked = fsim::app::check_project(
        missing_block_import_config, missing_block_import_diagnostics);
    assert(!missing_block_import_checked);
    assert(std::ranges::any_of(
        missing_block_import_diagnostics.diagnostics(), [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-SV-PACKAGE-002";
        }));
    const auto preimport_visibility_source
        = directory.path / "preimport_visibility.sv";
    {
        std::ofstream output {
            preimport_visibility_source, std::ios::binary };
        output << R"(package b58_preimport_visibility_pkg;
  typedef logic [3:0] late_type_t;
endpackage
module b58_preimport_visibility;
  initial begin : local_scope
    late_type_t before_import;
    import b58_preimport_visibility_pkg::*;
    late_type_t after_import;
    after_import = 4'd3;
  end
endmodule
)";
    }
    auto preimport_visibility_config = block_import_config;
    preimport_visibility_config.project.name
        = "systemverilog-preimport-visibility-hir";
    preimport_visibility_config.project.top
        = "sv:work.b58_preimport_visibility";
    preimport_visibility_config.source_sets.front().files
        = { preimport_visibility_source };
    fsim::diagnostic::Engine preimport_visibility_diagnostics;
    const auto preimport_visibility_checked = fsim::app::check_project(
        preimport_visibility_config, preimport_visibility_diagnostics);
    assert(preimport_visibility_checked);
    const auto preimport_visibility_elaborated
        = fsim::elaboration::elaborate(
            *preimport_visibility_checked, "b58_preimport_visibility");
    assert(!preimport_visibility_elaborated.ok());
    assert(std::ranges::any_of(
        preimport_visibility_elaborated.diagnostics,
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-ELAB-SVTYPE-001";
        }));

    const auto explicit_import_collision_source
        = directory.path / "explicit_import_collision.sv";
    {
        std::ofstream output {
            explicit_import_collision_source, std::ios::binary };
        output << R"(package b58_import_collision_a;
  localparam int shared_value = 1;
endpackage
package b58_import_collision_b;
  localparam int shared_value = 2;
endpackage
module b58_explicit_import_collision;
  initial begin : local_scope
    import b58_import_collision_a::shared_value;
    import b58_import_collision_b::shared_value;
    int observed;
    observed = shared_value;
  end
endmodule
)";
    }
    auto explicit_import_collision_config = block_import_config;
    explicit_import_collision_config.project.name
        = "systemverilog-explicit-import-collision-hir";
    explicit_import_collision_config.project.top
        = "sv:work.b58_explicit_import_collision";
    explicit_import_collision_config.source_sets.front().files
        = { explicit_import_collision_source };
    fsim::diagnostic::Engine explicit_import_collision_diagnostics;
    const auto explicit_import_collision_checked = fsim::app::check_project(
        explicit_import_collision_config,
        explicit_import_collision_diagnostics);
    assert(!explicit_import_collision_checked);
    assert(std::ranges::any_of(
        explicit_import_collision_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-SV-PACKAGE-003";
        }));

    const auto generated_scope_collision_source
        = directory.path / "generated_scope_collision.sv";
    {
        std::ofstream output {
            generated_scope_collision_source, std::ios::binary };
        output << R"(module b58_independent_generated_scope_collision;
  localparam bit FIRST_ACTIVE = 1'b1;
  localparam bit SECOND_ACTIVE = 1'b1;
  logic [3:0] observed;
  generate
    if (FIRST_ACTIVE) begin : duplicate_route
      logic [3:0] payload;
    end
    if (SECOND_ACTIVE) begin : duplicate_route
      logic [3:0] payload;
    end
  endgenerate
  initial observed = duplicate_route.payload;
endmodule
)";
        assert(output.good());
    }
    auto generated_scope_collision_config = block_import_config;
    generated_scope_collision_config.project.name
        = "systemverilog-independent-generated-scope-collision";
    generated_scope_collision_config.project.top
        = "sv:work.b58_independent_generated_scope_collision";
    generated_scope_collision_config.source_sets.front().files
        = { generated_scope_collision_source };
    fsim::diagnostic::Engine generated_scope_collision_diagnostics;
    // Repeated explicit labels are rejected before lookup. The explicit
    // package-import collision above remains the resolver ambiguity control.
    const auto generated_scope_collision_checked = fsim::app::check_project(
        generated_scope_collision_config,
        generated_scope_collision_diagnostics);
    assert(!generated_scope_collision_checked);
    assert(std::ranges::any_of(
        generated_scope_collision_diagnostics.diagnostics(),
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-SV-SEM-386";
        }));

    const auto malformed_ports_source
        = directory.path / "malformed_ports.sv";
    {
        std::ofstream output { malformed_ports_source, std::ios::binary };
        output << R"(module b58_partial_selected_port(data[7:1]);
  input [7:0] data;
endmodule
module b58_duplicate_external_port(a, a);
  input a;
endmodule
)";
        assert(output.good());
    }
    auto malformed_ports_config = config;
    malformed_ports_config.project.name = "malformed-port-controls";
    malformed_ports_config.project.top
        = "sv:work.b58_partial_selected_port";
    malformed_ports_config.source_sets.front().files
        = { malformed_ports_source };
    fsim::diagnostic::Engine malformed_ports_diagnostics;
    assert(!fsim::app::check_project(
        malformed_ports_config, malformed_ports_diagnostics));
    assert(std::ranges::any_of(
        malformed_ports_diagnostics.diagnostics(), [](const auto& value) {
            return value.code == "FSIM-SV-UNSUPPORTED-051";
        }));
    // A name listed twice in a non-ANSI port list is two ports connected to
    // the same object (IEEE 1800-2017 23.2.2.1), not a duplicate.
    assert(std::ranges::none_of(
        malformed_ports_diagnostics.diagnostics(), [](const auto& value) {
            return value.code == "FSIM-SV-SEM-003";
        }));
    // check_project() has destroyed its compile-local AST workspace.
    assert_signed_expression_retention(checked->systemverilog_hir);
    const auto negated_unit = std::ranges::find(
        checked->systemverilog_hir.units(),
        std::string { "semantic_hir_top" }, &fsim::semantic::sv::Unit::name);
    assert(negated_unit != checked->systemverilog_hir.units().end());
    const auto negated = fsim::semantic::make_specialized_hir_unit(*checked,
        negated_unit->id,
        std::span<const fsim::semantic::SpecializedHirActualIdentity> { });
    assert(negated);
    assert(negated->evaluate_integral_expression(
               negative_literal(checked->systemverilog_hir))
        == std::optional<std::int64_t> { -987654321 });
    const std::vector<std::optional<std::string>> expected_port_slots {
        std::string { "a" }, std::nullopt, std::string { "b" },
        std::nullopt };
    const auto port_slot_unit = std::ranges::find(
        checked->systemverilog_hir.units(),
        std::string { "port_slot_roundtrip" },
        &fsim::semantic::sv::Unit::name);
    assert(port_slot_unit != checked->systemverilog_hir.units().end());
    assert(port_slot_unit->port_slots
        && *port_slot_unit->port_slots == expected_port_slots);
    const auto external_probe = std::ranges::find_if(
        checked->systemverilog_hir.units(), [](const auto& unit) {
            return unit.name == "hir_external_probe" && unit.external;
        });
    const auto external_probe_definition = std::ranges::find_if(
        checked->systemverilog_hir.units(), [](const auto& unit) {
            return unit.name == "hir_external_probe" && !unit.external;
        });
    assert(external_probe != checked->systemverilog_hir.units().end());
    assert(external_probe_definition
        != checked->systemverilog_hir.units().end());
    assert(external_probe->kind == fsim::semantic::sv::UnitKind::module);
    assert(external_probe->scheduling_declaration);
    assert(external_probe->scheduling_declaration->prototype);
    assert(external_probe_definition->scheduling_declaration);
    assert(!external_probe_definition->scheduling_declaration->prototype);
    const auto configuration = std::ranges::find(
        checked->systemverilog_hir.units(),
        std::string { "semantic_hir_configuration" },
        &fsim::semantic::sv::Unit::name);
    assert(configuration != checked->systemverilog_hir.units().end());
    assert(configuration->kind
        == fsim::semantic::sv::UnitKind::configuration);
    assert(configuration->configuration);
    assert(configuration->configuration->source.valid());
    assert(configuration->configuration->origin.valid());
    assert(configuration->configuration->designs.size() == 1);
    assert(configuration->configuration->designs.front().library == "work");
    assert(configuration->configuration->designs.front().cell
        == "semantic_hir_top");
    assert(configuration->configuration->designs.front().target);
    assert(configuration->configuration->default_liblist
        == std::vector<std::string> { "work" });
    assert(configuration->configuration->rules.size() == 1);
    const auto& configuration_rule
        = configuration->configuration->rules.front();
    assert(configuration_rule.kind
        == fsim::semantic::sv::ConfigurationRuleKind::cell);
    assert(configuration_rule.selection
        == fsim::semantic::sv::ConfigurationSelectionKind::use);
    assert(configuration_rule.selector == "bus_if");
    assert(configuration_rule.use_library == "work");
    assert(configuration_rule.use_cell == "bus_if");
    assert(configuration_rule.target);
    assert(configuration_rule.source.valid()
        && configuration_rule.origin.valid());
    assert(std::ranges::any_of(
        checked->references(), [&](const auto& reference) {
            return reference.owner == configuration->id
                && reference.name == "semantic_hir_top"
                && reference.target
                    == configuration->configuration->designs.front().target;
        }));
    assert(std::ranges::any_of(
        checked->references(), [&](const auto& reference) {
            return reference.owner == configuration->id
                && reference.name == "bus_if"
                && reference.target == configuration_rule.target;
        }));
    const auto semantic_program = std::ranges::find_if(
        checked->semantics.units(), [](const auto& unit) {
            return unit.kind
                == fsim::semantic::UnitKind::systemverilog_program
                && unit.name == "semantic_hir_program";
        });
    assert(semantic_program != checked->semantics.units().end());
    const auto program_unit = std::ranges::find_if(
        checked->systemverilog_hir.units(), [](const auto& unit) {
            return unit.kind == fsim::semantic::sv::UnitKind::program
                && unit.name == "semantic_hir_program";
        });
    assert(program_unit != checked->systemverilog_hir.units().end());
    assert(program_unit->processes.size() == 2);
    const auto interface_unit = std::ranges::find_if(
        checked->systemverilog_hir.units(), [](const auto& unit) {
            return unit.kind == fsim::semantic::sv::UnitKind::interface && unit.name == "bus_if";
        });
    assert(interface_unit != checked->systemverilog_hir.units().end());
    assert(interface_unit->compilation.time_unit == "1ns");
    assert(interface_unit->compilation.time_precision == "1ps");
    assert(interface_unit->compilation.default_nettype == "tri0");
    assert(interface_unit->modports.size() == 1);
    assert(interface_unit->modports.front().members.size() == 5);
    assert(interface_unit->modports.front().members.back().kind
        == fsim::semantic::sv::ModportMemberKind::clocking);
    assert(interface_unit->dpi_declarations.empty());
    assert(interface_unit->clocking_blocks.size() == 1);
    const auto& clocking = interface_unit->clocking_blocks.front();
    assert(clocking.name == "cb");
    assert(clocking.event.size() == 1);
    assert(clocking.event.front().edge
        == fsim::semantic::sv::EdgeKind::positive);
    assert(clocking.default_input_skew);
    assert(clocking.default_input_skew->one_step);
    assert(clocking.default_output_skew);
    assert(clocking.default_output_skew->edge
        == fsim::semantic::sv::EdgeKind::negative);
    assert(clocking.default_output_skew->delay);
    assert(clocking.signals.size() == 1);
    assert(clocking.signals.front().name.spelling == "data");
    assert(clocking.source.valid() && clocking.origin.valid());
    assert(interface_unit->default_clocking);
    assert(interface_unit->default_clocking->block.spelling == "cb");
    assert(interface_unit->default_clocking->source.valid());
    assert(interface_unit->default_clocking->origin.valid());

    const auto declaration_for = [&](const std::string_view declaration_name) {
        return std::ranges::find_if(
            checked->systemverilog_hir.declarations(),
            [&](const auto& declaration) {
                return declaration.scope == interface_unit->scope
                    && declaration.name == declaration_name;
            });
    };
    const auto type_parameter = declaration_for("ITEM");
    const auto dynamic = declaration_for("dynamic_values");
    const auto bounded = declaration_for("bounded_values");
    const auto associative = declaration_for("scores");
    const auto unsigned_associative = declaration_for("unsigned_scores");
    const auto static_values = declaration_for("static_values");
    assert(type_parameter
        != checked->systemverilog_hir.declarations().end());
    assert(dynamic != checked->systemverilog_hir.declarations().end());
    assert(bounded != checked->systemverilog_hir.declarations().end());
    assert(associative != checked->systemverilog_hir.declarations().end());
    assert(unsigned_associative
        != checked->systemverilog_hir.declarations().end());
    assert(static_values
        != checked->systemverilog_hir.declarations().end());
    assert(type_parameter->form
        == fsim::semantic::sv::DeclarationForm::type_parameter);
    assert(type_parameter->declared_type && type_parameter->default_type);
    assert(dynamic->type->container_form
        == fsim::semantic::sv::TypeForm::dynamic_array);
    assert(bounded->type->container_form
        == fsim::semantic::sv::TypeForm::queue);
    assert(bounded->type->queue_maximum);
    assert(associative->type->container_form
        == fsim::semantic::sv::TypeForm::associative_array);
    assert(associative->type->associative_index);
    // Linked package references include their effective library identity.
    assert(associative->type->associative_index->spelling
        == "work::values::key_t");
    assert(associative->type->associative_index_metadata);
    assert(associative->type->associative_index_metadata->target.spelling
        == "work::values::key_t");
    assert(associative->type->associative_index_metadata->signed_value);
    assert(associative->type->associative_index_metadata->executable_width
        == 4U);
    assert(unsigned_associative->type->associative_index_metadata);
    assert(unsigned_associative->type->associative_index_metadata->target.spelling
        == "work::values::unsigned_key_t");
    assert(!unsigned_associative->type->associative_index_metadata->signed_value);
    assert(unsigned_associative->type->associative_index_metadata->executable_width
        == 4U);
    assert(static_values->type->container_form
        == fsim::semantic::sv::TypeForm::static_array);
    assert(static_values->type->unpacked_dimensions.size() == 1);

    const auto state_type = std::ranges::find_if(
        checked->systemverilog_hir.types(), [](const auto& type) {
            return type.name == "state_t";
        });
    const auto packet_type = std::ranges::find_if(
        checked->systemverilog_hir.types(), [](const auto& type) {
            return type.name == "packet_t";
        });
    const auto unsigned_key_type = std::ranges::find_if(
        checked->systemverilog_hir.types(), [](const auto& type) {
            return type.name == "unsigned_key_t";
        });
    const auto unsigned_score_array_type = std::ranges::find_if(
        checked->systemverilog_hir.types(), [](const auto& type) {
            return type.name == "unsigned_score_array_t";
        });
    const auto ordinary_type = std::ranges::find_if(
        checked->systemverilog_hir.types(), [](const auto& type) {
            return type.name == "ordinary_t";
        });
    const auto tagged_type = std::ranges::find_if(
        checked->systemverilog_hir.types(), [](const auto& type) {
            return type.name == "tagged_t";
        });
    const auto initialized_type = std::ranges::find_if(
        checked->systemverilog_hir.types(), [](const auto& type) {
            return type.name == "initialized_t";
        });
    const auto byte_net_type = std::ranges::find_if(
        checked->systemverilog_hir.types(), [](const auto& type) {
            return type.name == "byte_net";
        });
    assert(state_type != checked->systemverilog_hir.types().end());
    assert(packet_type != checked->systemverilog_hir.types().end());
    const auto typed_packet_pattern = std::ranges::find_if(
        checked->systemverilog_hir.expressions(), [](const auto& expression) {
            return expression.kind
                    == fsim::semantic::sv::ExpressionKind::assignment_pattern
                && expression.nominal_type == "packet_t"
                && expression.nominal_type_target.has_value();
        });
    assert(typed_packet_pattern
        != checked->systemverilog_hir.expressions().end());
    assert(typed_packet_pattern->nominal_type_target == packet_type->id);
    assert(unsigned_key_type != checked->systemverilog_hir.types().end());
    assert(unsigned_score_array_type
        != checked->systemverilog_hir.types().end());
    assert(unsigned_score_array_type->container);
    assert(unsigned_score_array_type->container->associative_index);
    assert(unsigned_score_array_type->container->associative_index
                ->target.target
        == unsigned_key_type->id);
    assert(!unsigned_score_array_type->container->associative_index
                ->signed_value
        && unsigned_score_array_type->container->associative_index
                ->executable_width
            == 4U);
    assert(ordinary_type != checked->systemverilog_hir.types().end());
    assert(tagged_type != checked->systemverilog_hir.types().end());
    assert(initialized_type != checked->systemverilog_hir.types().end());
    assert(byte_net_type != checked->systemverilog_hir.types().end());
    assert(state_type->form == fsim::semantic::sv::TypeForm::enumeration);
    assert(state_type->enumeration_literals.size() == 2);
    assert(packet_type->form
        == fsim::semantic::sv::TypeForm::packed_structure);
    assert(packet_type->members.size() == 2);
    assert(ordinary_type->form
        == fsim::semantic::sv::TypeForm::packed_union);
    assert(ordinary_type->members.size() == 2);
    assert(tagged_type->form
        == fsim::semantic::sv::TypeForm::tagged_union);
    assert(tagged_type->members.size() == 2);
    assert(initialized_type->members.size() == 2);
    assert(initialized_type->members[0].initializer);
    assert(initialized_type->members[1].initializer);
    assert(byte_net_type->form
        == fsim::semantic::sv::TypeForm::packed_integral);
    assert(byte_net_type->base.executable_width == 8);
    assert(byte_net_type->base.four_state);
    assert(byte_net_type->resolution_function == "values::resolve_byte");
    const auto byte_net_declaration = std::ranges::find_if(
        checked->systemverilog_hir.declarations(),
        [&](const auto& declaration) {
            return declaration.id == byte_net_type->declaration;
        });
    assert(byte_net_declaration
        != checked->systemverilog_hir.declarations().end());
    assert(byte_net_declaration->form
        == fsim::semantic::sv::DeclarationForm::nettype_declaration);

    const auto values_package = std::ranges::find_if(
        checked->systemverilog_hir.units(), [](const auto& unit) {
            return unit.name == "values";
        });
    assert(values_package != checked->systemverilog_hir.units().end());
    assert(values_package->dpi_declarations.size() == 1);
    const auto& package_dpi = values_package->dpi_declarations.front();
    assert(package_dpi.direction
        == fsim::semantic::sv::DpiDirection::import);
    assert(package_dpi.owner_kind
        == fsim::semantic::sv::DpiOwnerKind::design_unit);
    assert(package_dpi.qualifier
        == fsim::semantic::sv::DpiQualifier::pure);
    assert(package_dpi.systemverilog_name == "c_abs");
    assert(package_dpi.formals.size() == 1);
    assert(!package_dpi.return_type_tokens.empty());
    assert(!package_dpi.formals.front().type_tokens.empty());
    // An import's profile holds its declared types, typed at analysis
    // (IEEE 1800-2023 35.5.6): `int c_abs(input int value)`.
    assert(package_dpi.resolved_profile);
    assert(package_dpi.resolved_profile->return_type);
    assert(package_dpi.resolved_profile->return_type->builtin
        == fsim::support::SystemVerilogBuiltinType::int_type);
    assert(package_dpi.resolved_profile->formals.size() == 1U);
    assert(package_dpi.resolved_profile->formals.front().type.builtin
        == fsim::support::SystemVerilogBuiltinType::int_type);
    assert(package_dpi.resolved_profile->formals.front().direction
        == fsim::semantic::sv::Direction::input);
    assert(package_dpi.source.valid() && package_dpi.origin.valid());
    assert(values_package->coverage.size() == 1);
    const auto& packet_group = values_package->coverage.front();
    assert(packet_group.owner_kind
        == fsim::semantic::sv::CovergroupOwnerKind::design_unit);
    assert(packet_group.name == "packet_group");
    assert(packet_group.canonical_identity
        == "work.values::packet_group");
    assert(packet_group.formals.size() == 1);
    const auto packet_group_type_token = std::ranges::find(
        packet_group.formals.front().type_tokens,
        std::string { "int" },
        &fsim::semantic::sv::SourceToken::text);
    assert(packet_group_type_token
        != packet_group.formals.front().type_tokens.end());
    const auto packet_group_type_expansions = semantic_expansion_stack(
        checked->semantics, packet_group_type_token->source);
    assert(std::ranges::any_of(
        packet_group_type_expansions, [](const auto& expansion) {
            return expansion.find("macro `FSIM_COVERGROUP_FORMAL_TYPE'")
                != std::string::npos;
        }));
    const auto projected_packet_group
        = fsim::app::application_detail::
            project_systemverilog_covergroup_declaration(
                packet_group, checked->semantics);
    const auto type_token_offset = static_cast<std::size_t>(
        std::distance(packet_group.formals.front().type_tokens.begin(),
            packet_group_type_token));
    assert(projected_packet_group.formals.size() == 1);
    assert(type_token_offset
        < projected_packet_group.formals.front().type_tokens.size());
    assert_projected_source_token(
        *packet_group_type_token,
        projected_packet_group.formals.front()
            .type_tokens[type_token_offset],
        checked->semantics);
    assert(packet_group.sampling);
    assert(packet_group.sampling->kind
        == fsim::semantic::sv::CovergroupSamplingKind::with_function_sample);
    assert(packet_group.sampling->formals.size() == 1);
    assert(packet_group.option_assignments.size() == 2);
    assert(packet_group.items.size() == 2);
    assert(packet_group.items[0].kind
        == fsim::semantic::sv::CoverageItemKind::coverpoint);
    assert(packet_group.items[0].bins.size() == 3);
    assert(packet_group.items[0].bins[1].kind
        == fsim::semantic::sv::CoverageBinKind::ignore);
    assert(packet_group.items[0].bins[2].kind
        == fsim::semantic::sv::CoverageBinKind::illegal);
    assert(packet_group.items[1].kind
        == fsim::semantic::sv::CoverageItemKind::cross);
    assert(packet_group.items[1].cross_operands.size() == 2);
    assert(packet_group.items[1].cross_operands[0]
        .resolved_declaration_index == 0);
    assert(!packet_group.items[0].references.empty());
    assert(packet_group.source.valid() && packet_group.origin.valid());
    assert(packet_group.items[0].source.valid());
    assert(packet_group.items[0].origin.valid());
    assert(packet_group.items[0].bins[0].source.valid());
    assert(packet_group.items[0].bins[0].origin.valid());

    const auto coverage_class = std::ranges::find_if(
        checked->systemverilog_hir.classes(), [](const auto& declaration) {
            return declaration.name == "coverage_holder";
        });
    assert(coverage_class != checked->systemverilog_hir.classes().end());
    assert(coverage_class->covergroups.size() == 1);
    assert(coverage_class->covergroups.front().owner_kind
        == fsim::semantic::sv::CovergroupOwnerKind::class_declaration);
    assert(coverage_class->covergroups.front().name == "class_group");
    assert(values_package->lets.size() == 1);
    const auto& package_let = values_package->lets.front();
    assert(package_let.name == "merge_mask");
    assert(package_let.ports.size() == 2);
    assert(package_let.ports[0].type);
    assert(package_let.ports[0].type->target.spelling == "logic");
    assert(package_let.ports[0].type->packed_range);
    assert(package_let.ports[0].type->packed_range->left == 7);
    assert(package_let.ports[0].type->packed_range->right == 0);
    assert(package_let.ports[1].default_value);
    assert(package_let.expression.valid());
    assert(package_let.source.valid());
    assert(package_let.origin.valid());

    const auto top = std::ranges::find_if(
        checked->systemverilog_hir.units(), [](const auto& unit) {
            return unit.name == "semantic_hir_top";
        });
    assert(top != checked->systemverilog_hir.units().end());
    const auto timing_fixture = std::ranges::find_if(
        checked->systemverilog_hir.units(), [](const auto& unit) {
            return unit.name == "timing_hir_fixture";
        });
    assert(timing_fixture != checked->systemverilog_hir.units().end());
    assert(timing_fixture->timing.size() == 1);
    const auto& timing = timing_fixture->timing.front();
    assert(timing.source.valid() && timing.origin.valid());
    assert(timing.specparams.size() == 2);
    const auto& path_specparam = timing.specparams.front();
    assert(path_specparam.name == "t_path");
    assert(path_specparam.value.valid());
    assert(path_specparam.minimum && path_specparam.minimum->valid());
    assert(path_specparam.typical && path_specparam.typical->valid());
    assert(path_specparam.maximum && path_specparam.maximum->valid());
    assert(path_specparam.source.valid() && path_specparam.origin.valid());
    const auto& pulse_specparam = timing.specparams.back();
    assert(pulse_specparam.path_pulse);
    assert(pulse_specparam.path_pulse_error_limit);
    assert(pulse_specparam.path_pulse_reject_delay);
    assert(pulse_specparam.path_pulse_error_delay);
    assert(timing.module_paths.size() == 1);
    const auto& module_path = timing.module_paths.front();
    assert(module_path.kind
        == fsim::semantic::sv::ModulePathKind::parallel);
    assert(module_path.source_edge
        == fsim::semantic::sv::SpecifyEdge::positive);
    assert(module_path.polarity
        == fsim::semantic::sv::PathPolarity::positive);
    assert(module_path.sources.size() == 1);
    assert(module_path.destinations.size() == 1);
    assert(module_path.destination_data_source);
    assert(module_path.delays.size() == 2);
    assert(module_path.source.valid() && module_path.origin.valid());
    assert(timing.pulse_declarations.size() == 2);
    assert(timing.pulse_declarations.front().style
        == fsim::semantic::sv::PulseStyle::ondetect);
    assert(timing.pulse_declarations.front().controls_style);
    assert(timing.pulse_declarations.back().show_cancelled);
    assert(timing.timing_checks.size() == 1);
    const auto& timing_check = timing.timing_checks.front();
    assert(timing_check.kind
        == fsim::semantic::sv::TimingCheckKind::setup);
    assert(timing_check.reference_event.expression.valid());
    assert(timing_check.reference_event.edge
        == fsim::semantic::sv::SpecifyEdge::positive);
    assert(timing_check.data_event);
    assert(timing_check.data_event->expression.valid());
    assert(timing_check.data_event->edge
        == fsim::semantic::sv::SpecifyEdge::positive);
    assert(timing_check.data_event->condition);
    assert(timing_check.limits.size() == 1);
    assert(timing_check.normalized_limits.size() == 1);
    assert(timing_check.notifier);
    assert(timing_check.source.valid() && timing_check.origin.valid());
    const auto coverage_instance = std::ranges::find_if(
        checked->systemverilog_hir.covergroup_instances(),
        [](const auto& instance) {
            return instance.name == "coverage_monitor";
        });
    assert(coverage_instance
        != checked->systemverilog_hir.covergroup_instances().end());
    assert(coverage_instance->owner_identity
        == "work.semantic_hir_top");
    assert(coverage_instance->declaration_identity
        == packet_group.canonical_identity);
    assert(!coverage_instance->specialization_identity.empty());
    assert(!coverage_instance->runtime_identity.empty());
    assert(coverage_instance->constructor_actuals.size() == 1);
    assert(coverage_instance->initial_option_state.size() == 2);
    assert(coverage_instance->sample_calls.size() == 1);
    assert(coverage_instance->sample_calls.front().actuals.size() == 1);
    assert(coverage_instance->cross_inventory_initialized);
    assert(!coverage_instance->cross_bin_state.empty());
    assert(coverage_instance->bin_hits.empty());
    assert(coverage_instance->transition_progress.empty());
    assert(coverage_instance->previous_samples.empty());
    assert(coverage_instance->illegal_bin_reports.empty());
    assert(coverage_instance->source.valid());
    assert(coverage_instance->origin.valid());
    assert(coverage_instance->owner_scope == top->scope);
    const auto class_coverage_instance = std::ranges::find_if(
        checked->systemverilog_hir.covergroup_instances(),
        [](const auto& instance) {
            return instance.class_member_template
                && instance.name == "class_group";
        });
    assert(class_coverage_instance
        != checked->systemverilog_hir.covergroup_instances().end());
    assert(class_coverage_instance->owner_scope.valid());
    assert(class_coverage_instance->owner_scope != top->scope);
    assert(checked->systemverilog_hir.dpi_declarations().size() == 1);
    const auto& compilation_dpi =
        checked->systemverilog_hir.dpi_declarations().front();
    assert(compilation_dpi.owner_kind
        == fsim::semantic::sv::DpiOwnerKind::compilation_unit);
    assert(compilation_dpi.qualifier
        == fsim::semantic::sv::DpiQualifier::context);
    assert(compilation_dpi.systemverilog_name == "unit_add");
    assert(compilation_dpi.c_identifier
        && *compilation_dpi.c_identifier == "unit_c_add");
    assert(compilation_dpi.formals.size() == 2);
    assert(compilation_dpi.profile_source.valid());
    assert(compilation_dpi.source.valid() && compilation_dpi.origin.valid());
    assert(compilation_dpi.owner_scope.valid());
    const auto& compilation_scope = checked->semantics.scopes().at(
        compilation_dpi.owner_scope.value());
    assert(compilation_scope.unit.valid());
    const auto& semantic_compilation_unit = checked->semantics.units().at(
        compilation_scope.unit.value());
    assert(semantic_compilation_unit.kind
        == fsim::semantic::UnitKind::systemverilog_compilation_unit);
    assert(top->imports.size() == 1);
    assert(top->aliases.size() == 1);
    assert(top->aliases.front().terminals.size() == 2);
    assert(top->aliases.front().source.valid());
    assert(top->aliases.front().origin.valid());
    assert(top->lets.size() == 1);
    assert(top->lets.front().name == "local_bias");
    assert(top->lets.front().ports.size() == 1);
    assert(top->lets.front().ports.front().default_value);
    assert(top->lets.front().expression.valid());
    assert(top->instances.size() == 1);
    const auto retained_assertion = std::ranges::find_if(
        top->assertion_declarations, [](const auto& declaration) {
            return declaration.name == "request_then_ready";
        });
    assert(retained_assertion != top->assertion_declarations.end());
    assert(retained_assertion->kind
        == fsim::semantic::sv::AssertionDeclarationKind::sequence);
    assert(retained_assertion->formals.size() == 1);
    assert(retained_assertion->sequence_expression);
    assert(!retained_assertion->sequence_expression->delays.empty());
    assert(retained_assertion->source.valid());
    assert(retained_assertion->origin.valid());
    assert(top->checker_instances.size() == 1);
    assert(top->checker_instances.front().name == "checker_instance");
    assert(top->checker_instances.front().declaration.spelling
        == "ready_checker");
    assert(top->checker_instances.front().connections.size() == 1);
    assert(top->checker_instances.front().connections.front().formal_name
        == "observed");
    assert(top->checker_instances.front().source.valid());
    assert(top->checker_instances.front().origin.valid());
    assert(top->generates.size() == 3);
    const auto& explicit_generate = top->generates[0];
    const auto& direct_generate = top->generates[1];
    const auto& alternative_generate = top->generates[2];
    assert(checked->semantics.scopes().at(
               explicit_generate.scope.value()).name == "generated");
    assert(direct_generate.scope == top->scope);
    assert(direct_generate.nested.size() == 1);
    assert(checked->semantics.scopes().at(
               direct_generate.nested.front().scope.value()).name
        == "genblk2");
    assert(alternative_generate.label == "genblk3");
    assert(checked->semantics.scopes().at(
               alternative_generate.scope.value()).name == "genblk3");
    assert(alternative_generate.nested.size() == 1);
    assert(alternative_generate.nested.front().scope
        == alternative_generate.scope);
    assert(top->concurrent_assertions.size() == 5);
    // The initial block, the assertions' processes and the initialization
    // of coverage_monitor's options from its constructor actual
    // (`option.weight = seed`, IEEE 1800-2023 19.7).
    assert(top->processes.size()
        == 2U + top->concurrent_assertions.size());
    const auto& ready_assertion = top->concurrent_assertions[0];
    const auto& assumption = top->concurrent_assertions[1];
    const auto& cover = top->concurrent_assertions[2];
    const auto& sequence_cover = top->concurrent_assertions[3];
    const auto& restriction = top->concurrent_assertions[4];
    assert(ready_assertion.kind
        == fsim::semantic::sv::ConcurrentAssertionKind::assertion);
    assert(ready_assertion.form
        == fsim::semantic::sv::ConcurrentAssertionForm::property);
    assert(ready_assertion.name == "ready_check");
    assert(ready_assertion.explicit_label);
    assert(ready_assertion.coverage_slot == 0);
    assert(ready_assertion.has_pass_action);
    assert(ready_assertion.has_failure_action);
    assert(std::ranges::any_of(ready_assertion.pass_action_tokens,
        [](const auto& token) { return token.text == "$display"; }));
    assert(std::ranges::any_of(ready_assertion.failure_action_tokens,
        [](const auto& token) { return token.text == "$error"; }));
    assert(ready_assertion.sampling_region
        == fsim::semantic::sv::AssertionRegion::preponed);
    assert(ready_assertion.evaluation_region
        == fsim::semantic::sv::AssertionRegion::observed);
    assert(ready_assertion.action_region
        == fsim::semantic::sv::AssertionRegion::reactive);
    assert(ready_assertion.observers.callback_on_failure);
    assert(ready_assertion.observers.debugger_visible);
    assert(ready_assertion.observers.trace_visible);
    assert(ready_assertion.observers.coverage_enabled);
    assert(ready_assertion.label_source);
    assert(ready_assertion.pass_action_source);
    assert(ready_assertion.failure_action_source);
    assert(ready_assertion.source.valid());
    assert(ready_assertion.origin.valid());
    assert(assumption.kind
        == fsim::semantic::sv::ConcurrentAssertionKind::assumption);
    assert(assumption.name == "$assertion$2");
    assert(!assumption.explicit_label);
    assert(!assumption.has_pass_action);
    assert(assumption.has_failure_action);
    assert(assumption.coverage_slot == 1);
    assert(cover.kind
        == fsim::semantic::sv::ConcurrentAssertionKind::cover);
    assert(cover.form
        == fsim::semantic::sv::ConcurrentAssertionForm::property);
    assert(!cover.observers.callback_on_failure);
    assert(cover.coverage_slot == 2);
    assert(sequence_cover.kind
        == fsim::semantic::sv::ConcurrentAssertionKind::cover);
    assert(sequence_cover.form
        == fsim::semantic::sv::ConcurrentAssertionForm::sequence);
    assert(sequence_cover.name == "ready_sequence");
    assert(sequence_cover.coverage_slot == 3);
    assert(restriction.kind
        == fsim::semantic::sv::ConcurrentAssertionKind::restriction);
    assert(!restriction.observers.callback_on_failure);
    assert(restriction.coverage_slot == 4);
    assert(checked->systemverilog_hir.processes().size()
        == 4U + top->concurrent_assertions.size());
    const auto& process = checked->systemverilog_hir.processes()[top->processes.front().value()];
    assert(process.kind == fsim::semantic::sv::ProcessKind::initial);
    assert(process.statements.size() == 1);
    const auto statement_for = [&](const fsim::semantic::StatementId id)
        -> const fsim::semantic::sv::Statement& {
        const auto found = std::ranges::find_if(
            checked->systemverilog_hir.statements(),
            [&](const auto& statement) { return statement.id == id; });
        assert(found != checked->systemverilog_hir.statements().end());
        return *found;
    };
    const auto& executable = statement_for(process.statements.front());
    assert(executable.kind == fsim::semantic::sv::StatementKind::block);
    assert(executable.nested_scope);
    assert(executable.declarations.size() == 1);
    const auto has_statement_kind = [&](const auto kind) {
        return std::ranges::any_of(
            executable.statements, [&](const auto id) {
                return statement_for(id).kind == kind;
            });
    };
    assert(has_statement_kind(
        fsim::semantic::sv::StatementKind::container_method));
    assert(has_statement_kind(fsim::semantic::sv::StatementKind::fork));
    assert(has_statement_kind(
        fsim::semantic::sv::StatementKind::wait_fork));
    assert(has_statement_kind(
        fsim::semantic::sv::StatementKind::disable));
    assert(has_statement_kind(
        fsim::semantic::sv::StatementKind::event_control));
    assert(has_statement_kind(
        fsim::semantic::sv::StatementKind::selection));
    assert(has_statement_kind(
        fsim::semantic::sv::StatementKind::assertion));
    assert(has_statement_kind(
        fsim::semantic::sv::StatementKind::file_display));
    assert(has_statement_kind(
        fsim::semantic::sv::StatementKind::file_flush));
    assert(has_statement_kind(
        fsim::semantic::sv::StatementKind::file_close));
    const auto fork_id = *std::ranges::find_if(
        executable.statements, [&](const auto id) {
            return statement_for(id).kind
                == fsim::semantic::sv::StatementKind::fork;
        });
    const auto& fork = statement_for(fork_id);
    assert(fork.fork_join == fsim::semantic::sv::ForkJoinKind::any);
    assert(!fork.fork_isolate_register_frame);
    assert(fork.nested_scope && fork.statements.size() == 2);
    const auto selection_id = *std::ranges::find_if(
        executable.statements, [&](const auto id) {
            return statement_for(id).kind
                == fsim::semantic::sv::StatementKind::selection;
        });
    const auto& selection = statement_for(selection_id);
    assert(selection.case_qualifier
        == fsim::semantic::sv::CaseQualifier::unique);
    assert(selection.case_alternatives.size() == 2);
    assert(std::ranges::any_of(
        checked->systemverilog_hir.expressions(), [](const auto& expression) {
            return expression.kind
                == fsim::semantic::sv::ExpressionKind::assignment_pattern
                && expression.associations.size() == 2;
        }));
    assert(checked->systemverilog_hir.expressions().size() > 64U);
    assert(checked->semantics.expression_identities().size()
        == checked->systemverilog_hir.expressions().size());
    assert(checked->semantics.statement_identities().size()
        == checked->systemverilog_hir.statements().size());
    const auto sample = std::ranges::find_if(
        checked->systemverilog_hir.declarations(), [](const auto& declaration) {
            return declaration.form
                == fsim::semantic::sv::DeclarationForm::function
                && declaration.name == "sample";
        });
    const auto drive = std::ranges::find_if(
        checked->systemverilog_hir.declarations(), [](const auto& declaration) {
            return declaration.form == fsim::semantic::sv::DeclarationForm::task
                && declaration.name == "drive";
        });
    assert(sample != checked->systemverilog_hir.declarations().end());
    assert(drive != checked->systemverilog_hir.declarations().end());
    assert(!sample->statements.empty() && !drive->statements.empty());
    const auto retained_unit = interface_unit->id;
    const auto retained_type = state_type->id;
    const auto retained_process = process.id;
    const auto retained_expression_count = checked->systemverilog_hir.expressions().size();
    const auto retained_alias_terminals = top->aliases.front().terminals;
    const auto retained_package_let_expression = package_let.expression;
    const auto isolated_fork_count = [](const auto& hir) {
        return std::ranges::count_if(
            hir.statements(), [](const auto& statement) {
                return statement.kind
                    == fsim::semantic::sv::StatementKind::fork
                    && statement.fork_isolate_register_frame;
            });
    };
    const auto isolated_forks
        = isolated_fork_count(checked->systemverilog_hir);
    assert(isolated_forks > 0);
    fsim::diagnostic::Engine hir_state_diagnostics;
    const auto hir_state = fsim::app::serialize_systemverilog_constraint_hir_state(
        checked->systemverilog_hir, checked->semantics,
        hir_state_diagnostics);
    assert(hir_state && !hir_state_diagnostics.has_error());
    const auto restored_hir = fsim::app::deserialize_systemverilog_constraint_hir_state(
        *hir_state, "systemverilog-hir-state",
        checked->semantics, hir_state_diagnostics);
    assert(restored_hir && !hir_state_diagnostics.has_error());
    assert(isolated_fork_count(*restored_hir) == isolated_forks);
    fsim::diagnostic::Engine compiled_bundle_diagnostics;
    const auto bundle_source_mappings
        = fsim::app::application_detail::compiled_cache_source_mappings(
            *checked, config.base_directory, compiled_bundle_diagnostics);
    if (!bundle_source_mappings
        || compiled_bundle_diagnostics.has_error()) {
        fsim::diagnostic::print_text(
            std::cerr, compiled_bundle_diagnostics);
    }
    assert(bundle_source_mappings
        && !compiled_bundle_diagnostics.has_error());
    const auto bundle_sources_relocated
        = fsim::app::application_detail::relocate_compiled_design_sources(
            *checked, *bundle_source_mappings, compiled_bundle_diagnostics);
    if (!bundle_sources_relocated) {
        fsim::diagnostic::print_text(
            std::cerr, compiled_bundle_diagnostics);
    }
    assert(bundle_sources_relocated
        && !compiled_bundle_diagnostics.has_error());
    const auto compiled_bundle = fsim::app::serialize_compiled_hir_bundle(
        *checked, compiled_bundle_diagnostics);
    assert(compiled_bundle && !compiled_bundle_diagnostics.has_error());
    const auto restored_compiled_bundle
        = fsim::app::deserialize_compiled_hir_bundle(
            *compiled_bundle, "isolated-fork-compiled-hir-bundle",
            compiled_bundle_diagnostics);
    assert(restored_compiled_bundle
        && !compiled_bundle_diagnostics.has_error());
    assert(isolated_fork_count(
               restored_compiled_bundle->systemverilog_hir)
        == isolated_forks);
    const auto restored_typed_packet_pattern = std::ranges::find(
        restored_hir->expressions(), typed_packet_pattern->id,
        &fsim::semantic::sv::Expression::id);
    assert(restored_typed_packet_pattern
        != restored_hir->expressions().end());
    assert(restored_typed_packet_pattern->nominal_type
        == typed_packet_pattern->nominal_type);
    assert(restored_typed_packet_pattern->nominal_type_target
        == typed_packet_pattern->nominal_type_target);
    assert(restored_typed_packet_pattern->nominal_type_target
        == packet_type->id);
    std::string schema8_hir_state { "FSIMSVCH" };
    append_u32(schema8_hir_state, 8U);
    schema8_hir_state.append(hir_state->data() + 12U, hir_state->size() - 12U);
    fsim::diagnostic::Engine schema8_hir_diagnostics;
    assert(!fsim::app::deserialize_systemverilog_constraint_hir_state(
        schema8_hir_state, "systemverilog-hir-schema-8",
        checked->semantics, schema8_hir_diagnostics));
    assert(schema8_hir_diagnostics.has_error());
    std::string schema12_hir_state { "FSIMSVCH" };
    append_u32(schema12_hir_state, 12U);
    schema12_hir_state.append(
        hir_state->data() + 12U, hir_state->size() - 12U);
    fsim::diagnostic::Engine schema12_hir_diagnostics;
    assert(!fsim::app::deserialize_systemverilog_constraint_hir_state(
        schema12_hir_state, "systemverilog-hir-schema-12",
        checked->semantics, schema12_hir_diagnostics));
    assert(schema12_hir_diagnostics.has_error());
    std::string schema13_hir_state { "FSIMSVCH" };
    append_u32(schema13_hir_state, 13U);
    schema13_hir_state.append(
        hir_state->data() + 12U, hir_state->size() - 12U);
    fsim::diagnostic::Engine schema13_hir_diagnostics;
    assert(!fsim::app::deserialize_systemverilog_constraint_hir_state(
        schema13_hir_state, "systemverilog-hir-schema-13",
        checked->semantics, schema13_hir_diagnostics));
    assert(schema13_hir_diagnostics.has_error());
    assert_signed_expression_retention(*restored_hir);
    const auto restored_top = std::ranges::find_if(
        restored_hir->units(), [](const auto& unit) {
            return unit.name == "semantic_hir_top";
        });
    const auto restored_values = std::ranges::find_if(
        restored_hir->units(), [](const auto& unit) {
            return unit.name == "values";
        });
    const auto restored_external_probe = std::ranges::find_if(
        restored_hir->units(), [](const auto& unit) {
            return unit.name == "hir_external_probe" && unit.external;
        });
    const auto restored_configuration = std::ranges::find(
        restored_hir->units(),
        std::string { "semantic_hir_configuration" },
        &fsim::semantic::sv::Unit::name);
    assert(restored_top != restored_hir->units().end());
    assert(restored_values != restored_hir->units().end());
    assert(restored_external_probe != restored_hir->units().end());
    assert(restored_configuration != restored_hir->units().end());
    const auto restored_interface = std::ranges::find(
        restored_hir->units(), std::string { "bus_if" },
        &fsim::semantic::sv::Unit::name);
    assert(restored_interface != restored_hir->units().end());
    const auto restored_unsigned_score_array_type = std::ranges::find_if(
        restored_hir->types(), [](const auto& type) {
            return type.name == "unsigned_score_array_t";
        });
    assert(restored_unsigned_score_array_type
        != restored_hir->types().end());
    assert(restored_unsigned_score_array_type->container);
    assert(restored_unsigned_score_array_type->container->associative_index
        == unsigned_score_array_type->container->associative_index);
    assert(!restored_unsigned_score_array_type->container
                ->associative_index->signed_value
        && restored_unsigned_score_array_type->container
               ->associative_index->executable_width
            == 4U);
    const auto restored_associative = std::ranges::find_if(
        restored_hir->declarations(), [&](const auto& declaration) {
            return declaration.scope == restored_interface->scope
                && declaration.name == "scores";
        });
    const auto restored_unsigned_associative = std::ranges::find_if(
        restored_hir->declarations(), [&](const auto& declaration) {
            return declaration.scope == restored_interface->scope
                && declaration.name == "unsigned_scores";
        });
    assert(restored_associative != restored_hir->declarations().end());
    assert(restored_unsigned_associative
        != restored_hir->declarations().end());
    assert(restored_associative->type->associative_index_metadata
        == associative->type->associative_index_metadata);
    assert(restored_unsigned_associative->type->associative_index_metadata
        == unsigned_associative->type->associative_index_metadata);
    assert(!restored_unsigned_associative->type
                ->associative_index_metadata->signed_value
        && restored_unsigned_associative->type
               ->associative_index_metadata->executable_width
            == 4U);
    const auto restored_port_slot_unit = std::ranges::find(
        restored_hir->units(), std::string { "port_slot_roundtrip" },
        &fsim::semantic::sv::Unit::name);
    assert(restored_port_slot_unit != restored_hir->units().end());
    assert(restored_port_slot_unit->port_slots
        && *restored_port_slot_unit->port_slots == expected_port_slots);
    assert(restored_configuration->configuration);
    assert(restored_configuration->configuration->designs.front().target
        == configuration->configuration->designs.front().target);
    assert(restored_configuration->configuration->rules.front().target
        == configuration_rule.target);
    assert(restored_external_probe->scheduling_declaration);
    assert(restored_external_probe->scheduling_declaration->prototype);
    const auto restored_timing_fixture = std::ranges::find_if(
        restored_hir->units(), [](const auto& unit) {
            return unit.name == "timing_hir_fixture";
        });
    assert(restored_timing_fixture != restored_hir->units().end());
    assert(restored_timing_fixture->timing.size() == 1);
    const auto& restored_timing
        = restored_timing_fixture->timing.front();
    assert(restored_timing.specparams.size() == timing.specparams.size());
    assert(restored_timing.module_paths.size()
        == timing.module_paths.size());
    assert(restored_timing.pulse_declarations.size()
        == timing.pulse_declarations.size());
    assert(restored_timing.timing_checks.size()
        == timing.timing_checks.size());
    assert(restored_timing.module_paths.front().source_edge
        == module_path.source_edge);
    assert(restored_timing.timing_checks.front().notifier
        == timing_check.notifier);
    assert(restored_hir->dpi_declarations().size() == 1);
    assert(restored_hir->dpi_declarations().front().systemverilog_name
        == "unit_add");
    assert(restored_hir->dpi_declarations().front().owner_scope
        == compilation_dpi.owner_scope);
    assert(restored_top->assertion_declarations.size()
        == top->assertion_declarations.size());
    assert(restored_top->checker_instances.size() == 1);
    assert(restored_values->coverage.size() == 1);
    assert(restored_values->coverage.front().items.size() == 2);
    const auto& restored_packet_group
        = restored_values->coverage.front();
    assert(restored_packet_group.formals.size() == 1);
    const auto& restored_formal_type_tokens
        = restored_packet_group.formals.front().type_tokens;
    assert(restored_formal_type_tokens.size()
        == packet_group.formals.front().type_tokens.size());
    for (std::size_t index = 0;
         index < restored_formal_type_tokens.size(); ++index) {
        const auto& original
            = packet_group.formals.front().type_tokens[index];
        const auto& restored = restored_formal_type_tokens[index];
        assert(restored.kind == original.kind);
        assert(restored.text == original.text);
        assert(restored.source == original.source);
        assert(restored.generated_text == original.generated_text);
    }
    const auto restored_macro_type_token = std::ranges::find(
        restored_formal_type_tokens,
        std::string { "int" },
        &fsim::semantic::sv::SourceToken::text);
    assert(restored_macro_type_token
        != restored_formal_type_tokens.end());
    assert(restored_macro_type_token->source
        == packet_group_type_token->source);
    const auto restored_projected_packet_group
        = fsim::app::application_detail::
            project_systemverilog_covergroup_declaration(
                restored_packet_group, checked->semantics);
    const auto restored_type_token_offset = static_cast<std::size_t>(
        std::distance(restored_formal_type_tokens.begin(),
            restored_macro_type_token));
    assert(restored_type_token_offset
        < restored_projected_packet_group.formals.front()
              .type_tokens.size());
    assert_projected_source_token(
        *restored_macro_type_token,
        restored_projected_packet_group.formals.front()
            .type_tokens[restored_type_token_offset],
        checked->semantics);
    assert(restored_hir->covergroup_instances().size()
        == checked->systemverilog_hir.covergroup_instances().size());
    const auto restored_coverage_instance = std::ranges::find_if(
        restored_hir->covergroup_instances(), [](const auto& instance) {
            return instance.name == "coverage_monitor";
        });
    assert(restored_coverage_instance
        != restored_hir->covergroup_instances().end());
    assert(restored_coverage_instance->owner_scope
        == coverage_instance->owner_scope);
    assert(restored_coverage_instance->constructor_actuals
        == coverage_instance->constructor_actuals);
    assert(restored_coverage_instance->cross_bin_state.size()
        == coverage_instance->cross_bin_state.size());
    assert(restored_top->aliases.front().terminals
        == retained_alias_terminals);
    assert(restored_top->lets.front().name == "local_bias");
    assert(restored_values->lets.front().expression
        == retained_package_let_expression);
    auto invalid_source_token_hir = *restored_hir;
    const auto invalid_source_token_values = std::ranges::find_if(
        invalid_source_token_hir.mutable_units(), [](const auto& unit) {
            return unit.name == "values";
        });
    assert(invalid_source_token_values
        != invalid_source_token_hir.mutable_units().end());
    assert(!invalid_source_token_values->dpi_declarations.empty());
    assert(!invalid_source_token_values->dpi_declarations.front()
                .return_type_tokens.empty());
    invalid_source_token_values->dpi_declarations.front()
        .return_type_tokens.front().source = { };
    fsim::diagnostic::Engine invalid_source_token_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        invalid_source_token_hir,
        checked->semantics,
        invalid_source_token_diagnostics));
    assert(invalid_source_token_diagnostics.has_error());
    auto out_of_range_source_token_hir = *restored_hir;
    const auto out_of_range_source_token_values = std::ranges::find_if(
        out_of_range_source_token_hir.mutable_units(), [](const auto& unit) {
            return unit.name == "values";
        });
    assert(out_of_range_source_token_values
        != out_of_range_source_token_hir.mutable_units().end());
    assert(!out_of_range_source_token_values->dpi_declarations.empty());
    assert(!out_of_range_source_token_values->dpi_declarations.front()
                .return_type_tokens.empty());
    out_of_range_source_token_values->dpi_declarations.front()
        .return_type_tokens.front().source
        = fsim::semantic::SourceSpanId::from_index(
            static_cast<std::uint32_t>(
                checked->semantics.source_spans().size()));
    fsim::diagnostic::Engine out_of_range_source_token_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        out_of_range_source_token_hir,
        checked->semantics,
        out_of_range_source_token_diagnostics));
    assert(out_of_range_source_token_diagnostics.has_error());
    auto invalid_generated_text_hir = *restored_hir;
    const auto invalid_generated_text_values = std::ranges::find_if(
        invalid_generated_text_hir.mutable_units(), [](const auto& unit) {
            return unit.name == "values";
        });
    assert(invalid_generated_text_values
        != invalid_generated_text_hir.mutable_units().end());
    assert(!invalid_generated_text_values->dpi_declarations.empty());
    assert(!invalid_generated_text_values->dpi_declarations.front()
                .return_type_tokens.empty());
    invalid_generated_text_values->dpi_declarations.front()
        .return_type_tokens.front().generated_text
        = static_cast<fsim::semantic::sv::GeneratedTextKind>(255);
    fsim::diagnostic::Engine invalid_generated_text_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        invalid_generated_text_hir,
        checked->semantics,
        invalid_generated_text_diagnostics));
    assert(invalid_generated_text_diagnostics.has_error());
    auto invalid_hir = *restored_hir;
    const auto invalid_values = std::ranges::find_if(
        invalid_hir.mutable_units(), [](const auto& unit) {
            return unit.name == "values";
        });
    assert(invalid_values != invalid_hir.mutable_units().end());
    invalid_values->dpi_declarations.front().qualifier =
        static_cast<fsim::semantic::sv::DpiQualifier>(255);
    fsim::diagnostic::Engine invalid_hir_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        invalid_hir, checked->semantics, invalid_hir_diagnostics));
    assert(invalid_hir_diagnostics.has_error());
    auto invalid_configuration_hir = *restored_hir;
    const auto invalid_configuration = std::ranges::find(
        invalid_configuration_hir.mutable_units(),
        std::string { "semantic_hir_configuration" },
        &fsim::semantic::sv::Unit::name);
    assert(invalid_configuration
        != invalid_configuration_hir.mutable_units().end());
    invalid_configuration->configuration->rules.front().selection
        = static_cast<
            fsim::semantic::sv::ConfigurationSelectionKind>(255);
    fsim::diagnostic::Engine invalid_configuration_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        invalid_configuration_hir,
        checked->semantics,
        invalid_configuration_diagnostics));
    assert(invalid_configuration_diagnostics.has_error());
    auto invalid_coverage_hir = *restored_hir;
    const auto invalid_coverage_values = std::ranges::find_if(
        invalid_coverage_hir.mutable_units(), [](const auto& unit) {
            return unit.name == "values";
        });
    assert(invalid_coverage_values
        != invalid_coverage_hir.mutable_units().end());
    invalid_coverage_values->coverage.front().items.front().bins.front().kind
        = static_cast<fsim::semantic::sv::CoverageBinKind>(255);
    fsim::diagnostic::Engine invalid_coverage_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        invalid_coverage_hir,
        checked->semantics,
        invalid_coverage_diagnostics));
    assert(invalid_coverage_diagnostics.has_error());

    const auto reject_top_level_hir_corruption = [&](auto mutate) {
        auto corrupted = *restored_hir;
        mutate(corrupted);
        fsim::diagnostic::Engine corruption_diagnostics;
        assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
            corrupted, checked->semantics, corruption_diagnostics));
        assert(corruption_diagnostics.has_error());
    };
    assert(!restored_hir->instances().empty());
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_instances().push_back(hir.instances().front());
    });
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_dpi_declarations().push_back(
            hir.dpi_declarations().front());
    });
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_dpi_declarations().front().systemverilog_name.clear();
    });
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_dpi_declarations().front().source = { };
    });
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_dpi_declarations().front().profile_source = { };
    });
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_dpi_declarations().front().origin = { };
    });
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_dpi_declarations().front().owner_scope = { };
    });
    reject_top_level_hir_corruption([&](auto& hir) {
        hir.mutable_dpi_declarations().front().owner_scope = top->scope;
    });
    assert(!restored_hir->covergroup_instances().empty());
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_covergroup_instances().push_back(
            hir.covergroup_instances().front());
    });
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_covergroup_instances().front().runtime_identity.clear();
    });
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_covergroup_instances().front().origin = { };
    });
    reject_top_level_hir_corruption([](auto& hir) {
        hir.mutable_covergroup_instances().front().owner_scope = { };
    });

    auto udp_hir = *restored_hir;
    fsim::semantic::sv::UdpInputPattern udp_input;
    udp_input.level = fsim::semantic::sv::UdpLevel::zero;
    udp_input.source = udp_hir.dpi_declarations().front().source;
    fsim::semantic::sv::UdpTableRow udp_row;
    udp_row.inputs.push_back(udp_input);
    udp_row.output = fsim::semantic::sv::UdpOutput::one;
    udp_row.source = udp_input.source;
    fsim::semantic::sv::UdpDeclaration udp;
    udp.language = fsim::semantic::Language::system_verilog;
    udp.standard = "2017";
    udp.compatibility_profile = "none";
    udp.library = "work";
    udp.name = "hir_validation_udp";
    udp.output = "q";
    udp.inputs.push_back("d");
    udp.rows.push_back(std::move(udp_row));
    udp.source = udp_input.source;
    udp.origin = udp_hir.dpi_declarations().front().origin;
    udp_hir.mutable_udps().push_back(std::move(udp));
    fsim::diagnostic::Engine udp_diagnostics;
    assert(fsim::app::serialize_systemverilog_constraint_hir_state(
        udp_hir, checked->semantics, udp_diagnostics));
    assert(!udp_diagnostics.has_error());
    udp_hir.mutable_udps().push_back(udp_hir.udps().front());
    fsim::diagnostic::Engine duplicate_udp_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        udp_hir, checked->semantics, duplicate_udp_diagnostics));
    assert(duplicate_udp_diagnostics.has_error());
    // check_project() has already destroyed its compile-local AST workspace;
    // all retained identities below are therefore owned by the compiled HIR.
    assert(interface_unit->id == retained_unit);
    assert(state_type->id == retained_type);
    assert(process.id == retained_process);
    assert(top->aliases.front().terminals == retained_alias_terminals);
    assert(package_let.expression == retained_package_let_expression);
    assert(checked->systemverilog_hir.expressions().size()
        == retained_expression_count);
    auto portable_records = checked->semantics.records();
    for (auto& file : portable_records.source_files) {
        const auto path = std::filesystem::path { file.physical_name };
        if (path.is_absolute()) {
            file.physical_name = path.filename().generic_string();
        }
    }
    for (auto& span : portable_records.source_spans) {
        const auto path = std::filesystem::path { span.logical_name.str() };
        if (path.is_absolute()) {
            span.logical_name = path.filename().generic_string();
        }
    }
    auto portable_semantics = fsim::semantic::Model::from_records(
        std::move(portable_records));
    assert(portable_semantics);
    fsim::semantic::CompiledDesign compiled_hir {
        std::move(*portable_semantics),
        checked->systemverilog_hir,
        checked->vhdl_hir,
        { fsim::semantic::CompiledDependency {
            top->id, "values", "0123456789abcdef" } },
        { fsim::semantic::CompiledReference {
            fsim::semantic::CompiledReferenceKind::module,
            top->id,
            "work",
            "semantic_hir_top",
            {},
            top->source,
            top->id } },
    };
    assert(compiled_hir.valid());
    const auto bundle = fsim::app::serialize_compiled_hir_bundle(
        compiled_hir, hir_state_diagnostics);
    const auto repeated_bundle = fsim::app::serialize_compiled_hir_bundle(
        compiled_hir, hir_state_diagnostics);
    if (!bundle || !repeated_bundle) {
        fsim::diagnostic::print_text(std::cerr, hir_state_diagnostics);
    }
    assert(bundle && repeated_bundle && *bundle == *repeated_bundle);
    auto restored_bundle = fsim::app::deserialize_compiled_hir_bundle(
        *bundle, "compiled-hir-bundle", hir_state_diagnostics);
    assert(restored_bundle && restored_bundle->valid());
    assert_signed_expression_retention(
        restored_bundle->systemverilog_hir);
    const auto bundled_port_slot_unit = std::ranges::find(
        restored_bundle->systemverilog_hir.units(),
        std::string { "port_slot_roundtrip" },
        &fsim::semantic::sv::Unit::name);
    assert(bundled_port_slot_unit
        != restored_bundle->systemverilog_hir.units().end());
    assert(bundled_port_slot_unit->port_slots
        && *bundled_port_slot_unit->port_slots == expected_port_slots);
    auto invalid_port_slots = checked->systemverilog_hir;
    const auto invalid_port_slot_unit = std::ranges::find(
        invalid_port_slots.mutable_units(),
        std::string { "port_slot_roundtrip" },
        &fsim::semantic::sv::Unit::name);
    assert(invalid_port_slot_unit != invalid_port_slots.mutable_units().end());
    invalid_port_slot_unit->port_slots->front() = "missing_port";
    fsim::diagnostic::Engine invalid_port_slot_diagnostics;
    assert(!fsim::app::serialize_systemverilog_constraint_hir_state(
        invalid_port_slots, checked->semantics,
        invalid_port_slot_diagnostics));
    assert(invalid_port_slot_diagnostics.has_error());
    assert(std::ranges::any_of(
        restored_bundle->systemverilog_hir.units(), [](const auto& unit) {
            return unit.name == "hir_external_probe" && unit.external;
        }));
    assert(restored_bundle->references().size() == 1);
    assert(restored_bundle->dependencies().size() == 1);
    assert(fsim::app::serialize_compiled_hir_bundle(
               *restored_bundle, hir_state_diagnostics)
        == bundle);
    auto corrupt_bundle = *bundle;
    corrupt_bundle.front() = 'X';
    fsim::diagnostic::Engine corrupt_bundle_diagnostics;
    assert(!fsim::app::deserialize_compiled_hir_bundle(
        corrupt_bundle, "corrupt-compiled-hir-bundle",
        corrupt_bundle_diagnostics));
    assert(corrupt_bundle_diagnostics.has_error());
    fsim::semantic::Model empty_semantics;
    fsim::diagnostic::Engine semantic_budget_diagnostics;
    assert(!fsim::app::deserialize_semantic_state(
        oversized_first_vector_state<fsim::semantic::SourceFile>(
            "FSIMSEM1", fsim::app::kSemanticStateSchema, 0U,
            boost::pfr::tuple_size_v<fsim::semantic::ModelRecords>),
        "semantic-budget", semantic_budget_diagnostics));
    assert(has_decode_budget_diagnostic(semantic_budget_diagnostics));
    fsim::diagnostic::Engine systemverilog_budget_diagnostics;
    assert(!fsim::app::deserialize_systemverilog_constraint_hir_state(
        oversized_first_vector_state<fsim::semantic::sv::Unit>(
            "FSIMSVCH", fsim::app::kSystemVerilogConstraintHirStateSchema, 0U,
            boost::pfr::tuple_size_v<
                fsim::app::codec_detail::SystemVerilogConstraintHirState>),
        "systemverilog-budget", empty_semantics,
        systemverilog_budget_diagnostics));
    assert(has_decode_budget_diagnostic(systemverilog_budget_diagnostics));
    fsim::diagnostic::Engine vhdl_budget_diagnostics;
    assert(!fsim::app::deserialize_vhdl_hir_state(
        oversized_first_vector_state<fsim::semantic::vhdl::Unit>(
            "FSIMVHIR", fsim::app::kVhdlHirStateSchema, 0U,
            boost::pfr::tuple_size_v<fsim::app::codec_detail::VhdlHirState>),
        "vhdl-budget", empty_semantics, vhdl_budget_diagnostics));
    assert(has_decode_budget_diagnostic(vhdl_budget_diagnostics));
    fsim::diagnostic::Engine bundle_budget_diagnostics;
    assert(!fsim::app::deserialize_compiled_hir_bundle(
        oversized_first_vector_state<fsim::semantic::CompiledDependency>(
            "FSIMCHIR", fsim::app::kCompiledHirBundleSchema, 3U),
        "compiled-hir-budget", bundle_budget_diagnostics));
    assert(has_decode_budget_diagnostic(bundle_budget_diagnostics));
    const auto make_link_input = [](
                                     const std::string& name,
                                     const std::string& library) {
        fsim::semantic::Model model;
        const auto file = model.intern_source_file(
            name + ".sv", "digest-" + name);
        const auto source_span = model.intern_source_span(
            file, name + ".sv", { 0, 1, 1 }, { 1, 1, 2 });
        const auto origin = model.add_origin(
            fsim::semantic::OriginKind::parsed, source_span);
        const auto unit_id = model.add_unit(
            fsim::semantic::Language::system_verilog,
            fsim::semantic::UnitKind::verilog_module,
            library, name, {}, source_span, origin);
        const auto scope = model.units().at(unit_id.value()).scope;
        fsim::semantic::sv::Unit unit;
        unit.id = unit_id;
        unit.scope = scope;
        unit.kind = fsim::semantic::sv::UnitKind::module;
        unit.library = library;
        unit.name = name;
        unit.source = source_span;
        unit.origin = origin;
        fsim::semantic::sv::Hir hir;
        hir.mutable_units().push_back(std::move(unit));
        fsim::semantic::CompiledDesign result {
            std::move(model), std::move(hir), { } };
        fsim::semantic::refresh_compiled_design_metadata(result);
        assert(fsim::semantic::normalize_compiled_design(result));
        return result;
    };
    std::vector<fsim::semantic::CompiledDesign> link_inputs;
    link_inputs.push_back(make_link_input("link_left", "work"));
    link_inputs.push_back(make_link_input("link_right", "work"));
    auto linked = fsim::semantic::link_compiled_designs(
        std::move(link_inputs));
    assert(linked.ok());
    assert(linked.design->semantics.units().size() == 2);
    assert(linked.design->systemverilog_hir.units().size() == 2);
    assert(linked.design->systemverilog_hir.units()[0].id.value() == 0);
    assert(linked.design->systemverilog_hir.units()[1].id.value() == 1);
    assert(linked.design->systemverilog_hir.units()[1].scope.value() == 1);
    assert(linked.design->dependencies().size() == 2);
    std::vector<fsim::semantic::CompiledDesign> projection_inputs;
    projection_inputs.push_back(make_link_input("local_unit", "work"));
    projection_inputs.push_back(make_link_input("mapped_unit", "vendor"));
    auto projection_source = fsim::semantic::link_compiled_designs(
        std::move(projection_inputs));
    assert(projection_source.ok());
    const std::vector<std::string> excluded_libraries { "vendor" };
    auto projected = fsim::semantic::exclude_compiled_libraries(
        *projection_source.design, excluded_libraries);
    assert(projected.ok());
    assert(projected.design->semantics.units().size() == 1);
    assert(projected.design->systemverilog_hir.units().size() == 1);
    assert(projected.design->systemverilog_hir.units().front().name
        == "local_unit");
    std::vector<fsim::semantic::CompiledDesign> colliding_inputs;
    colliding_inputs.push_back(make_link_input("link_collision", "work"));
    colliding_inputs.push_back(make_link_input("link_collision", "work"));
    assert(!fsim::semantic::link_compiled_designs(
                std::move(colliding_inputs))
                .ok());

    // Constraint names are bound by the semantic class specializations of
    // the analyzed design (owner Q-m45-25), so the class HIR is checked
    // through analysis.
    const std::string class_hir_text = R"(
class HirBase;
  rand int base_value;
  constraint nonnegative {
    base_value >= 0;
  }
endclass
// A pure constraint makes its class abstract (IEEE 1800-2023 18.5.2), so
// the module allocates the concrete HirLeaf that implements it.
virtual class HirObject #(parameter int MAX = 3) extends HirBase;
  // rand: a solve-before names random variables only (IEEE 1800-2023
  // 18.5.10).
  rand int payload;
  static int count;
  local static const int limit = 3;
  // rand, not randc: a randc variable takes no soft, dist, or
  // solve-before constraint (IEEE 1800-2017 18.5.4, 18.5.10, 18.5.14.1).
  rand logic [1:0] choice;
  rand int samples[0:2];
  constraint nonnegative {
    base_value >= 1;
  }
  constraint valid_choice {
    this.choice inside {[0:2], 3};
    payload + super.base_value <= MAX;
    payload <= limit;
    payload <= limit_value();
  }
  constraint weighted_choice {
    soft choice inside {0, 1};
    choice dist {0 := 137'd1, [1:3] :/ 137'd6};
  }
  constraint structured_choice {
    (choice == 0) -> { payload == 0; }
    if (choice == 1) { payload == 1; }
    else { payload >= 0; }
    foreach (samples[i]) { samples[i] >= 0; }
    solve payload before choice;
  }
  constraint unique_samples {
    unique {samples};
  }
  pure constraint inherited_contract;
  function new();
  endfunction
  function int read();
    return payload;
  endfunction
  function int limit_value();
    return limit;
  endfunction
endclass
class HirLeaf extends HirObject;
  constraint inherited_contract {
    payload >= 0;
  }
endclass
class IllegalOverride extends HirBase;
  static constraint nonnegative {
    base_value >= 2;
  }
endclass
class HirHolder;
  HirObject #(.MAX(7)) wide;
endclass
module class_hir_top;
  HirLeaf leaf;
  HirObject handle;
  HirObject other;
  int result;
  initial begin
    leaf = new();
    handle = leaf;
    other = null;
    other = handle;
    result = $cast(other, handle);
    handle.payload = 1;
    result = handle.read();
    result = HirObject#()::count;
  end
endmodule
)";
    const auto class_hir_source = directory.path / "class_hir.sv";
    {
        std::ofstream output { class_hir_source };
        output << class_hir_text;
        assert(output.good());
    }
    fsim::project::Config class_hir_config;
    class_hir_config.base_directory = directory.path;
    class_hir_config.project.name = "systemverilog-class-hir";
    fsim::project::SourceSet class_hir_sources;
    class_hir_sources.language = fsim::project::Language::system_verilog;
    class_hir_sources.standard = "2017";
    class_hir_sources.library = "work";
    class_hir_sources.files.push_back(class_hir_source);
    class_hir_config.source_sets.push_back(std::move(class_hir_sources));
    fsim::diagnostic::Engine class_hir_diagnostics;
    auto class_checked = fsim::app::check_project(
        class_hir_config, class_hir_diagnostics);
    if (!class_checked)
        fsim::diagnostic::print_text(std::cerr, class_hir_diagnostics);
    assert(class_checked && class_checked->valid());
    const auto& class_hir = class_checked->systemverilog_hir;
    const auto unit_class = std::ranges::find(class_hir.classes(),
        std::string { "HirObject" }, &fsim::semantic::sv::ClassDeclaration::name);
    assert(unit_class != class_hir.classes().end());
    const std::string unit_prefix = unit_class->canonical_identity.substr(
        0, unit_class->canonical_identity.rfind("::"));
    const auto handle_declaration = std::ranges::find(
        class_hir.declarations(),
        std::string { "handle" },
        &fsim::semantic::sv::Declaration::name);
    assert(handle_declaration != class_hir.declarations().end());
    assert(handle_declaration->type);
    assert(handle_declaration->type->value_form
        == fsim::semantic::sv::TypeForm::class_handle);
    assert(handle_declaration->type->class_identity
        == unit_prefix + "::HirObject");
    const auto has_class_expression = [&](const auto kind) {
        return std::ranges::any_of(
            class_hir.expressions(), [&](const auto& expression) {
                return expression.kind == kind
                    && !expression.class_identity.empty();
            });
    };
    assert(has_class_expression(
        fsim::semantic::sv::ExpressionKind::class_allocation));
    assert(has_class_expression(
        fsim::semantic::sv::ExpressionKind::class_null));
    assert(has_class_expression(
        fsim::semantic::sv::ExpressionKind::class_cast));
    assert(has_class_expression(
        fsim::semantic::sv::ExpressionKind::class_property));
    assert(has_class_expression(
        fsim::semantic::sv::ExpressionKind::class_method_call));
    assert(has_class_expression(
        fsim::semantic::sv::ExpressionKind::class_static_property));
    assert(std::ranges::count_if(
               class_hir.statements(), [](const auto& statement) {
                   return statement.class_handle_transfer;
               })
        >= 3);
    const auto hir_base = std::ranges::find(
        class_hir.classes(),
        unit_prefix + "::HirBase",
        &fsim::semantic::sv::ClassDeclaration::canonical_identity);
    const auto hir_object = std::ranges::find(
        class_hir.classes(),
        unit_prefix + "::HirObject",
        &fsim::semantic::sv::ClassDeclaration::canonical_identity);
    const auto illegal_override = std::ranges::find(
        class_hir.classes(),
        unit_prefix + "::IllegalOverride",
        &fsim::semantic::sv::ClassDeclaration::canonical_identity);
    assert(hir_base != class_hir.classes().end());
    assert(hir_object != class_hir.classes().end());
    assert(illegal_override != class_hir.classes().end());
    assert(hir_object->base_declaration_identity
        == unit_prefix + "::HirBase");
    assert(hir_base->properties.size() == 1);
    assert(hir_base->properties.front().owner_identity
        == unit_prefix + "::HirBase");
    assert(hir_base->properties.front().random_kind
        == fsim::semantic::sv::ClassRandomKind::rand);
    assert(hir_object->properties.size() == 5);
    assert(hir_object->properties[2].visibility
        == fsim::semantic::sv::ClassVisibility::local_access);
    assert(hir_object->properties[2].static_storage
        && hir_object->properties[2].constant);
    assert(hir_object->properties[3].random_kind
        == fsim::semantic::sv::ClassRandomKind::rand);
    assert(hir_object->constraints.size() == 6);
    const auto valid_choice_position = std::ranges::find(
        hir_object->constraints,
        std::string { "valid_choice" },
        &fsim::semantic::sv::ClassConstraint::name);
    assert(valid_choice_position != hir_object->constraints.end());
    const auto& valid_choice = *valid_choice_position;
    const auto weighted_choice_position = std::ranges::find(
        hir_object->constraints,
        std::string { "weighted_choice" },
        &fsim::semantic::sv::ClassConstraint::name);
    assert(weighted_choice_position != hir_object->constraints.end());
    const auto& weighted_choice = *weighted_choice_position;
    assert(weighted_choice.expressions.size() == 2);
    assert(weighted_choice.expressions[0].kind
        == fsim::semantic::sv::ConstraintExpressionKind::soft);
    assert(weighted_choice.expressions[0].operands.front().kind
        == fsim::semantic::sv::ConstraintExpressionKind::inside_set);
    assert(weighted_choice.expressions[1].kind
        == fsim::semantic::sv::ConstraintExpressionKind::distribution);
    assert(weighted_choice.expressions[1].operands.size() == 3);
    assert(weighted_choice.expressions[1].operands[2].kind
        == fsim::semantic::sv::ConstraintExpressionKind::distribution_item);
    assert(weighted_choice.expressions[1].operands[2].text.empty());
    assert(weighted_choice.expressions[1].operands[2].marker
        == fsim::support::ExpressionMarker::constraint_dist_divide);
    const auto structured_choice_position = std::ranges::find(
        hir_object->constraints,
        std::string { "structured_choice" },
        &fsim::semantic::sv::ClassConstraint::name);
    assert(structured_choice_position != hir_object->constraints.end());
    const auto& structured_choice = *structured_choice_position;
    assert(structured_choice.expressions.size() == 4);
    assert(structured_choice.expressions[0].kind
        == fsim::semantic::sv::ConstraintExpressionKind::implication);
    assert(structured_choice.expressions[1].kind
        == fsim::semantic::sv::ConstraintExpressionKind::conditional_constraint);
    assert(structured_choice.expressions[1].operands.size() == 3);
    assert(structured_choice.expressions[2].kind
        == fsim::semantic::sv::ConstraintExpressionKind::foreach_constraint);
    assert(structured_choice.expressions[2].operands[0].operands[1].bindings.front().kind
        == fsim::semantic::sv::ConstraintReferenceKind::local_variable);
    assert(structured_choice.expressions[3].kind
        == fsim::semantic::sv::ConstraintExpressionKind::solve_before);
    const auto unique_samples_position = std::ranges::find(
        hir_object->constraints,
        std::string { "unique_samples" },
        &fsim::semantic::sv::ClassConstraint::name);
    assert(unique_samples_position != hir_object->constraints.end());
    const auto& unique_samples = *unique_samples_position;
    assert(unique_samples.expressions.size() == 1);
    assert(unique_samples.expressions.front().kind
        == fsim::semantic::sv::ConstraintExpressionKind::unique_constraint);
    assert(valid_choice.canonical_identity
        == unit_prefix + "::HirObject::valid_choice");
    assert(valid_choice.owner_identity == unit_prefix + "::HirObject");
    assert(valid_choice.expressions.size() == 4);
    assert(valid_choice.expressions.front().kind
        == fsim::semantic::sv::ConstraintExpressionKind::inside_set);
    assert(valid_choice.expressions.front().operands.size() == 3);
    // One binding per specialization whose constraints include it:
    // HirObject #(3), HirObject #(7) and HirLeaf, which inherits the
    // constraint (IEEE 1800-2023 8.13, 18.5.2).
    assert(valid_choice.expressions.front().operands.front().bindings.size()
        == 3);
    assert(std::ranges::any_of(
        valid_choice.expressions.front().operands.front().bindings,
        [&](const auto& binding) {
            return binding.specialization_identity
                == unit_prefix + "::HirLeaf<>";
        }));
    assert(std::ranges::all_of(
        valid_choice.expressions.front().operands.front().bindings,
        [&](const auto& binding) {
            return binding.canonical_identity
                == unit_prefix + "::HirObject::choice";
        }));
    assert(valid_choice.expressions.front().operands[1].kind
        == fsim::semantic::sv::ConstraintExpressionKind::inside_range);
    assert(valid_choice.expressions[1].kind
        == fsim::semantic::sv::ConstraintExpressionKind::binary);
    assert(valid_choice.expressions[1].operands.front().kind
        == fsim::semantic::sv::ConstraintExpressionKind::binary);
    assert(valid_choice.expressions[1].operands.front().operands[1].bindings.front().canonical_identity
        == unit_prefix + "::HirBase::base_value");
    assert(valid_choice.expressions[1].operands[1].bindings.front().kind
        == fsim::semantic::sv::ConstraintReferenceKind::parameter);
    assert(std::ranges::any_of(
        valid_choice.expressions[1].operands[1].bindings,
        [](const auto& binding) { return binding.constant_value == "3"; }));
    assert(std::ranges::any_of(
        valid_choice.expressions[1].operands[1].bindings,
        [](const auto& binding) { return binding.constant_value == "7"; }));
    const auto& arithmetic_constraint = valid_choice.expressions[1];
    const auto& payload_reference = arithmetic_constraint.operands[0].operands[0];
    const auto& base_reference = arithmetic_constraint.operands[0].operands[1];
    const auto parameter_binding = std::ranges::find(
        arithmetic_constraint.operands[1].bindings,
        std::string { "3" },
        &fsim::semantic::sv::ConstraintBinding::constant_value);
    assert(parameter_binding
        != arithmetic_constraint.operands[1].bindings.end());
    const auto payload_binding = std::ranges::find(
        payload_reference.bindings,
        parameter_binding->specialization_identity,
        &fsim::semantic::sv::ConstraintBinding::specialization_identity);
    const auto base_binding = std::ranges::find(
        base_reference.bindings,
        parameter_binding->specialization_identity,
        &fsim::semantic::sv::ConstraintBinding::specialization_identity);
    assert(payload_binding != payload_reference.bindings.end());
    assert(base_binding != base_reference.bindings.end());
    assert(payload_binding->type.executable_width == 32
        && !payload_binding->type.four_state
        && payload_binding->type.signed_value
        && base_binding->type.executable_width == 32
        && !base_binding->type.four_state
        && base_binding->type.signed_value);
    fsim::runtime::SystemVerilogConstraintSolver source_solver;
    const auto add_source_variable = [&](
                                         const auto& binding,
                                         const std::initializer_list<std::uint64_t> domain) {
        fsim::runtime::SystemVerilogConstraintVariable variable;
        variable.canonical_identity = binding.canonical_identity;
        variable.profile = fsim::app::application_detail::
            systemverilog_constraint_profile(binding);
        for (const auto value : domain) {
            variable.domain.push_back(
                fsim::runtime::PackedLogic4::from_aval_bval(
                    variable.profile.width, value, 0));
        }
        return source_solver.add_variable(std::move(variable));
    };
    const auto payload_variable = add_source_variable(
        *payload_binding, { 4, 1 });
    const auto base_variable = add_source_variable(*base_binding, { 0, 1 });
    const std::map<std::string,
        fsim::runtime::SystemVerilogConstraintVariableId>
        source_variables {
            { payload_binding->canonical_identity, payload_variable },
            { base_binding->canonical_identity, base_variable }
        };
    std::vector<fsim::runtime::SystemVerilogConstraintVariableId>
        source_dependencies;
    std::string lowering_error;
    auto lowered_constraint = fsim::app::application_detail::
        lower_systemverilog_constraint_expression(
            arithmetic_constraint,
            parameter_binding->specialization_identity,
            source_variables,
            source_dependencies,
            lowering_error);
    assert(lowered_constraint && lowering_error.empty());
    source_solver.add_clause(
        fsim::runtime::systemverilog_constraint_expression_clause(
            valid_choice.canonical_identity + "::arithmetic",
            source_dependencies,
            std::move(*lowered_constraint)));
    const auto source_solution = source_solver.solve();
    assert(source_solution.status
        == fsim::runtime::SystemVerilogConstraintSolveStatus::Satisfied);
    assert(source_solution.values[payload_variable].low_word().aval == 1
        && source_solution.values[base_variable].low_word().aval == 0);
    const auto& weighted_subject = weighted_choice.expressions[1].operands[0];
    const auto weighted_binding = std::ranges::find(
        weighted_subject.bindings,
        parameter_binding->specialization_identity,
        &fsim::semantic::sv::ConstraintBinding::specialization_identity);
    assert(weighted_binding != weighted_subject.bindings.end());
    fsim::runtime::SystemVerilogConstraintSolver weighted_solver;
    fsim::runtime::SystemVerilogConstraintVariable weighted_variable;
    weighted_variable.canonical_identity = weighted_binding->canonical_identity;
    weighted_variable.profile = fsim::app::application_detail::
        systemverilog_constraint_profile(*weighted_binding);
    for (std::uint64_t value = 0; value != 4; ++value) {
        weighted_variable.domain.push_back(
            fsim::runtime::PackedLogic4::from_aval_bval(
                weighted_variable.profile.width, value, 0));
    }
    const auto weighted_variable_id = weighted_solver.add_variable(
        std::move(weighted_variable));
    const std::map<std::string,
        fsim::runtime::SystemVerilogConstraintVariableId>
        weighted_variables {
            { weighted_binding->canonical_identity, weighted_variable_id }
        };
    std::vector<fsim::runtime::SystemVerilogConstraintVariableId>
        weighted_dependencies;
    auto lowered_soft = fsim::app::application_detail::
        lower_systemverilog_constraint_expression(
            weighted_choice.expressions[0],
            parameter_binding->specialization_identity,
            weighted_variables,
            weighted_dependencies,
            lowering_error);
    assert(lowered_soft && lowering_error.empty());
    auto soft_clause = fsim::runtime::systemverilog_constraint_expression_clause(
        weighted_choice.canonical_identity + "::soft-inside",
        weighted_dependencies,
        std::move(*lowered_soft));
    soft_clause.soft = true;
    weighted_solver.add_clause(std::move(soft_clause));
    auto lowered_distribution = fsim::app::application_detail::
        lower_systemverilog_constraint_distribution(
            weighted_choice.expressions[1],
            parameter_binding->specialization_identity,
            weighted_variables,
            weighted_solver.variables(),
            weighted_choice.canonical_identity + "::dist",
            lowering_error);
    assert(lowered_distribution && lowering_error.empty());
    weighted_solver.add_distribution(std::move(*lowered_distribution));
    const auto weighted_solution = weighted_solver.solve(77);
    const auto weighted_solution_replay = weighted_solver.solve(77);
    assert(weighted_solution.status
        == fsim::runtime::SystemVerilogConstraintSolveStatus::Satisfied);
    assert(weighted_solution.values == weighted_solution_replay.values);
    assert(weighted_solution.values[weighted_variable_id].low_word().aval <= 1);
    const auto& foreach_selection = structured_choice.expressions[2].operands[0];
    const auto samples_binding = std::ranges::find(
        foreach_selection.operands[0].bindings,
        parameter_binding->specialization_identity,
        &fsim::semantic::sv::ConstraintBinding::specialization_identity);
    assert(samples_binding
        != foreach_selection.operands[0].bindings.end());
    fsim::runtime::SystemVerilogConstraintSolver structured_solver;
    const auto add_structured_variable = [&](
                                             const auto& binding, const std::uint64_t initial,
                                             std::string identity) {
        fsim::runtime::SystemVerilogConstraintVariable variable;
        variable.canonical_identity = std::move(identity);
        variable.profile = fsim::app::application_detail::
            systemverilog_constraint_profile(binding);
        variable.domain.push_back(
            fsim::runtime::PackedLogic4::from_aval_bval(
                variable.profile.width, initial, 0));
        return structured_solver.add_variable(std::move(variable));
    };
    const auto structured_choice_variable = add_structured_variable(
        *weighted_binding, 1, weighted_binding->canonical_identity);
    const auto structured_payload_variable = add_structured_variable(
        *payload_binding, 1, payload_binding->canonical_identity);
    std::vector<fsim::runtime::SystemVerilogConstraintVariableId>
        sample_variables;
    for (std::size_t index = 0; index < 3; ++index) {
        sample_variables.push_back(add_structured_variable(
            *samples_binding, index,
            samples_binding->canonical_identity + "["
                + std::to_string(index) + "]"));
    }
    const std::map<std::string,
        fsim::runtime::SystemVerilogConstraintVariableId>
        structured_variables {
            { weighted_binding->canonical_identity,
                structured_choice_variable },
            { payload_binding->canonical_identity,
                structured_payload_variable }
        };
    const std::map<std::string, std::vector<fsim::runtime::SystemVerilogConstraintVariableId>>
        structured_containers {
            { samples_binding->canonical_identity, sample_variables }
        };
    for (std::size_t index = 0; index < 3; ++index) {
        std::vector<fsim::runtime::SystemVerilogConstraintVariableId>
            dependencies;
        auto lowered = fsim::app::application_detail::
            lower_systemverilog_constraint_expression(
                structured_choice.expressions[index],
                parameter_binding->specialization_identity,
                structured_variables,
                dependencies,
                lowering_error,
                structured_containers);
        assert(lowered && lowering_error.empty());
        structured_solver.add_clause(
            fsim::runtime::systemverilog_constraint_expression_clause(
                structured_choice.canonical_identity + "::"
                    + std::to_string(index),
                dependencies,
                std::move(*lowered)));
    }
    auto solve_order = fsim::app::application_detail::
        lower_systemverilog_solve_before(
            structured_choice.expressions[3],
            parameter_binding->specialization_identity,
            structured_variables,
            lowering_error);
    assert(solve_order && lowering_error.empty() && solve_order->size() == 1);
    for (const auto& [earlier, later] : *solve_order) {
        structured_solver.add_solve_before(earlier, later);
    }
    const auto structured_order = structured_solver.search_order();
    assert(std::ranges::find(structured_order, structured_payload_variable)
        < std::ranges::find(structured_order, structured_choice_variable));
    const auto structured_solution = structured_solver.solve();
    assert(structured_solution.status
        == fsim::runtime::SystemVerilogConstraintSolveStatus::Satisfied);
    assert(structured_solution.values[structured_payload_variable]
               .low_word()
               .aval
        == 1);
    std::vector<fsim::runtime::SystemVerilogConstraintVariableId>
        unique_dependencies;
    auto lowered_unique = fsim::app::application_detail::
        lower_systemverilog_constraint_expression(
            unique_samples.expressions.front(),
            parameter_binding->specialization_identity,
            structured_variables,
            unique_dependencies,
            lowering_error,
            structured_containers);
    assert(lowered_unique && lowering_error.empty());
    assert(unique_dependencies == sample_variables);
    structured_solver.add_clause(
        fsim::runtime::systemverilog_constraint_expression_clause(
            unique_samples.canonical_identity,
            unique_dependencies,
            std::move(*lowered_unique)));
    assert(structured_solver.solve().status
        == fsim::runtime::SystemVerilogConstraintSolveStatus::Satisfied);
    structured_solver.replace_domain(
        sample_variables.back(),
        {fsim::runtime::PackedLogic4::from_aval_bval(
            fsim::app::application_detail::
                systemverilog_constraint_profile(*samples_binding).width,
            1, 0)});
    assert(structured_solver.solve().status
        == fsim::runtime::SystemVerilogConstraintSolveStatus::Unsatisfiable);
    assert(valid_choice.expressions[2].operands[1].bindings.front().canonical_identity
        == unit_prefix + "::HirObject::limit");
    // A function whose body returns one expression is that expression,
    // cast to the function's type (IEEE 1800-2017 18.5.12).
    assert(valid_choice.expressions.back().operands[1].kind
        == fsim::semantic::sv::ConstraintExpressionKind::call);
    assert(valid_choice.expressions.back().operands[1].marker
        == fsim::support::ExpressionMarker::sv_cast);
    assert(valid_choice.expressions.back().operands[1].cast_target
        == fsim::support::SystemVerilogCastTarget::signed_type);
    assert(valid_choice.expressions.back().operands[1].marker_argument
        == "32");
    // `limit`, a local static constant, reads the class's static property.
    assert(valid_choice.expressions.back().operands[1].operands.front().kind
        == fsim::semantic::sv::ConstraintExpressionKind::call);
    assert(valid_choice.expressions.back().operands[1].operands.front().marker
        == fsim::support::ExpressionMarker::sv_static_property);
    assert(valid_choice.expressions.back().operands[1].operands.front()
            .marker_argument
        == unit_prefix + "::HirObject::limit");
    assert(valid_choice.expressions.front().source
        != valid_choice.source);
    assert(hir_object->constraints.back().pure
        && !hir_object->constraints.back().defined);
    assert(hir_object->composed_constraints.size() == 6);
    assert(hir_object->composed_constraints.front().name == "nonnegative");
    assert(hir_object->composed_constraints.front().selected_identity
        == unit_prefix + "::HirObject::nonnegative");
    assert(hir_object->composed_constraints.front().overrides);
    assert(hir_object->composed_constraints.front().override_legal);
    assert(hir_object->composed_constraints.front().overridden_identity
        == unit_prefix + "::HirBase::nonnegative");
    assert(hir_object->composed_constraints.front().mode_enabled);
    assert(!hir_object->composed_constraints.back().mode_enabled);
    assert(illegal_override->composed_constraints.size() == 1);
    assert(illegal_override->composed_constraints.front().overrides);
    assert(!illegal_override->composed_constraints.front().override_legal);

    const auto design_source = directory.path / "design_ir.sv";
    {
        std::ofstream output { design_source, std::ios::binary };
        output << R"(
module design_ir_leaf(source, sink);
  input source;
  output sink;
  reg sink;
  always @(*) sink = source;
endmodule

(* module_attr = "verilog-2005" *)
module design_ir_top;
  (* parameter_attr *) parameter [256:0] WIDE_ZERO = 257'h0;
  reg source;
  wire sink;
  (* memory_attr = WIDE_ZERO *) reg [7:0] memory [257'h0:257'h3];
  reg [7:0] observed;
  reg [2:0] classic_control_value;
  integer lane;
  design_ir_leaf child(.source(source), .sink(sink));
  initial begin
    memory[WIDE_ZERO] = 8'ha5;
    observed = memory[WIDE_ZERO];
    source = 1'b0;
    #1 source = 1'b1;
    #1 $finish;
  end
  initial begin : classic_control
    classic_control_value = 3'b000;
    for (lane = 0; lane < 2; lane = lane + 1)
      classic_control_value = classic_control_value + 1'b1;
    begin : nested_control
      classic_control_value[2] = 1'b1;
      disable classic_control;
      classic_control_value = 3'b000;
    end
  end
endmodule
)";
        assert(output.good());
    }
    fsim::project::Config design_config;
    design_config.base_directory = directory.path;
    design_config.project.name = "design-ir";
    design_config.project.top = "sv:work.design_ir_top";
    design_config.project.time_resolution = "1ns";
    fsim::project::SourceSet design_sources;
    design_sources.language = fsim::project::Language::verilog;
    design_sources.standard = "2005";
    design_sources.library = "work";
    design_sources.files.push_back(design_source);
    design_config.source_sets.push_back(std::move(design_sources));
    fsim::diagnostic::Engine build_diagnostics;
    auto built = fsim::app::build_project(
        design_config, build_diagnostics);
    if (!built) {
        fsim::diagnostic::print_text(std::cerr, build_diagnostics);
    }
    assert(built);
    assert(built->design_ir.valid());
    assert(built->design_ir.valid(built->semantics));
    assert(built->design_ir.top() == "design_ir_top");
    assert(built->design_ir.specializations().size() >= 2);
    assert(built->design_ir.instances().size()
        == built->design_ir.specializations().size());
    assert(std::ranges::all_of(
        built->design_ir.specializations(), [](const auto& specialization) {
            return specialization.unit.valid()
                && specialization.scope.valid()
                && specialization.instance.valid();
        }));
    const auto child = std::ranges::find_if(
        built->design_ir.instances(), [&](const auto& instance) {
            return built->design_ir.path(instance.path)
                == "design_ir_top.child";
        });
    assert(child != built->design_ir.instances().end());
    assert(child->parent);
    assert(!built->design_ir.objects().empty());
    assert(!built->design_ir.ports().empty());
    assert(built->design_ir.processes().size()
        == built->design.processes().size());
    assert(!built->design_ir.processes().empty());
    assert(!built->design_ir.sensitivities().empty());
    assert(!built->design_ir.drivers().empty());
    assert(built->design_ir.transactions().size()
        == built->design_ir.drivers().size());
    assert(std::ranges::all_of(
        built->design_ir.objects(), [&](const auto& object) {
            return object.specialization.valid()
                && !built->design_ir.path(object.path).empty();
        }));
    const auto wide_parameter = std::ranges::find_if(
        built->systemverilog_hir.declarations(), [](const auto& declaration) {
            return declaration.name == "WIDE_ZERO";
        });
    const auto memory_declaration = std::ranges::find_if(
        built->systemverilog_hir.declarations(), [](const auto& declaration) {
            return declaration.name == "memory";
        });
    assert(wide_parameter != built->systemverilog_hir.declarations().end());
    assert(wide_parameter->form
        == fsim::semantic::sv::DeclarationForm::parameter);
    assert(wide_parameter->type
        && wide_parameter->type->executable_width == 257);
    assert(wide_parameter->initializer);
    assert(memory_declaration
        != built->systemverilog_hir.declarations().end());
    assert(memory_declaration->type
        && memory_declaration->type->container_form
            == fsim::semantic::sv::TypeForm::static_array);
    assert(memory_declaration->type->unpacked_dimensions.size() == 1);
    fsim::app::Simulation simulation {
        std::move(*built), design_config.run.max_deltas,
        fsim::app::SimulationEngine::interpreter
    };
    const auto sink = simulation.find_signal("design_ir_top.sink");
    const auto observed = simulation.find_signal("design_ir_top.observed");
    const auto classic_control_value = simulation.find_signal(
        "design_ir_top.classic_control_value");
    assert(sink);
    assert(observed);
    assert(classic_control_value);
    const auto run = simulation.run();
    assert(run.status == fsim::runtime::RunStatus::stopped);
    assert(run.time == 2);
    assert(simulation.read_signal(*sink).to_msb_string() == "1");
    assert(simulation.read_signal(*observed).to_msb_string() == "10100101");
    assert(
        simulation.read_signal(*classic_control_value).to_msb_string()
        == "110");

    for (const auto optimization :
        { fsim::project::Optimization::o0,
            fsim::project::Optimization::o2 }) {
        auto compiled_config = design_config;
        compiled_config.build.optimization = optimization;
        compiled_config.build.cache_path = directory.path
            / (optimization == fsim::project::Optimization::o0
                    ? "verilog-wide-o0-cache"
                    : "verilog-wide-o2-cache");
        for (const bool warm_cache : { false, true }) {
            static_cast<void>(warm_cache);
            fsim::diagnostic::Engine compiled_diagnostics;
            auto compiled = fsim::app::build_project(
                compiled_config, compiled_diagnostics);
            if (!compiled) {
                fsim::diagnostic::print_text(std::cerr, compiled_diagnostics);
            }
            assert(compiled);
            fsim::app::Simulation compiled_simulation {
                std::move(*compiled), compiled_config.run.max_deltas,
                fsim::app::SimulationEngine::compiled
            };
#if defined(FSIM_HAS_LLVM)
            const auto cache = compiled_simulation.native_cache_statistics();
            if (warm_cache) {
                assert(cache.misses == 0);
            } else {
                assert(cache.hits == 0);
            }
#endif
            const auto compiled_sink = compiled_simulation.find_signal("design_ir_top.sink");
            const auto compiled_observed = compiled_simulation.find_signal("design_ir_top.observed");
            const auto compiled_classic_control_value = compiled_simulation.find_signal(
                "design_ir_top.classic_control_value");
            assert(
                compiled_sink && compiled_observed
                && compiled_classic_control_value);
            const auto compiled_run = compiled_simulation.run();
            assert(compiled_run.status == run.status);
            assert(compiled_run.time == run.time);
            assert(compiled_simulation.read_signal(*compiled_sink).to_msb_string()
                == "1");
            assert(compiled_simulation.read_signal(*compiled_observed).to_msb_string()
                == "10100101");
            assert(
                compiled_simulation.read_signal(
                                       *compiled_classic_control_value)
                    .to_msb_string()
                == "110");
        }
    }

    const auto nettype_source = directory.path / "nettype_execution.sv";
    {
        std::ofstream output { nettype_source, std::ios::binary };
        output << R"(
package resolver_pkg;
  function automatic logic [7:0] first_driver(
      input logic [7:0] drivers[]);
    return drivers[0];
  endfunction
  nettype logic [7:0] first_net with first_driver;
  let with_mask(value, mask = 8'h0f) = value | mask;
endpackage

module nettype_output_actual_leaf (user_resolved, unresolved);
  output logic [7:0] user_resolved = 8'ha5;
  output logic [7:0] unresolved = 8'h3c;
endmodule

module nettype_execution;
  import resolver_pkg::*;
  first_net resolved;
  first_net port_actual;
  uwire [7:0] uwire_port_actual;
  logic [7:0] port_observed;
  logic [7:0] uwire_port_observed;
  logic [7:0] observed;
  logic [7:0] let_observed;
  logic [7:0] qualified_let_observed;
  wire [7:0] alias_source;
  wire [7:0] alias_view;
  wire [7:0] reverse_source;
  wire [7:0] reverse_view;
  wire [7:0] partial_source;
  wire [7:0] partial_view;
  wire [3:0] shuffled_view;
  logic [7:0] alias_observed;
  logic [7:0] alias_roundtrip;
  logic [3:0] partial_alias_observed;
  logic [3:0] shuffled_alias_observed;
  logic [7:0] generated_alias_observed;
  logic [7:0] generated_let_observed;
  let local_bias = 8'h80;
  nettype_output_actual_leaf port_child (
    .user_resolved(port_actual), .unresolved(uwire_port_actual)
  );
  alias alias_source = alias_view;
  alias reverse_source = reverse_view;
  alias partial_source[7:4] = partial_view[3:0];
  alias {partial_source[1:0], partial_source[3:2]} = shuffled_view;
  generate
    if (1) begin : declarations
      wire [7:0] generated_source;
      wire [7:0] generated_view;
      alias generated_source = generated_view;
      let generated_mask(value, mask = 8'h20) = value | mask;
      assign generated_source = 8'hc3;
      initial begin
        #1 begin
          generated_alias_observed = generated_view;
          generated_let_observed = generated_mask(generated_view);
        end
      end
    end
  endgenerate
  assign resolved = 8'h12;
  assign resolved = 8'h34;
  assign alias_source = 8'h5a;
  assign reverse_view = 8'ha5;
  assign partial_source = 8'ha6;
  initial begin
    #1 begin
      observed = resolved;
      port_observed = port_actual;
      uwire_port_observed = uwire_port_actual;
      let_observed = with_mask(resolved) | local_bias;
      qualified_let_observed = resolver_pkg::with_mask(resolved, 8'h30);
      alias_observed = alias_view;
      alias_roundtrip = reverse_source;
      partial_alias_observed = partial_view[3:0];
      shuffled_alias_observed = shuffled_view;
    end
    #1 begin
      $finish;
    end
  end
endmodule
)";
        assert(output.good());
    }
    fsim::project::Config nettype_config;
    nettype_config.base_directory = directory.path;
    nettype_config.project.name = "systemverilog-nettype";
    nettype_config.project.top = "sv:work.nettype_execution";
    nettype_config.project.time_resolution = "1ns";
    fsim::project::SourceSet nettype_sources;
    nettype_sources.language = fsim::project::Language::system_verilog;
    nettype_sources.standard = "2017";
    nettype_sources.library = "work";
    nettype_sources.files.push_back(nettype_source);
    nettype_config.source_sets.push_back(std::move(nettype_sources));
    const auto execute_nettype = [&](const fsim::app::SimulationEngine engine,
                                     const fsim::project::Optimization optimization) {
        auto execution_config = nettype_config;
        execution_config.build.optimization = optimization;
        execution_config.build.cache_path = directory.path
            / (optimization == fsim::project::Optimization::o0
                    ? "nettype-o0-cache"
                    : "nettype-o2-cache");
        fsim::diagnostic::Engine execution_diagnostics;
        auto execution_project = fsim::app::build_project(
            execution_config, execution_diagnostics);
        if (!execution_project) {
            fsim::diagnostic::print_text(
                std::cerr, execution_diagnostics);
        }
        assert(execution_project && !execution_diagnostics.has_error());
        const auto resolved = execution_project->design.find_signal(
            "nettype_execution.resolved");
        const auto port_actual = execution_project->design.find_signal(
            "nettype_execution.port_actual");
        const auto uwire_port_actual = execution_project->design.find_signal(
            "nettype_execution.uwire_port_actual");
        const auto port_formal = execution_project->design.find_signal(
            "nettype_execution.port_child.user_resolved");
        const auto uwire_port_formal = execution_project->design.find_signal(
            "nettype_execution.port_child.unresolved");
        const auto alias_source = execution_project->design.find_signal(
            "nettype_execution.alias_source");
        const auto alias_view = execution_project->design.find_signal(
            "nettype_execution.alias_view");
        const auto reverse_source = execution_project->design.find_signal(
            "nettype_execution.reverse_source");
        const auto reverse_view = execution_project->design.find_signal(
            "nettype_execution.reverse_view");
        const auto partial_source = execution_project->design.find_signal(
            "nettype_execution.partial_source");
        const auto partial_view = execution_project->design.find_signal(
            "nettype_execution.partial_view");
        assert(
            resolved && port_actual && uwire_port_actual
            && port_formal && uwire_port_formal
            && alias_source && alias_view
            && reverse_source && reverse_view
            && partial_source && partial_view);
        assert(alias_source == alias_view);
        assert(reverse_source == reverse_view);
        assert(partial_source != partial_view);
        assert(execution_project->design.signals().at(*resolved).resolution
            == fsim::runtime::simir::ResolutionKind::user_function);
        assert(*port_actual != *port_formal);
        assert(*uwire_port_actual != *uwire_port_formal);
        assert(execution_project->design.signals().at(*port_actual).resolution
            == fsim::runtime::simir::ResolutionKind::user_function);
        assert(execution_project->design.signals().at(*uwire_port_actual)
                   .resolution
            == fsim::runtime::simir::ResolutionKind::none);
        const auto design_state = execution_project->design.state();
        // A net of a user-defined nettype starts at its data type's
        // default, x for logic (IEEE 1800-2023 6.7.3).
        assert(design_state.signals.at(*port_actual)
                   .initial_value.to_msb_string()
            == "XXXXXXXX");
        assert(design_state.signals.at(*uwire_port_actual)
                   .initial_value.to_msb_string()
            == "ZZZZZZZZ");
        // A variable's declaration initializer is its value before time
        // zero (IEEE 1800-2017 6.8).
        assert(design_state.signals.at(*port_formal)
                   .initial_value.to_msb_string()
            == "10100101");
        assert(design_state.signals.at(*uwire_port_formal)
                   .initial_value.to_msb_string()
            == "00111100");
        const auto has_initializer = [&](
                                         const std::string_view suffix,
                                         const fsim::runtime::simir::SignalId target) {
            return std::ranges::any_of(
                design_state.processes,
                [&](const auto& process) {
                    return process.name.ends_with(suffix)
                        && std::ranges::any_of(
                            process.driver_regions,
                            [&](const auto& region) {
                                return region.signal == target;
                            });
                });
        };
        assert(has_initializer(
            "$declaration_initializer_user_resolved", *port_formal));
        assert(has_initializer(
            "$declaration_initializer_unresolved", *uwire_port_formal));
        fsim::diagnostic::Engine artifact_diagnostics;
        const auto runtime_state = fsim::app::serialize_runtime_state(
            execution_project->design, artifact_diagnostics);
        assert(runtime_state && !artifact_diagnostics.has_error());
        auto restored = fsim::app::deserialize_runtime_state(
            *runtime_state, "nettype-runtime", artifact_diagnostics);
        assert(restored && !artifact_diagnostics.has_error());
        assert(std::ranges::any_of(
            restored->processes(), [](const auto& runtime_process) {
                return runtime_process.name.find(".$alias_")
                    != std::string::npos
                    && runtime_process.switch_source_offset == 4
                    && runtime_process.switch_target_offset == 0
                    && runtime_process.switch_width == 4;
            }));
        assert(fsim::app::serialize_runtime_state(
                   *restored, artifact_diagnostics)
            == runtime_state);
        execution_project->design = std::move(*restored);
        fsim::app::Simulation execution {
            std::move(*execution_project),
            execution_config.run.max_deltas,
            engine
        };
        if (engine == fsim::app::SimulationEngine::compiled) {
            execution.await_all_native_compilation();
        } else {
            assert(execution.compiled_process_count() == 0U);
        }
        const auto nettype_observed = execution.find_signal(
            "nettype_execution.observed");
        const auto let_observed = execution.find_signal(
            "nettype_execution.let_observed");
        const auto qualified_let_observed = execution.find_signal(
            "nettype_execution.qualified_let_observed");
        const auto alias_observed = execution.find_signal(
            "nettype_execution.alias_observed");
        const auto alias_roundtrip = execution.find_signal(
            "nettype_execution.alias_roundtrip");
        const auto partial_alias_observed = execution.find_signal(
            "nettype_execution.partial_alias_observed");
        const auto shuffled_alias_observed = execution.find_signal(
            "nettype_execution.shuffled_alias_observed");
        const auto generated_alias_observed = execution.find_signal(
            "nettype_execution.generated_alias_observed");
        const auto generated_let_observed = execution.find_signal(
            "nettype_execution.generated_let_observed");
        const auto port_observed = execution.find_signal(
            "nettype_execution.port_observed");
        const auto uwire_port_observed = execution.find_signal(
            "nettype_execution.uwire_port_observed");
        assert(
            nettype_observed && let_observed && qualified_let_observed
            && alias_observed && alias_roundtrip
            && partial_alias_observed && shuffled_alias_observed
            && generated_alias_observed && generated_let_observed
            && port_observed && uwire_port_observed);
        const auto startup = execution.run(0U);
        assert(startup.status == fsim::runtime::RunStatus::time_limit);
        assert(execution.read_signal(*port_formal).to_msb_string()
            == "10100101");
        assert(execution.read_signal(*uwire_port_formal).to_msb_string()
            == "00111100");
        assert(execution.read_signal(*port_actual).to_msb_string()
            == "10100101");
        assert(execution.read_signal(*uwire_port_actual).to_msb_string()
            == "00111100");
        const auto result = execution.run();
        assert(result.status == fsim::runtime::RunStatus::stopped);
        assert(result.time == 2);
        return execution.read_signal(*nettype_observed).to_msb_string()
            + ":" + execution.read_signal(*let_observed).to_msb_string()
            + ":"
            + execution.read_signal(*qualified_let_observed).to_msb_string()
            + ":" + execution.read_signal(*alias_observed).to_msb_string()
            + ":" + execution.read_signal(*alias_roundtrip).to_msb_string()
            + ":"
            + execution.read_signal(*partial_alias_observed).to_msb_string()
            + ":"
            + execution.read_signal(*shuffled_alias_observed).to_msb_string()
            + ":"
            + execution.read_signal(*generated_alias_observed).to_msb_string()
            + ":"
            + execution.read_signal(*generated_let_observed).to_msb_string()
            + ":" + execution.read_signal(*port_observed).to_msb_string()
            + ":"
            + execution.read_signal(*uwire_port_observed).to_msb_string();
    };
    const auto nettype_reference = execute_nettype(
        fsim::app::SimulationEngine::interpreter,
        fsim::project::Optimization::o0);
    assert(nettype_reference
        == "00010010:10011111:00110010:01011010:10100101:1010:1001:"
           "11000011:11100011:10100101:00111100");
    assert(execute_nettype(
               fsim::app::SimulationEngine::compiled,
               fsim::project::Optimization::o0)
        == nettype_reference);
    assert(execute_nettype(
               fsim::app::SimulationEngine::compiled,
               fsim::project::Optimization::o2)
        == nettype_reference);
}
