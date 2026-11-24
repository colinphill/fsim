// SPDX-License-Identifier: Apache-2.0
#include "elaboration_vhdl_configuration_hir.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "hierarchy_builder_internal.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::elaboration {
namespace {

    // Whether the formal part of an association denotes `declaration`
    // (IEEE 1076-2019 6.5.7.1): the declaration stored by name analysis
    // (Name::selected); an analyzed formal without one denotes no
    // declaration. Only a formal of a unit without analysis is compared by
    // its spelling.
    bool compiled_vhdl_formal_denotes(
        const semantic::vhdl::Name& formal,
        const semantic::DeclarationId declaration,
        const std::string_view declared_name)
    {
        if (formal.selected) {
            return *formal.selected == declaration;
        }
        if (formal.analyzed) {
            return false;
        }
        // BD2 E3/E6: non-analyzed units
        return vhdl_configuration_detail::configuration_name_equal(
            formal.spelling, declared_name);
    }

    // The declaration the actual of an association names, when it is a name
    // analysis resolved.
    std::optional<semantic::DeclarationId>
    compiled_vhdl_association_actual_declaration(
        const semantic::CompiledDesign& compiled,
        const semantic::vhdl::Association& association)
    {
        if (association.kind != semantic::vhdl::AssociationKind::expression
            || !association.expression) {
            return std::nullopt;
        }
        const auto expression = compiled.find_expression(*association.expression);
        if (!expression || expression->vhdl == nullptr
            || expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::name
            || !expression->vhdl->referenced_name
            || !expression->vhdl->referenced_name->analyzed) {
            // Not analyzed: a link-time selection is not authoritative;
            // callers fall back to the actual's spelling (BD2 E3/E6).
            return std::nullopt;
        }
        return expression->vhdl->referenced_name->selected;
    }

    std::optional<std::string> compiled_vhdl_association_actual_name(
        const semantic::CompiledDesign& compiled,
        const semantic::vhdl::Association& association)
    {
        if (association.kind != semantic::vhdl::AssociationKind::expression
            || !association.expression) {
            return std::nullopt;
        }
        const auto expression = compiled.find_expression(*association.expression);
        if (!expression || expression->vhdl == nullptr
            || expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::name) {
            return std::nullopt;
        }
        if (expression->vhdl->referenced_name
            && expression->vhdl->referenced_name->selected) {
            const auto declaration = compiled.find_declaration(
                *expression->vhdl->referenced_name->selected);
            if (declaration && declaration->vhdl != nullptr) {
                return declaration->vhdl->name;
            }
        }
        return expression->vhdl->text;
    }

    // The entity's associations of a component instance: the binding
    // indication's map, with each local the binding names replaced by the
    // instance's actual for it (the local is that actual, IEEE 1076-2019
    // 14.5.4), or the instance's map alone under the default binding
    // (7.3.3). A binding actual that is not a plain local (`f(c)`,
    // `c(3 downto 2)`) keeps the local's name: the elaborated implied block
    // binds that local to the actual's signal. A formal conversion
    // (`f(s) => d`) is no association of the entity; it is collected in
    // `formal_conversions` for the implied block to lower.
    std::vector<semantic::vhdl::Association>
    compose_compiled_vhdl_associations(
        const semantic::CompiledDesign& compiled,
        const std::span<const semantic::vhdl::Association> instance,
        const std::span<const semantic::vhdl::Association> binding,
        const std::span<const semantic::DeclarationId> component_formals,
        std::vector<const semantic::vhdl::Association*>* const
            formal_conversions)
    {
        if (binding.empty()) {
            return std::vector<semantic::vhdl::Association> {
                instance.begin(), instance.end()
            };
        }
        std::vector<semantic::vhdl::Association> result;
        result.reserve(binding.size() + instance.size());
        std::vector<bool> consumed(instance.size());
        for (const auto& mapped : binding) {
            if (mapped.formal_conversion) {
                if (formal_conversions != nullptr) {
                    formal_conversions->push_back(&mapped);
                }
                continue;
            }
            auto composed = mapped;
            const auto component_formal = compiled_vhdl_association_actual_name(
                compiled, mapped);
            const auto component_formal_id
                = compiled_vhdl_association_actual_declaration(compiled, mapped);
            if (component_formal) {
                bool substituted { };
                for (std::size_t index = 0U; index < instance.size(); ++index) {
                    if (!instance[index].formal
                        || !(component_formal_id
                                ? compiled_vhdl_formal_denotes(
                                      *instance[index].formal,
                                      *component_formal_id, *component_formal)
                                : vhdl_configuration_detail::
                                      configuration_name_equal(
                                          // BD2 E3/E6: non-analyzed units
                                          instance[index].formal->spelling,
                                          *component_formal))) {
                        continue;
                    }
                    composed.kind = instance[index].kind;
                    composed.expression = instance[index].expression;
                    composed.type = instance[index].type;
                    consumed[index] = true;
                    substituted = true;
                    break;
                }
                if (!substituted) {
                    const auto formal = std::ranges::find_if(
                        component_formals,
                        [&](const semantic::DeclarationId declaration_id) {
                            const auto declaration
                                = compiled.find_declaration(declaration_id);
                            return declaration
                                && declaration->vhdl != nullptr
                                && (component_formal_id
                                    ? declaration_id == *component_formal_id
                                    // BD2 E3/E6: non-analyzed units
                                    : vhdl_configuration_detail::
                                          configuration_name_equal(
                                              declaration->vhdl->name,
                                              *component_formal));
                        });
                    const auto index = formal == component_formals.end()
                        ? component_formals.size()
                        : static_cast<std::size_t>(std::distance(
                              component_formals.begin(), formal));
                    if (index < instance.size()
                        && !instance[index].formal) {
                        composed.kind = instance[index].kind;
                        composed.expression = instance[index].expression;
                        composed.type = instance[index].type;
                        consumed[index] = true;
                    } else if (index < component_formals.size()) {
                        // An unassociated local generic constant has its
                        // default value (IEEE 1076-2008 6.5.6.2), which is
                        // what the binding map then reads.
                        const auto declaration = compiled.find_declaration(
                            component_formals[index]);
                        if (declaration && declaration->vhdl != nullptr
                            && declaration->vhdl->form
                                == semantic::vhdl::DeclarationForm::
                                    generic_constant
                            && declaration->vhdl->initializer
                            && composed.kind
                                == semantic::vhdl::AssociationKind::
                                    expression) {
                            composed.expression
                                = declaration->vhdl->initializer;
                        } else if (declaration && declaration->vhdl != nullptr
                            && declaration->vhdl->form
                                == semantic::vhdl::DeclarationForm::port) {
                            // An unassociated local port is open
                            // (6.5.6.3), and so is the formal it binds.
                            composed.kind
                                = semantic::vhdl::AssociationKind::open;
                            composed.expression.reset();
                        }
                    }
                }
            }
            result.push_back(std::move(composed));
        }
        // With a map aspect in the binding indication the entity's formals
        // are associated by that map alone (7.3.2.1, 7.3.3): a local the
        // map does not name reaches no formal (a local port so left is an
        // error, 6.5.7.3, check_compiled_vhdl_binding_local_ports).
        (void)consumed;
        return result;
    }

}

namespace hierarchy_vhdl_associations_detail {

    const char* generic_diagnostic_code(
        const semantic::SpecializedHirAssociationDiagnostic diagnostic)
    {
        using Diagnostic = semantic::SpecializedHirAssociationDiagnostic;
        switch (diagnostic) {
        case Diagnostic::invalid_actual:
        case Diagnostic::ambiguous_name:
            return "FSIM-ELAB-GENERIC-001";
        case Diagnostic::duplicate_actual:
            return "FSIM-ELAB-GENERIC-002";
        case Diagnostic::association_order:
            return "FSIM-ELAB-GENERIC-003";
        case Diagnostic::subtype_constraint:
            return "FSIM-ELAB-GENERIC-008";
        case Diagnostic::missing_type_actual:
        case Diagnostic::type_actual_for_value_parameter:
        case Diagnostic::value_actual_for_type_parameter:
        case Diagnostic::type_actual_not_packed:
            return "FSIM-ELAB-GENERIC-001";
        case Diagnostic::callable_result_profile:
            return "FSIM-ELAB-VHFUNC-003";
        case Diagnostic::callable_name_required:
        case Diagnostic::callable_no_match:
        case Diagnostic::callable_ambiguous:
        case Diagnostic::callable_body_missing:
        case Diagnostic::callable_impure:
        case Diagnostic::callable_wrong_kind:
        case Diagnostic::callable_scoped:
        case Diagnostic::callable_language_mismatch:
        case Diagnostic::callable_time_dependent:
            return "FSIM-ELAB-GENERIC-001";
        case Diagnostic::package_language_mismatch:
            return "FSIM-ELAB-VHPKG-002";
        }
        return "FSIM-ELAB-GENERIC-001";
    }

}

HierarchyBuilder::CompiledVhdlAssociationResolution
HierarchyBuilder::resolve_compiled_vhdl_associations(
    const semantic::UnitId child_id,
    const semantic::vhdl::Instance& record,
    const semantic::vhdl::Instance& effective_instance,
    const semantic::SpecializedHirUnit& working_specialization,
    const semantic::vhdl::ComponentConfiguration* const selected_rule,
    const semantic::vhdl::Unit* const target_entity)
{
    CompiledVhdlAssociationResolution result;
    result.generic_bindings
        = semantic::resolve_specialized_hir_associations(
            *compiled_, child_id,
            semantic::CompiledInstanceView { nullptr, &effective_instance },
            semantic::SpecializedHirAssociationSurface::parameters,
            &working_specialization);
    result.port_bindings
        = semantic::resolve_specialized_hir_associations(
            *compiled_, child_id,
            semantic::CompiledInstanceView { nullptr, &effective_instance },
            semantic::SpecializedHirAssociationSurface::ports,
            &working_specialization);

    const auto association_has_source
        = [](const std::span<const semantic::vhdl::Association> associations,
              const semantic::SourceSpanId source) {
              return source.valid()
                  && std::ranges::any_of(
                      associations,
                      [&](const semantic::vhdl::Association& association) {
                          return association.source == source;
                      });
          };
    const auto append_diagnostic
        = [&](std::string code, std::string message,
              const semantic::SourceSpanId source) {
              result.diagnostics.push_back({ std::move(code), std::move(message), source });
          };
    const auto& generic_bindings = result.generic_bindings;
    const auto& port_bindings = result.port_bindings;

    if (!generic_bindings && generic_bindings.issues.empty()) {
        const auto diagnostic = record.component
                && association_has_source(
                    record.generic_map, generic_bindings.error_source)
            ? std::string { "FSIM-ELAB-VHCOMP-008" }
            : selected_rule != nullptr && record.component
            ? std::string { "FSIM-ELAB-VHCOMP-010" }
            : selected_rule != nullptr
            ? std::string { "FSIM-ELAB-VHCONFIG-016" }
            : std::string {
                  hierarchy_vhdl_associations_detail::generic_diagnostic_code(
                      semantic::SpecializedHirAssociationDiagnostic::
                          invalid_actual)
              };
        append_diagnostic(
            diagnostic,
            "compiled VHDL generic association for '" + record.name
                + "' is unsupported: " + generic_bindings.error,
            generic_bindings.error_source.valid()
                ? generic_bindings.error_source
                : record.source);
    }
    for (const auto& issue : generic_bindings.issues) {
        const bool component_actual = record.component
            && association_has_source(record.generic_map, issue.source);
        auto diagnostic = component_actual
            ? std::string { "FSIM-ELAB-VHCOMP-008" }
            : selected_rule != nullptr && record.component
            ? std::string { "FSIM-ELAB-VHCOMP-010" }
            : selected_rule != nullptr
            ? std::string { "FSIM-ELAB-VHCONFIG-016" }
            : std::string {
                  hierarchy_vhdl_associations_detail::generic_diagnostic_code(
                      issue.diagnostic)
              };
        if (issue.callable_function
            && issue.diagnostic
                == semantic::SpecializedHirAssociationDiagnostic::
                    callable_language_mismatch) {
            diagnostic = *issue.callable_function
                ? "FSIM-ELAB-VHFUNC-002"
                : "FSIM-ELAB-VHPROC-002";
        }
        if (issue.formal) {
            const auto formal = compiled_->find_declaration(*issue.formal);
            const bool unspecified_type_formal
                = formal && formal->vhdl != nullptr
                && formal->vhdl->subtype
                && formal->vhdl->subtype->unspecified_class
                    != semantic::vhdl::UnspecifiedTypeClass::none;
            if (unspecified_type_formal) {
                diagnostic = "FSIM-ELAB-VHUNSPEC-002";
            }
            if (formal && formal->vhdl != nullptr
                && formal->vhdl->form
                    == semantic::vhdl::DeclarationForm::generic_type
                && !unspecified_type_formal) {
                using AssociationDiagnostic
                    = semantic::SpecializedHirAssociationDiagnostic;
                // 6.5.7.2: the actual of a formal generic type is a subtype
                // indication. A name that denotes no visible declaration is
                // GENTYPE-003; a value, or a name of anything but a type or
                // subtype, is no subtype indication (GENTYPE-002).
                switch (issue.diagnostic) {
                case AssociationDiagnostic::missing_type_actual:
                    diagnostic = "FSIM-ELAB-GENTYPE-001";
                    break;
                case AssociationDiagnostic::invalid_actual:
                    diagnostic = "FSIM-ELAB-GENTYPE-003";
                    break;
                case AssociationDiagnostic::value_actual_for_type_parameter:
                    diagnostic = "FSIM-ELAB-GENTYPE-002";
                    break;
                default:
                    break;
                }
            }
            if ((!component_actual
                    || issue.diagnostic
                        == semantic::SpecializedHirAssociationDiagnostic::
                            callable_language_mismatch)
                && formal && formal->vhdl != nullptr
                && (formal->vhdl->form
                        == semantic::vhdl::DeclarationForm::generic_function
                    || formal->vhdl->form
                        == semantic::vhdl::DeclarationForm::generic_procedure)) {
                using AssociationDiagnostic
                    = semantic::SpecializedHirAssociationDiagnostic;
                const bool function = formal->vhdl->form
                    == semantic::vhdl::DeclarationForm::generic_function;
                switch (issue.diagnostic) {
                case AssociationDiagnostic::callable_result_profile:
                case AssociationDiagnostic::callable_name_required:
                    diagnostic = function ? "FSIM-ELAB-VHFUNC-003"
                                          : "FSIM-ELAB-VHPROC-003";
                    break;
                case AssociationDiagnostic::callable_no_match:
                    diagnostic = function ? "FSIM-ELAB-VHFUNC-005"
                                          : "FSIM-ELAB-VHPROC-005";
                    break;
                case AssociationDiagnostic::callable_ambiguous:
                    diagnostic = function ? "FSIM-ELAB-VHFUNC-006"
                                          : "FSIM-ELAB-VHPROC-006";
                    break;
                case AssociationDiagnostic::callable_body_missing:
                    diagnostic = function ? "FSIM-ELAB-VHFUNC-007"
                                          : "FSIM-ELAB-VHPROC-007";
                    break;
                case AssociationDiagnostic::callable_impure:
                    diagnostic = "FSIM-ELAB-VHFUNC-008";
                    break;
                case AssociationDiagnostic::callable_wrong_kind:
                    diagnostic = function ? "FSIM-ELAB-VHFUNC-005"
                                          : "FSIM-ELAB-VHPROC-008";
                    break;
                case AssociationDiagnostic::callable_scoped:
                    diagnostic = function ? "FSIM-ELAB-VHFUNC-005"
                                          : "FSIM-ELAB-VHPROC-012";
                    break;
                case AssociationDiagnostic::callable_language_mismatch:
                    diagnostic = function ? "FSIM-ELAB-VHFUNC-002"
                                          : "FSIM-ELAB-VHPROC-002";
                    break;
                case AssociationDiagnostic::callable_time_dependent:
                    diagnostic = "FSIM-ELAB-VHPROC-009";
                    break;
                default:
                    break;
                }
            }
        }
        if (issue.diagnostic
            == semantic::SpecializedHirAssociationDiagnostic::
                type_actual_for_value_parameter) {
            diagnostic = "FSIM-ELAB-GENTYPE-005";
        }
        if (issue.diagnostic
            == semantic::SpecializedHirAssociationDiagnostic::
                value_actual_for_type_parameter) {
            diagnostic = "FSIM-ELAB-GENTYPE-002";
        }
        append_diagnostic(
            std::move(diagnostic), issue.message,
            issue.source.valid() ? issue.source : record.source);
    }

    if (!port_bindings && port_bindings.issues.empty()) {
        const auto diagnostic = record.component
                && association_has_source(
                    record.port_map, port_bindings.error_source)
            ? std::string { "FSIM-ELAB-VHCOMP-009" }
            : selected_rule != nullptr
            ? std::string { "FSIM-ELAB-VHCONFIG-016" }
            : std::string { "FSIM-ELAB-HIR-001" };
        append_diagnostic(
            diagnostic,
            "compiled VHDL port association for '" + record.name
                + "' is unsupported: " + port_bindings.error,
            port_bindings.error_source.valid()
                ? port_bindings.error_source
                : record.source);
    }
    for (const auto& issue : port_bindings.issues) {
        const auto diagnostic = record.component
                && association_has_source(record.port_map, issue.source)
            ? "FSIM-ELAB-VHCOMP-009"
            : selected_rule != nullptr
            ? "FSIM-ELAB-VHCONFIG-016"
            : "FSIM-ELAB-HIR-001";
        append_diagnostic(
            diagnostic, issue.message,
            issue.source.valid() ? issue.source : record.source);
    }
    if (record.component && target_entity != nullptr) {
        for (const auto declaration_id : target_entity->declarations) {
            const auto declaration = compiled_->find_declaration(declaration_id);
            if (!declaration || declaration->vhdl == nullptr
                || declaration->vhdl->form
                    != semantic::vhdl::DeclarationForm::generic_package) {
                continue;
            }
            const auto binding = std::ranges::find(
                generic_bindings.bindings, declaration_id,
                &semantic::SpecializedHirAssociationBinding::formal);
            if (binding != generic_bindings.bindings.end()
                && binding->actual_declaration) {
                continue;
            }
            append_diagnostic(
                "FSIM-ELAB-VHCOMP-008",
                "component generic package '" + declaration->vhdl->name
                    + "' requires an actual package instance",
                record.source);
        }
    }

    return result;
}

std::unordered_set<std::uint32_t>
HierarchyBuilder::materialize_compiled_vhdl_component_port_defaults(
    const semantic::vhdl::Instance& record,
    const semantic::vhdl::Declaration* const component,
    const semantic::vhdl::Unit* const target_entity,
    std::vector<semantic::SpecializedHirAssociationBinding>& port_bindings)
{
    std::unordered_set<std::uint32_t> defaulted_port_formals;
    if (component == nullptr || !component->component
        || target_entity == nullptr) {
        return defaulted_port_formals;
    }

    std::vector<semantic::DeclarationId> target_ports;
    for (const auto declaration_id : target_entity->declarations) {
        const auto declaration = compiled_->find_declaration(declaration_id);
        if (declaration && declaration->vhdl != nullptr
            && declaration->vhdl->form
                == semantic::vhdl::DeclarationForm::port) {
            target_ports.push_back(declaration_id);
        }
    }
    std::vector<const semantic::vhdl::Association*> positional_actuals;
    for (const auto& association : record.port_map) {
        if (!association.formal) {
            positional_actuals.push_back(&association);
        }
    }
    for (auto& binding : port_bindings) {
        const auto target = std::ranges::find(target_ports, binding.formal);
        if (target == target_ports.end()) {
            continue;
        }
        const auto index = static_cast<std::size_t>(
            std::distance(target_ports.begin(), target));
        if (index >= component->component->ports.size()) {
            continue;
        }
        const auto component_formal = compiled_->find_declaration(
            component->component->ports[index]);
        if (!component_formal || component_formal->vhdl == nullptr
            || !component_formal->vhdl->initializer) {
            continue;
        }
        const auto named_actual = std::ranges::find_if(
            record.port_map,
            [&](const semantic::vhdl::Association& association) {
                return association.formal
                    && compiled_vhdl_formal_denotes(*association.formal,
                        component->component->ports[index],
                        component_formal->vhdl->name);
            });
        const auto* explicit_actual
            = named_actual != record.port_map.end()
            ? &*named_actual
            : index < positional_actuals.size()
            ? positional_actuals[index]
            : nullptr;
        if (explicit_actual != nullptr
            && explicit_actual->kind
                == semantic::vhdl::AssociationKind::expression) {
            continue;
        }
        // Only an unassociated local port of mode in reads as its default
        // value; a local port of another mode is open (IEEE 1076-2008
        // 6.5.6.3), leaving the entity port its own signal.
        if (compiled_port_direction(component_formal->vhdl->direction)
            != frontend::PortDirection::Input) {
            continue;
        }
        binding.kind
            = semantic::SpecializedHirAssociationKind::expression;
        binding.expression = component_formal->vhdl->initializer;
        binding.actual_declaration.reset();
        defaulted_port_formals.insert(binding.formal.value());
    }
    return defaulted_port_formals;
}

std::vector<const semantic::vhdl::Declaration*>
HierarchyBuilder::collect_visible_compiled_vhdl_components(
    const semantic::vhdl::Unit& architecture,
    const semantic::SpecializedHirUnit& working_specialization,
    const semantic::ScopeId instance_scope,
    const std::string_view target_name)
{
    std::vector<const semantic::vhdl::Declaration*> visible_components;
    const auto selected_parts = vhdl_configuration_detail::
        configuration_name_parts(target_name);
    if (selected_parts.empty()) {
        return visible_components;
    }
    const auto simple_target = selected_parts.back();
    const auto selected_package = selected_parts.size() >= 2U
        ? selected_parts[selected_parts.size() - 2U]
        : std::string_view { };
    const auto selected_library = selected_parts.size() >= 3U
        ? selected_parts[selected_parts.size() - 3U]
        : std::string_view { };
    const auto& scopes = compiled_->semantics.scopes();
    const auto& units = compiled_->semantics.units();
    const auto find_scope = [&](const semantic::ScopeId id) {
        return semantic::find_by_id(scopes, id);
    };
    const auto name_equal = [](
                                const std::string_view left,
                                const std::string_view right) {
        return vhdl_configuration_detail::configuration_name_equal(
            left, right);
    };
    const auto library_equal = [&](
                                   const std::string_view left,
                                   const std::string_view right) {
        return name_equal(
            left.empty() ? std::string_view { "work" } : left,
            right.empty() ? std::string_view { "work" } : right);
    };
    // The number of declarative regions between the instance and an
    // architecture-local declaration, if the declaration encloses it.
    const auto declaration_distance_from_instance = [&](
                                                        const semantic::ScopeId declaration_scope)
        -> std::optional<std::size_t> {
        const auto* declared_scope = find_scope(declaration_scope);
        if (declared_scope == nullptr) {
            return std::nullopt;
        }
        if (declared_scope->unit != architecture.id) {
            return std::size_t { };
        }
        auto scope = std::optional<semantic::ScopeId> { instance_scope };
        for (std::size_t depth { };
            scope && depth <= scopes.size(); ++depth) {
            if (*scope == declaration_scope) {
                return depth;
            }
            const auto* current = find_scope(*scope);
            scope = current != nullptr ? current->parent : std::nullopt;
        }
        return std::nullopt;
    };
    const auto associated_entity = [&](const semantic::vhdl::Unit& owner) {
        return owner.kind == semantic::vhdl::UnitKind::entity
            && library_equal(owner.library, architecture.library)
            && name_equal(owner.name, architecture.primary_name);
    };
    const auto effective_library = [&](const std::string_view library,
                                        const std::string_view owner_library) {
        return name_equal(library, "work") ? owner_library : library;
    };
    const auto selected_package_visible = [&](
                                                const semantic::vhdl::Unit& package) {
        if (selected_package.empty()
            || package.kind != semantic::vhdl::UnitKind::package
            || !name_equal(package.name, selected_package)) {
            return false;
        }
        if (!selected_library.empty()) {
            // `lib.pkg.component` needs `lib` visible as a library name.
            return library_equal(effective_library(
                                     selected_library, architecture.library),
                       package.library)
                && semantic::CompiledDesignResolver { *compiled_,
                       architecture.id, &working_specialization }
                       .vhdl_library_name_visible(selected_library, { });
        }

        std::unordered_set<std::uint32_t> visited_contexts;
        const auto visit = [&](const auto& self,
                               const semantic::vhdl::Unit& owner) -> bool {
            for (const auto& item : owner.context) {
                if (item.kind == semantic::vhdl::ContextKind::use_clause) {
                    for (const auto& selected : item.selected_names) {
                        const auto parts = vhdl_configuration_detail::
                            configuration_name_parts(
                                selected.text());
                        if (parts.empty() || parts.size() > 2U) {
                            continue;
                        }
                        const auto package_library = parts.size() == 2U
                            ? effective_library(parts.front(), owner.library)
                            : std::string_view { owner.library };
                        const auto package_name = parts.back();
                        if (library_equal(package_library, package.library)
                            && name_equal(package_name, package.name)) {
                            return true;
                        }
                    }
                    continue;
                }
                if (item.kind
                    != semantic::vhdl::ContextKind::context_reference) {
                    continue;
                }
                for (const auto& selected : item.selected_names) {
                    const auto parts = vhdl_configuration_detail::
                        configuration_name_parts(
                            selected.text());
                    if (parts.empty()) {
                        continue;
                    }
                    const auto context_library = parts.size() >= 2U
                        ? effective_library(
                              parts[parts.size() - 2U], owner.library)
                        : std::string_view { owner.library };
                    // BD2 E1 R2: superset by name ignoring case, old
                    // predicate unchanged, table order.
                    const auto candidate_units = compiled_->vhdl_units();
                    if (semantic::detail::verify_lookup_shadow()) {
                        // BD2 E2 shadow (verify only): the 2ca63ec8 walk
                        // over every unit (before the visited-set insert,
                        // which only the live loop below performs).
                        const auto passes
                            = [&](const semantic::vhdl::Unit& candidate) {
                                  return candidate.kind
                                      == semantic::vhdl::UnitKind::context
                                      && library_equal(candidate.library,
                                          context_library)
                                      && name_equal(
                                          candidate.name, parts.back());
                              };
                        std::vector<std::size_t> old_contexts;
                        for (std::size_t position { };
                             position < candidate_units.size(); ++position) {
                            if (passes(candidate_units[position])) {
                                old_contexts.push_back(position);
                            }
                        }
                        std::vector<std::size_t> new_contexts;
                        for (const auto position :
                            compiled_->vhdl_units_named_ignoring_case(
                                parts.back())) {
                            if (passes(candidate_units[position])) {
                                new_contexts.push_back(position);
                            }
                        }
                        if (old_contexts != new_contexts) {
                            semantic::detail::lookup_shadow_mismatch(
                                "hierarchy_vhdl_associations.cpp:collect_"
                                "visible_compiled_vhdl_components: context "
                                "units of a context reference");
                        }
                    }
                    for (const auto candidate_position :
                        compiled_->vhdl_units_named_ignoring_case(
                            parts.back())) {
                        const auto& candidate
                            = candidate_units[candidate_position];
                        if (candidate.kind
                                != semantic::vhdl::UnitKind::context
                            || !library_equal(
                                candidate.library, context_library)
                            || !name_equal(candidate.name, parts.back())
                            || !visited_contexts.insert(
                                candidate.id.value()).second) {
                            continue;
                        }
                        if (self(self, candidate)) {
                            return true;
                        }
                    }
                }
            }
            return false;
        };
        return visit(visit, architecture);
    };

    const auto package_component_visible = [&](const semantic::vhdl::Unit& owner) {
        if (!selected_package.empty()) {
            return selected_package_visible(owner);
        }
        return semantic::CompiledDesignResolver {
            *compiled_, architecture.id, &working_specialization }
            .vhdl_package_member_visible(architecture, owner, simple_target);
    };

    // A component declaration hides homographs in enclosing declarative
    // regions, and a directly visible one hides use-visible package
    // components (IEEE 1076-2008 12.3, 12.4). Lower ranks are nearer.
    std::vector<std::size_t> ranks;
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 walk over every
        // declaration, compared with the indexed candidates under the same
        // predicate (the declarations the loop below goes on to examine).
        std::vector<const semantic::vhdl::Declaration*> old_components;
        for (const auto& declaration : compiled_->vhdl_hir.declarations()) {
            if (declaration.component
                && name_equal(declaration.name, simple_target)) {
                old_components.push_back(&declaration);
            }
        }
        std::vector<const semantic::vhdl::Declaration*> new_components;
        for (const auto declaration_id :
            compiled_->vhdl_declarations_named(simple_target)) {
            const auto* declaration_record
                = compiled_->vhdl_hir.find_declaration(declaration_id);
            if (declaration_record != nullptr && declaration_record->component
                && name_equal(declaration_record->name, simple_target)) {
                new_components.push_back(declaration_record);
            }
        }
        if (old_components != new_components) {
            semantic::detail::lookup_shadow_mismatch(
                "hierarchy_vhdl_associations.cpp:collect_visible_compiled_"
                "vhdl_components: component declarations by name");
        }
    }
    // BD2 E1 R2: the declarations that can match `simple_target` (a superset
    // under 15.4), in table order; the old predicate is applied unchanged.
    for (const auto declaration_id :
        compiled_->vhdl_declarations_named(simple_target)) {
        const auto* declaration_record
            = compiled_->vhdl_hir.find_declaration(declaration_id);
        if (declaration_record == nullptr) {
            continue;
        }
        const auto& declaration = *declaration_record;
        if (!declaration.component
            || !name_equal(declaration.name, simple_target)) {
            continue;
        }
        const auto* scope = find_scope(declaration.scope);
        if (scope == nullptr) {
            continue;
        }
        const auto* unit = semantic::find_by_id(units, scope->unit);
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find over the units.
            const auto old_unit
                = std::ranges::find(units, scope->unit, &semantic::Unit::id);
            const semantic::Unit* const old_pointer
                = old_unit == units.end() ? nullptr : &*old_unit;
            if (old_pointer != unit) {
                semantic::detail::lookup_shadow_mismatch(
                    "hierarchy_vhdl_associations.cpp:collect_visible_compiled_"
                    "vhdl_components: unit of a component's scope");
            }
        }
        if (unit == nullptr) {
            continue;
        }
        const auto owner_unit = compiled_->find_unit(unit->id);
        const auto* owner = owner_unit ? owner_unit->vhdl : nullptr;
        if (!selected_package.empty()
            && (owner == nullptr
                || owner->kind != semantic::vhdl::UnitKind::package
                || !name_equal(owner->name, selected_package)
                || (!selected_library.empty()
                    && !library_equal(
                        owner->library,
                        effective_library(selected_library, architecture.library))))) {
            continue;
        }
        const auto distance = owner != nullptr && owner->id == architecture.id
            ? declaration_distance_from_instance(declaration.scope)
            : std::nullopt;
        if (owner == nullptr
            || (owner->id == architecture.id && !distance)
            || (owner->id != architecture.id
                && !associated_entity(*owner)
                && !package_component_visible(*owner))) {
            continue;
        }
        if (std::ranges::find(visible_components, &declaration)
            == visible_components.end()) {
            visible_components.push_back(&declaration);
            ranks.push_back(distance ? *distance
                    : associated_entity(*owner)
                    ? scopes.size() + 1U
                    : scopes.size() + 2U);
        }
    }
    if (!ranks.empty()) {
        const auto nearest = std::ranges::min(ranks);
        std::vector<const semantic::vhdl::Declaration*> hidden_removed;
        for (std::size_t index { }; index < ranks.size(); ++index) {
            if (ranks[index] == nearest) {
                hidden_removed.push_back(visible_components[index]);
            }
        }
        visible_components = std::move(hidden_removed);
    }
    return visible_components;
}

std::vector<semantic::SourceSpanId>
HierarchyBuilder::prepare_compiled_vhdl_component_associations(
    const semantic::vhdl::Instance& record,
    const semantic::vhdl::ComponentConfiguration* const selected_rule,
    const semantic::vhdl::Declaration* const component,
    const semantic::vhdl::Unit* const target_entity,
    semantic::vhdl::Instance& effective_instance,
    std::vector<const semantic::vhdl::Association*>* const
        binding_formal_conversions)
{
    if (selected_rule != nullptr && component != nullptr
        && component->component) {
        effective_instance.generic_map
            = compose_compiled_vhdl_associations(
                *compiled_, record.generic_map,
                selected_rule->binding.generic_map,
                component->component->generics, nullptr);
        effective_instance.port_map
            = compose_compiled_vhdl_associations(
                *compiled_, record.port_map,
                selected_rule->binding.port_map,
                component->component->ports,
                binding_formal_conversions);
    }

    std::vector<semantic::SourceSpanId> missing_generic_default_sources;
    const auto remap_surface = [&](
                                   std::vector<semantic::vhdl::Association>& associations,
                                   const bool ports) {
        if (component == nullptr || !component->component
            || target_entity == nullptr) {
            return;
        }
        const auto& component_formals = ports
            ? component->component->ports
            : component->component->generics;
        std::vector<semantic::DeclarationId> target_formals;
        for (const auto declaration_id : target_entity->declarations) {
            const auto declaration
                = compiled_->find_declaration(declaration_id);
            if (!declaration || declaration->vhdl == nullptr) {
                continue;
            }
            const auto form = declaration->vhdl->form;
            if ((ports
                    && form == semantic::vhdl::DeclarationForm::port)
                || (!ports
                    && (form
                            == semantic::vhdl::DeclarationForm::
                                generic_constant
                        || form
                            == semantic::vhdl::DeclarationForm::generic_type
                        || form
                            == semantic::vhdl::DeclarationForm::
                                generic_function
                        || form
                            == semantic::vhdl::DeclarationForm::
                                generic_procedure
                        || form
                            == semantic::vhdl::DeclarationForm::
                                generic_package))) {
                target_formals.push_back(declaration_id);
            }
        }
        // A binding indication's own map associates the entity's formals
        // directly (IEEE 1076-2008 7.3.2.2): its formals are not component
        // ports and the component's defaults do not apply.
        const bool binding_map = selected_rule != nullptr
            && !(ports ? selected_rule->binding.port_map
                       : selected_rule->binding.generic_map)
                    .empty();
        const auto target_named = [&](const semantic::vhdl::Name& name) {
            return std::ranges::find_if(
                target_formals, [&](const auto formal_id) {
                    const auto formal = compiled_->find_declaration(formal_id);
                    return formal && formal->vhdl != nullptr
                        && compiled_vhdl_formal_denotes(
                            name, formal_id, formal->vhdl->name);
                });
        };
        // Default binding pairs each local with the entity formal of the
        // same simple name (IEEE 1076-2008 7.3.3); profiles whose names
        // differ pair by position.
        std::vector<std::size_t> target_of(component_formals.size());
        bool by_name = !binding_map;
        for (std::size_t index { };
            by_name && index < component_formals.size(); ++index) {
            const auto component_formal = compiled_->find_declaration(
                component_formals[index]);
            const auto found = component_formal
                    && component_formal->vhdl != nullptr
                ? std::ranges::find_if(target_formals,
                      [&](const auto formal_id) {
                          const auto formal
                              = compiled_->find_declaration(formal_id);
                          return formal && formal->vhdl != nullptr
                              && vhdl_configuration_detail::
                                  configuration_name_equal(
                                      formal->vhdl->name,
                                      component_formal->vhdl->name);
                      })
                : target_formals.end();
            by_name = found != target_formals.end();
            target_of[index] = static_cast<std::size_t>(
                std::distance(target_formals.begin(), found));
        }
        for (std::size_t index { }; !by_name && index < target_of.size();
            ++index) {
            target_of[index] = index;
        }
        std::size_t positional { };
        std::vector<bool> mapped(component_formals.size());
        for (auto& association : associations) {
            std::size_t index = component_formals.size();
            if (association.formal && binding_map
                && target_named(*association.formal)
                    != target_formals.end()) {
                continue;
            }
            if (association.formal) {
                const auto found = std::ranges::find_if(
                    component_formals,
                    [&](const auto formal_id) {
                        const auto formal
                            = compiled_->find_declaration(formal_id);
                        return formal && formal->vhdl != nullptr
                            && compiled_vhdl_formal_denotes(
                                *association.formal, formal_id,
                                formal->vhdl->name);
                    });
                if (found != component_formals.end()) {
                    index = static_cast<std::size_t>(
                        std::distance(component_formals.begin(), found));
                } else {
                    const auto target_found
                        = target_named(*association.formal);
                    if (target_found != target_formals.end()) {
                        index = static_cast<std::size_t>(
                            std::distance(target_formals.begin(), target_found));
                        if (index < mapped.size()) {
                            mapped[index] = true;
                        }
                        continue;
                    }
                }
            } else {
                index = positional++;
            }
            if (index >= component_formals.size()
                || target_of[index] >= target_formals.size()) {
                continue;
            }
            mapped[index] = true;
            if (!ports
                && (association.kind
                        == semantic::vhdl::AssociationKind::open
                    || association.kind
                        == semantic::vhdl::AssociationKind::default_box)
                && index < component_formals.size()) {
                const auto component_formal = compiled_->find_declaration(
                    component_formals[index]);
                if (component_formal && component_formal->vhdl != nullptr
                    && component_formal->vhdl->initializer) {
                    association.kind
                        = semantic::vhdl::AssociationKind::expression;
                    association.expression
                        = component_formal->vhdl->initializer;
                } else if (association.kind
                    == semantic::vhdl::AssociationKind::default_box) {
                    missing_generic_default_sources.push_back(
                        association.source);
                }
            }
            const auto target = compiled_->find_declaration(
                target_formals[target_of[index]]);
            if (!target || target->vhdl == nullptr) {
                continue;
            }
            association.formal = semantic::vhdl::Name {
                target->vhdl->name,
                target->vhdl->name,
                association.source,
                target_formals[target_of[index]],
                { }
            };
        }
        for (std::size_t index { };
            !binding_map && index < component_formals.size();
            ++index) {
            if (mapped[index] || target_of[index] >= target_formals.size()) {
                continue;
            }
            const auto component_formal = compiled_->find_declaration(
                component_formals[index]);
            const auto target = compiled_->find_declaration(
                target_formals[target_of[index]]);
            if (!component_formal || component_formal->vhdl == nullptr
                || !component_formal->vhdl->initializer
                || !target || target->vhdl == nullptr) {
                continue;
            }
            associations.push_back(
                semantic::vhdl::Association {
                    semantic::vhdl::Name {
                        target->vhdl->name,
                        target->vhdl->name,
                        component_formal->vhdl->source,
                        target_formals[target_of[index]],
                        { },
                    },
                    semantic::vhdl::AssociationKind::expression,
                    component_formal->vhdl->initializer,
                    std::nullopt,
                    component_formal->vhdl->source,
                    false,
                    { },
                });
        }
    };
    remap_surface(effective_instance.generic_map, false);
    remap_surface(effective_instance.port_map, true);
    return missing_generic_default_sources;
}

HierarchyBuilder::VhdlDeclarationSignals
HierarchyBuilder::compiled_vhdl_component_port_signals(
    CompiledVhdlLocalPortContext context, bool& failed)
{
    // The implied block of a component instance bound with a port map has
    // the component's local ports, each the instance's actual for it (IEEE
    // 1076-2019 14.5.4, 11.8.2): a local whose actual is a signal name is
    // that signal; one whose actual is an expression or a part of a signal
    // gets a signal of the implied block (`<instance>.$local_<port>`),
    // connected to the actual by the same adapters an entity port's
    // expression actual has (6.5.6.3). The binding map's conversions, which
    // name the locals, read and drive these signals through this map.
    const auto& record = context.record;
    const auto& component = context.component;
    const auto& working_specialization = context.working_specialization;
    const auto& working_signals = context.working_signals;
    failed = false;
    VhdlDeclarationSignals signals;
    if (!component.component) {
        return signals;
    }
    const auto& ports = component.component->ports;
    const std::unordered_set<std::uint32_t> no_defaults;
    std::vector<const semantic::vhdl::Association*> positional;
    for (const auto& association : record.port_map) {
        if (!association.formal) {
            positional.push_back(&association);
        }
    }
    for (std::size_t index = 0U; index < ports.size(); ++index) {
        const auto port = compiled_->find_declaration(ports[index]);
        if (!port || port->vhdl == nullptr) {
            continue;
        }
        const auto named = std::ranges::find_if(record.port_map,
            [&](const semantic::vhdl::Association& association) {
                return association.formal
                    && compiled_vhdl_formal_denotes(*association.formal,
                        ports[index], port->vhdl->name);
            });
        const auto* const association = named != record.port_map.end()
            ? &*named
            : index < positional.size() ? positional[index]
                                        : nullptr;
        if (association == nullptr
            || association->kind != semantic::vhdl::AssociationKind::expression
            || !association->expression) {
            continue;
        }
        const auto actual = working_specialization.find_expression(
            *association->expression);
        if (!actual || actual->vhdl == nullptr) {
            continue;
        }
        if (actual->vhdl->kind != semantic::vhdl::ExpressionKind::name) {
            semantic::SpecializedHirAssociationBinding binding;
            binding.formal = ports[index];
            binding.kind = semantic::SpecializedHirAssociationKind::expression;
            binding.expression = association->expression;
            binding.source = association->source;
            auto local = materialize_compiled_vhdl_port_actual(binding,
                &*actual, *port->vhdl, working_specialization,
                working_specialization,
                compiled_port_direction(port->vhdl->direction),
                context.child_path, context.working_path,
                context.architecture, no_defaults, working_signals,
                context.working_read_only_signals, context.string_objects,
                context.read_only_strings, context.container_objects,
                context.read_only_containers, context.specialization_id,
                context.concurrent_order, nullptr,
                support::GeneratedObjectOrigin::local_signal);
            if (!local) {
                failed = true;
                return signals;
            }
            signals.emplace(ports[index].value(), local->signal);
            continue;
        }
        auto name = std::string { actual->vhdl->referenced_name
                ? actual->vhdl->referenced_name->text()
                : std::string_view { actual->vhdl->text } };
        if (actual->vhdl->referenced_name
            && actual->vhdl->referenced_name->selected) {
            const auto declaration = working_specialization.find_declaration(
                *actual->vhdl->referenced_name->selected);
            if (declaration && declaration->vhdl != nullptr) {
                name = declaration->vhdl->name;
            }
        }
        const auto signal = working_signals.find(name);
        if (signal != working_signals.end()
            && signal->second < design_.signals_.size()) {
            signals.emplace(ports[index].value(), signal->second);
        }
    }
    return signals;
}

bool HierarchyBuilder::check_compiled_vhdl_instance_formals(
    const semantic::vhdl::Instance& record,
    const semantic::vhdl::Declaration& component)
{
    if (!component.component) {
        return true;
    }
    bool complete = true;
    const auto check = [&](const std::span<const semantic::vhdl::Association>
                               associations,
                           const std::span<const semantic::DeclarationId>
                               locals,
                           const std::string_view kind) {
        for (const auto& association : associations) {
            if (!association.formal) {
                continue;
            }
            // A formal is a local, a slice or element of one, or a
            // conversion of one (`f(x)`): one of its identifiers names it.
            const std::string_view spelling = association.formal->spelling;
            bool local { };
            if (association.formal->analyzed && association.formal->selected) {
                // The declaration name analysis stored for the formal.
                const auto stored = *association.formal->selected;
                local = std::ranges::find(locals, stored) != locals.end();
            }
            // BD2 E3/E6: non-analyzed units (a formal without an analysis
            // result is read by its spelling; a selection the link-time
            // resolution left there is not the formal's).
            for (std::size_t begin { };
                 !association.formal->analyzed && begin < spelling.size()
                 && !local;) {
                const auto is_part = [&](const char c) {
                    return std::isalnum(static_cast<unsigned char>(c)) != 0
                        || c == '_' || c == '\\';
                };
                if (!is_part(spelling[begin])) {
                    ++begin;
                    continue;
                }
                auto end = begin;
                while (end < spelling.size() && is_part(spelling[end])) {
                    ++end;
                }
                const auto word = spelling.substr(begin, end - begin);
                local = std::ranges::any_of(locals,
                    [&](const semantic::DeclarationId id) {
                        const auto declaration = compiled_->find_declaration(id);
                        return declaration && declaration->vhdl != nullptr
                            && support::same_vhdl_identifier(
                                word, declaration->vhdl->name);
                    });
                begin = end;
            }
            if (local) {
                continue;
            }
            report("FSIM-ELAB-VHCOMP-008",
                std::string { "formal '" } + std::string { spelling }
                    + "' of the " + std::string { kind } + " map of '"
                    + record.name + "' is not a local " + std::string { kind }
                    + " of component '" + component.name + "'",
                compiled_source_span(*compiled_,
                    association.source.valid() ? association.source
                                               : record.source));
            complete = false;
        }
    };
    check(record.generic_map, component.component->generics, "generic");
    check(record.port_map, component.component->ports, "port");
    return complete;
}

bool HierarchyBuilder::check_compiled_vhdl_binding_local_ports(
    const semantic::vhdl::Instance& record,
    const semantic::vhdl::ComponentConfiguration& rule,
    const semantic::vhdl::Declaration& component)
{
    // Every local port of the component instances a binding indication's
    // port map applies to is associated as an actual with at least one
    // formal, as the whole local port or a slice of it (IEEE 1076-2019
    // 6.5.7.3); name analysis bound the names of the locals (12.3 k, l),
    // so a local port no actual part names is the error.
    if (!component.component || rule.binding.port_map.empty()) {
        return true;
    }
    // Locals are matched by name, as the port associations are: the linker
    // may select the same-named port of another declaration of the
    // component.
    std::vector<std::string> named;
    const auto visit = [&](const auto& self, const semantic::ExpressionId id)
        -> void {
        const auto expression = compiled_->find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return;
        }
        if (expression->vhdl->kind == semantic::vhdl::ExpressionKind::name) {
            auto name = std::string { expression->vhdl->referenced_name
                    ? expression->vhdl->referenced_name->text()
                    : std::string_view { expression->vhdl->text } };
            if (expression->vhdl->referenced_name
                && expression->vhdl->referenced_name->selected) {
                const auto declaration = compiled_->find_declaration(
                    *expression->vhdl->referenced_name->selected);
                if (declaration && declaration->vhdl != nullptr) {
                    name = declaration->vhdl->name;
                }
            }
            named.push_back(std::move(name));
        }
        for (const auto operand : expression->vhdl->operands) {
            support::with_stack([&] { self(self, operand); });
        }
        for (const auto& element : expression->vhdl->associations) {
            support::with_stack([&] { self(self, element.value); });
        }
    };
    for (const auto& association : rule.binding.port_map) {
        if (association.kind == semantic::vhdl::AssociationKind::expression
            && association.expression) {
            visit(visit, *association.expression);
        }
    }
    bool complete = true;
    for (const auto port_id : component.component->ports) {
        const auto port = compiled_->find_declaration(port_id);
        if (!port || port->vhdl == nullptr
            || std::ranges::any_of(named, [&](const std::string& name) {
                   return support::same_vhdl_identifier(name, port->vhdl->name);
               })) {
            continue;
        }
        report("FSIM-ELAB-VHCOMP-017",
            "local port '" + port->vhdl->name + "' of component '"
                + component.name + "' instantiated as '" + record.name
                + "' is not associated as an actual in the binding "
                  "indication's port map",
            compiled_source_span(*compiled_,
                rule.binding.source.valid() ? rule.binding.source
                                            : record.source));
        complete = false;
    }
    return complete;
}

}
