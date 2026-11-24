// SPDX-License-Identifier: Apache-2.0
#include "elaboration_vhdl_configuration_hir.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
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
    bool callable_profiles_valid { true };
    const auto validate_callable_profiles
        = [&](const std::span<const semantic::DeclarationId> declarations) {
              for (const auto& duplicate :
                  resolver.duplicate_vhdl_callable_profiles(declarations)) {
                  const auto declaration = specialized.find_declaration(
                      duplicate.duplicate);
                  if (!declaration || declaration->vhdl == nullptr) {
                      continue;
                  }
                  append_diagnostic(
                      duplicate.function
                          ? "FSIM-ELAB-VHOVER-003"
                          : "FSIM-ELAB-VHOVER-006",
                      "duplicate VHDL "
                          + std::string { duplicate.function
                                  ? "function profile '"
                                  : "procedure profile '" }
                          + declaration->vhdl->name + "'",
                      declaration->vhdl->source);
                  callable_profiles_valid = false;
              }
          };
    validate_callable_profiles(entity.declarations);
    validate_callable_profiles(architecture.declarations);
    if (!callable_profiles_valid) {
        result.valid = false;
        return result;
    }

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
    // A call of a template that is not yet instantiated, in an expression of
    // the entity or the architecture.
    const auto check_template_call
        = [&](const semantic::vhdl::Expression& expression) {
              using Form = semantic::vhdl::DeclarationForm;
              if (expression.kind != semantic::vhdl::ExpressionKind::call
                  || !expression.referenced_name) {
                  return;
              }
              std::vector<semantic::DeclarationId> targets;
              if (expression.referenced_name->selected) {
                  targets.push_back(*expression.referenced_name->selected);
              }
              targets.insert(targets.end(),
                  expression.referenced_name->overloads.begin(),
                  expression.referenced_name->overloads.end());
              const auto is_template
                  = [&](const semantic::DeclarationId target_id) {
                        const auto target
                            = specialized.find_declaration(target_id);
                        return target && target->vhdl != nullptr
                            && (target->vhdl->form
                                    == Form::generic_function_template
                                || target->vhdl->form
                                    == Form::generic_procedure_template);
                    };
              // `function f is new f ...` adds an instance homograph; a call
              // that can denote it is not a call of the template (IEEE
              // 1076-2008 4.4, 12.3).
              const auto template_call
                  = std::ranges::any_of(targets, is_template)
                  && std::ranges::all_of(targets, is_template);
              if (!template_call) {
                  return;
              }
              append_diagnostic(
                  "FSIM-ELAB-VHGSUB-006",
                  "generic subprogram template is called before being "
                  "instantiated",
                  expression.source);
              generic_callables_valid = false;
          };
    const auto& all_expressions = compiled_->vhdl_hir.expressions();
    const auto* entity_items = compiled_->vhdl_unit_items(entity.id);
    const auto* architecture_items
        = compiled_->vhdl_unit_items(architecture.id);
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 walk over every
        // expression, selecting the calls whose scope belongs to the entity
        // or the architecture. The scope found by id is the table's first
        // scope of that id; it is built once here, not per expression.
        std::unordered_map<std::uint32_t, semantic::UnitId> first_scope_unit;
        for (const auto& scope : compiled_->semantics.scopes()) {
            first_scope_unit.try_emplace(scope.id.value(), scope.unit);
        }
        std::vector<std::size_t> old_calls;
        for (std::size_t position { }; position < all_expressions.size();
             ++position) {
            const auto& expression = all_expressions[position];
            if (expression.kind != semantic::vhdl::ExpressionKind::call) {
                continue;
            }
            const auto expression_scope
                = first_scope_unit.find(expression.scope.value());
            if (expression_scope == first_scope_unit.end()
                || (expression_scope->second != entity.id
                    && expression_scope->second != architecture.id)) {
                continue;
            }
            old_calls.push_back(position);
        }
        std::vector<std::size_t> new_calls;
        for (const auto* const items : { entity_items, architecture_items }) {
            if (items == nullptr
                || (items == architecture_items && entity.id == architecture.id)) {
                continue;
            }
            for (const auto position : items->expressions) {
                if (all_expressions[position].kind
                    == semantic::vhdl::ExpressionKind::call) {
                    new_calls.push_back(position);
                }
            }
        }
        std::ranges::sort(new_calls);
        if (old_calls != new_calls) {
            semantic::detail::lookup_shadow_mismatch(
                "hierarchy_vhdl_subprograms.cpp:validate_compiled_vhdl_"
                "subprograms: template-call expressions of the entity and "
                "architecture");
        }
    }
    if (entity.id == architecture.id) {
        for (const auto position : entity_items->expressions) {
            check_template_call(all_expressions[position]);
        }
    } else {
        // The two units' expression positions, merged back into HIR order.
        const auto& left = entity_items->expressions;
        const auto& right = architecture_items->expressions;
        std::size_t left_index { };
        std::size_t right_index { };
        while (left_index < left.size() || right_index < right.size()) {
            const auto take_left = right_index == right.size()
                || (left_index < left.size()
                    && left[left_index] < right[right_index]);
            check_template_call(all_expressions[take_left
                    ? left[left_index++]
                    : right[right_index++]]);
        }
    }

    const auto generic_template_profile
        = [&](const semantic::vhdl::Declaration& declaration) {
              std::vector<semantic::DeclarationId> generics;
              std::optional<semantic::DeclarationId> callable;
              for (const auto child : declaration.children) {
                  const auto record = specialized.find_declaration(child);
                  if (!record || record->vhdl == nullptr) {
                      continue;
                  }
                  using Form = semantic::vhdl::DeclarationForm;
                  const auto form = record->vhdl->form;
                  if (semantic::vhdl::is_generic_formal(form)) {
                      generics.push_back(child);
                  } else if (form == Form::function
                      || form == Form::procedure) {
                      callable = child;
                  }
              }
              return std::pair { std::move(generics), callable };
          };
    // Two subtype indications conform when they name the same type mark
    // in their own scopes; a generic type of the declaration's generic list
    // corresponds to the same-named one of the body's (IEEE 1076-2008 4.10).
    // Names of the generic types common to the two generic lists being
    // compared; such a type mark denotes corresponding generics.
    std::vector<std::string> corresponding_generic_types;
    const auto both_generic_types
        = [&](const semantic::vhdl::SubtypeIndication& left,
              const semantic::vhdl::SubtypeIndication& right) {
              const auto name = simple_name_of(left.type_mark.spelling);
              return left.constraints.empty() && right.constraints.empty()
                  && name_equal(
                      name, simple_name_of(right.type_mark.spelling))
                  && std::ranges::any_of(corresponding_generic_types,
                      [&](const std::string& generic) {
                          return name_equal(generic, name);
                      });
          };
    const auto subtypes_conform
        = [&](const semantic::vhdl::SubtypeIndication& left,
              const semantic::ScopeId left_scope,
              const semantic::vhdl::SubtypeIndication& right,
              const semantic::ScopeId right_scope) {
              const auto left_name
                  = simple_name_of(left.type_mark.spelling);
              const auto right_name
                  = simple_name_of(right.type_mark.spelling);
              return (left_name.empty() || right_name.empty()
                         || name_equal(left_name, right_name))
                  && (both_generic_types(left, right)
                      || semantic::CompiledDesignResolver { specialized }
                             .vhdl_subtype_profiles_match(
                                 left, left_scope, right, right_scope));
          };
    const auto callables_conform
        = [&](const semantic::DeclarationId left_id,
              const semantic::DeclarationId right_id) {
              if (resolver.vhdl_callable_profile_matches(
                      left_id, right_id, true)) {
                  return true;
              }
              const auto left = specialized.find_declaration(left_id);
              const auto right = specialized.find_declaration(right_id);
              if (!left || left->vhdl == nullptr || !left->vhdl->callable
                  || !right || right->vhdl == nullptr
                  || !right->vhdl->callable) {
                  return false;
              }
              const auto& left_callable = *left->vhdl->callable;
              const auto& right_callable = *right->vhdl->callable;
              if (left_callable.function != right_callable.function
                  || left_callable.formals.size()
                      != right_callable.formals.size()
                  || left_callable.return_type.has_value()
                      != right_callable.return_type.has_value()) {
                  return false;
              }
              if (left_callable.return_type
                  && !subtypes_conform(*left_callable.return_type,
                      left->vhdl->scope, *right_callable.return_type,
                      right->vhdl->scope)) {
                  return false;
              }
              for (std::size_t index { };
                  index < left_callable.formals.size(); ++index) {
                  const auto left_formal = specialized.find_declaration(
                      left_callable.formals[index]);
                  const auto right_formal = specialized.find_declaration(
                      right_callable.formals[index]);
                  if (!left_formal || left_formal->vhdl == nullptr
                      || !left_formal->vhdl->subtype || !right_formal
                      || right_formal->vhdl == nullptr
                      || !right_formal->vhdl->subtype
                      || !subtypes_conform(*left_formal->vhdl->subtype,
                          left_formal->vhdl->scope,
                          *right_formal->vhdl->subtype,
                          right_formal->vhdl->scope)) {
                      return false;
                  }
              }
              return true;
          };
    const auto generic_formals_conform
        = [&](const std::span<const semantic::DeclarationId> specification,
              const std::span<const semantic::DeclarationId> body) {
              if (specification.size() != body.size()) {
                  return false;
              }
              for (std::size_t index { }; index < specification.size();
                  ++index) {
                  const auto left = specialized.find_declaration(
                      specification[index]);
                  const auto right = specialized.find_declaration(
                      body[index]);
                  if (!left || left->vhdl == nullptr
                      || !right || right->vhdl == nullptr
                      || left->vhdl->form != right->vhdl->form
                      || !name_equal(
                          left->vhdl->name, right->vhdl->name)) {
                      return false;
                  }
                  if ((left->vhdl->subtype || right->vhdl->subtype)
                      && (!left->vhdl->subtype || !right->vhdl->subtype
                          || !subtypes_conform(*left->vhdl->subtype,
                              left->vhdl->scope, *right->vhdl->subtype,
                              right->vhdl->scope))) {
                      return false;
                  }
                  if ((left->vhdl->callable || right->vhdl->callable)
                      && !callables_conform(
                          specification[index], body[index])) {
                      return false;
                  }
              }
              return true;
          };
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
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the units the 2ca63ec8 loop
                // over every unit passed through its filter, compared with
                // the same filter applied to the indexed candidates.
                std::vector<std::size_t> old_bodies;
                for (std::size_t position { }; position < all_units.size();
                     ++position) {
                    const auto& body_unit = all_units[position];
                    if (body_unit.kind == semantic::vhdl::UnitKind::package
                        && !body_unit.primary_name.empty()
                        && library_equal(
                            specification_unit.library, body_unit.library)
                        && name_equal(
                            specification_unit.name, body_unit.name)) {
                        old_bodies.push_back(position);
                    }
                }
                std::vector<std::size_t> new_bodies;
                for (const auto body_position :
                    compiled_->vhdl_units_named_ignoring_case(
                        specification_unit.name)) {
                    const auto& body_unit = all_units[body_position];
                    if (body_unit.kind == semantic::vhdl::UnitKind::package
                        && !body_unit.primary_name.empty()
                        && library_equal(
                            specification_unit.library, body_unit.library)
                        && name_equal(
                            specification_unit.name, body_unit.name)) {
                        new_bodies.push_back(body_position);
                    }
                }
                if (old_bodies != new_bodies) {
                    semantic::detail::lookup_shadow_mismatch(
                        "hierarchy_vhdl_subprograms.cpp:validate_compiled_"
                        "vhdl_subprograms: package bodies of a package "
                        "specification");
                }
            }
            for (const auto body_position :
                compiled_->vhdl_units_named_ignoring_case(
                    specification_unit.name)) {
                const auto& body_unit = all_units[body_position];
                if (body_unit.kind != semantic::vhdl::UnitKind::package
                    || body_unit.primary_name.empty()
                    || !library_equal(
                        specification_unit.library, body_unit.library)
                    || !name_equal(
                        specification_unit.name, body_unit.name)) {
                    continue;
                }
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
                    const auto specification_profile
                        = generic_template_profile(*specification->vhdl);
                    corresponding_generic_types.clear();
                    for (const auto generic : specification_profile.first) {
                        const auto record = specialized.find_declaration(generic);
                        if (record && record->vhdl != nullptr
                            && record->vhdl->form == Form::generic_type) {
                            corresponding_generic_types.push_back(
                                record->vhdl->name);
                        }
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
                        const auto body_profile
                            = generic_template_profile(*body->vhdl);
                        const auto callable_conforms
                            = specification_profile.second
                            && body_profile.second
                            && callables_conform(
                                *specification_profile.second,
                                *body_profile.second);
                        if (generic_formals_conform(
                                specification_profile.first,
                                body_profile.first)
                            && callable_conforms) {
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
