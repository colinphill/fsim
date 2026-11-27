// SPDX-License-Identifier: Apache-2.0
#include "elaboration_vhdl_configuration_hir.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis.hpp"
#include "hierarchy_builder_internal.hpp"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::elaboration {

HierarchyBuilder::CompiledVhdlSubprogramValidationResult
HierarchyBuilder::validate_compiled_vhdl_subprograms(
    const semantic::vhdl::Unit& entity,
    const semantic::vhdl::Unit& architecture,
    const semantic::SpecializedHirUnit& specialized)
{
    CompiledVhdlSubprogramValidationResult result;
    const auto append_diagnostic
        = [&](std::string code, std::string message,
              const semantic::SourceSpanId source) {
              result.diagnostics.push_back({ std::move(code), std::move(message), source });
          };
    const auto name_equal = [](const std::string_view left,
                                const std::string_view right) {
        return vhdl_configuration_detail::configuration_name_equal(
            left, right);
    };
    const auto library_equal = [&](const std::string_view left,
                                   const std::string_view right) {
        return name_equal(
            left.empty() ? std::string_view { "work" } : left,
            right.empty() ? std::string_view { "work" } : right);
    };

    const semantic::CompiledDesignResolver resolver { specialized };
    // Homographs immediately within one declarative region (12.3, 4.5.1)
    // are rejected when the unit is analyzed (FSIM-VHDL-NAME-004).

    bool generic_callables_valid { true };
    const auto validate_generic_callables
        = [&](const std::span<const semantic::DeclarationId> declarations) {
              using Form = semantic::vhdl::DeclarationForm;
              for (const auto declaration_id : declarations) {
                  const auto declaration
                      = specialized.find_declaration(declaration_id);
                  if (!declaration || declaration->vhdl == nullptr
                      || !declaration->vhdl->package) {
                      continue;
                  }
                  const auto form = declaration->vhdl->form;
                  const auto function
                      = form == Form::generic_function_instance;
                  if (!function
                      && form != Form::generic_procedure_instance) {
                      continue;
                  }
                  const auto& template_name
                      = declaration->vhdl->package->template_name;
                  // Compile-time analysis of the instantiation's unit chose
                  // the uninstantiated subprogram of its kind or reported
                  // the name (4.4; NAME-001/002); only a unit not analyzed
                  // is checked here.
                  const bool analyzed_template
                      = resolver.vhdl_scope_analyzed(declaration->vhdl->scope);
                  if (!analyzed_template) {
                  // `function f is new f ...` names its template, not the
                  // instance it declares; an expanded name selects it from
                  // its package (IEEE 1076-2008 4.4, 8.3).
                  const auto template_resolution = resolver.resolve_vhdl(
                      template_name, declaration->vhdl->scope,
                      [](const semantic::CompiledDeclarationView& view) {
                          return view.vhdl == nullptr
                              || (view.vhdl->form
                                      != Form::generic_function_instance
                                  && view.vhdl->form
                                      != Form::generic_procedure_instance);
                      });
                  // A signature selects one of overloaded templates (IEEE
                  // 1076-2019 4.4).
                  auto selected_templates = template_resolution;
                  if (declaration->vhdl->alias_signature) {
                      std::erase_if(selected_templates.candidates,
                          [&](const semantic::DeclarationId candidate) {
                              const auto view
                                  = specialized.find_declaration(candidate);
                              if (!view || view->vhdl == nullptr) {
                                  return true;
                              }
                              return std::ranges::none_of(
                                  view->vhdl->children,
                                  [&](const semantic::DeclarationId child) {
                                      return resolver
                                          .vhdl_callable_matches_signature(
                                              *declaration->vhdl
                                                   ->alias_signature,
                                              declaration->vhdl->scope,
                                              child);
                                  });
                          });
                      selected_templates.status
                          = selected_templates.candidates.empty()
                          ? semantic::CompiledResolutionStatus::not_found
                          : selected_templates.candidates.size() == 1U
                          ? semantic::CompiledResolutionStatus::unique
                          : semantic::CompiledResolutionStatus::ambiguous;
                  }
                  const auto template_id = selected_templates.unique();
                  if (!template_id) {
                      append_diagnostic(
                          selected_templates.status
                                  == semantic::CompiledResolutionStatus::
                                      ambiguous
                              ? "FSIM-ELAB-VHGSUB-002"
                              : "FSIM-ELAB-VHGSUB-001",
                          selected_templates.status
                                  == semantic::CompiledResolutionStatus::
                                      ambiguous
                              ? "generic subprogram template is ambiguous"
                              : "generic subprogram template is not visible",
                          declaration->vhdl->source);
                      generic_callables_valid = false;
                      continue;
                  }
                  const auto template_declaration
                      = specialized.find_declaration(*template_id);
                  const auto expected_form = function
                      ? Form::generic_function_template
                      : Form::generic_procedure_template;
                  if (!template_declaration
                      || template_declaration->vhdl == nullptr
                      || template_declaration->vhdl->form
                          != expected_form) {
                      append_diagnostic(
                          "FSIM-ELAB-VHGSUB-003",
                          "generic subprogram instantiation selects the "
                          "wrong subprogram kind or a nongeneric subprogram",
                          declaration->vhdl->source);
                      generic_callables_valid = false;
                      continue;
                  }
                  }
                  const auto callable
                      = resolver.resolve_vhdl_callable(declaration_id)
                            .unique();
                  if (!callable) {
                      append_diagnostic(
                          "FSIM-ELAB-VHGSUB-004",
                          "generic subprogram template has no conforming "
                          "executable body",
                          declaration->vhdl->source);
                      generic_callables_valid = false;
                      continue;
                  }
                  // A recursive call in the body denotes the instance
                  // (IEEE 1076-2008 4.4); the resolver keeps its bindings.
              }
          };
    validate_generic_callables(entity.declarations);
    validate_generic_callables(architecture.declarations);
    // A call of an uninstantiated subprogram is rejected when its unit is
    // analyzed (IEEE 1076-2019 4.2.1; FSIM-VHDL-TYPE-004).

    // The package pairing reads only package units and their declarations,
    // which no instance specialization replaces, so its diagnostics are the
    // same for every instance; compute them once and replay them.
    if (!package_template_diagnostics_) {
        std::vector<CompiledVhdlSubprogramDiagnostic> package_diagnostics;
        const auto append_package_diagnostic
            = [&](std::string code, std::string message,
                  const semantic::SourceSpanId source) {
                  package_diagnostics.push_back(
                      { std::move(code), std::move(message), source });
              };
        for (const auto& specification_unit : compiled_->vhdl_units()) {
            if (specification_unit.kind != semantic::vhdl::UnitKind::package
                || !specification_unit.primary_name.empty()) {
                continue;
            }
            // BD2 E1 R2: units whose name equals the specification's ignoring
            // case (a superset of name_equal), table order, old predicate.
            const auto all_units = compiled_->vhdl_units();
            const auto is_body = [&](const semantic::vhdl::Unit& body_unit) {
                return body_unit.kind == semantic::vhdl::UnitKind::package
                    && !body_unit.primary_name.empty()
                    && library_equal(
                        specification_unit.library, body_unit.library)
                    && name_equal(specification_unit.name, body_unit.name);
            };
            const auto bodies = semantic::checked_find(
                "hierarchy_vhdl_subprograms.cpp:validate_compiled_vhdl_"
                "subprograms: package bodies of a package specification",
                [&] {
                    std::vector<std::size_t> positions;
                    for (const auto body_position :
                        compiled_->vhdl_units_named_ignoring_case(
                            specification_unit.name)) {
                        if (is_body(all_units[body_position])) {
                            positions.push_back(body_position);
                        }
                    }
                    return positions;
                },
                [&] {
                    std::vector<std::size_t> positions;
                    for (std::size_t position { }; position < all_units.size();
                         ++position) {
                        if (is_body(all_units[position])) {
                            positions.push_back(position);
                        }
                    }
                    return positions;
                });
            for (const auto body_position : bodies) {
                const auto& body_unit = all_units[body_position];
                for (const auto specification_id :
                    specification_unit.declarations) {
                    const auto specification
                        = specialized.find_declaration(specification_id);
                    if (!specification || specification->vhdl == nullptr) {
                        continue;
                    }
                    using Form = semantic::vhdl::DeclarationForm;
                    const auto form = specification->vhdl->form;
                    if (form != Form::generic_function_template
                        && form != Form::generic_procedure_template) {
                        continue;
                    }
                    // An overloaded template's body is the homograph whose
                    // generic list and profile conform (IEEE 1076-2008 4.10).
                    std::optional<semantic::CompiledDeclarationView>
                        first_body;
                    bool conforming_body { };
                    for (const auto candidate_id : body_unit.declarations) {
                        const auto body
                            = specialized.find_declaration(candidate_id);
                        if (!body || body->vhdl == nullptr
                            || body->vhdl->form != form
                            || !name_equal(
                                body->vhdl->name, specification->vhdl->name)) {
                            continue;
                        }
                        if (!first_body) {
                            first_body = body;
                        }
                        // The body's generic list and specification
                        // conform to the declaration's (IEEE 1076-2019
                        // 4.10).
                        if (semantic::vhdl_specifications_conform(*compiled_,
                                *specification->vhdl, *body->vhdl)) {
                            conforming_body = true;
                            break;
                        }
                    }
                    if (!first_body || conforming_body) {
                        continue;
                    }
                    append_package_diagnostic(
                        "FSIM-ELAB-VHGSUB-013",
                        "generic subprogram declaration and body do not have "
                        "conforming generic lists and callable profiles",
                        first_body->vhdl->source);
                }
            }
        }
        package_template_diagnostics_ = std::move(package_diagnostics);
    }
    for (const auto& diagnostic : *package_template_diagnostics_) {
        append_diagnostic(
            diagnostic.code, diagnostic.message, diagnostic.source);
        generic_callables_valid = false;
    }
    result.valid = generic_callables_valid;
    return result;
}

} // namespace fsim::elaboration
