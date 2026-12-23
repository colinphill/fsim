// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "hierarchy_builder_internal.hpp"
#include "hierarchy_sv_constant_evaluator.hpp"
#include "hierarchy_sv_parameters_internal.hpp"
#include "hierarchy_sv_ports_internal.hpp"
#include "hierarchy_sv_type_layout_internal.hpp"
#include "lowerer_internal.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace fsim::elaboration::hierarchy_sv_ports_detail {

PortActualResult normalize_port_actual(
    const semantic::SpecializedHirAssociationBinding& binding,
    const semantic::sv::Declaration& formal,
    const semantic::SpecializedHirUnit& specialization,
    const std::string_view child_path)
{
    if (binding.kind == semantic::SpecializedHirAssociationKind::open
        || (binding.kind
                == semantic::SpecializedHirAssociationKind::default_value
            && !binding.actual_declaration)) {
        return { PortActualStatus::unconnected, { }, std::nullopt };
    }

    const auto fatal = [](std::string message) {
        return PortActualResult {
            PortActualStatus::fatal,
            { },
            PortActualDiagnostic {
                "FSIM-ELAB-HIR-001", std::move(message) },
        };
    };
    if (binding.kind
        != semantic::SpecializedHirAssociationKind::expression) {
        return fatal(
            "compiled port '" + formal.name
            + "' requires a simple signal-name actual");
    }

    std::string actual_name;
    if (binding.expression) {
        const auto expression
            = specialization.find_expression(*binding.expression);
        if (!expression || expression->systemverilog == nullptr) {
            return fatal(
                "compiled port '" + formal.name
                + "' requires a simple signal-name actual");
        }
        const auto& actual_expression = *expression->systemverilog;
        const bool interface_formal = !formal.interface_type.empty()
            || (formal.type
                && formal.type->target.spelling == "interface");
        // An element of a multidimensional interface array, `ifc[i][j]`,
        // named by its constant index chain (IEEE 1800-2017 23.3.3.5).
        std::function<std::optional<std::string>(semantic::ExpressionId)>
            element_name;
        element_name = [&](const semantic::ExpressionId id)
            -> std::optional<std::string> {
            const auto element = specialization.find_expression(id);
            if (!element || element->systemverilog == nullptr) {
                return std::nullopt;
            }
            const auto& source = *element->systemverilog;
            if (source.kind != semantic::sv::ExpressionKind::index) {
                return source.text;
            }
            if (source.operands.size() != 2U) {
                return std::nullopt;
            }
            auto base = element_name(source.operands.front());
            const auto index = specialization.evaluate_integral_expression(
                source.operands.back());
            if (!base || !index) {
                return std::nullopt;
            }
            return *base + "[" + std::to_string(*index) + "]";
        };
        if (actual_expression.kind
            == semantic::sv::ExpressionKind::name) {
            actual_name = actual_expression.text;
        } else if (interface_formal
            && actual_expression.kind
                == semantic::sv::ExpressionKind::index
            && actual_expression.operands.size() == 2U) {
            const auto base = element_name(actual_expression.operands.front());
            const auto index = specialization.evaluate_integral_expression(
                actual_expression.operands.back());
            if (base && index) {
                actual_name = *base + "[" + std::to_string(*index) + "]";
                // `ifc[i].mp` selects a modport of the element; the
                // instance is the element (IEEE 1800-2017 25.5.3).
                semantic::sv::verify_index_members(
                    actual_expression, "interface port element member");
                for (const auto& member : actual_expression.index_members) {
                    actual_name += "." + member.name.spelling;
                }
            }
        }
        // A slice of an interface instance array, `ifc[3:2]` or
        // `ifc[b +: w]`, connects its elements in order from the left
        // (IEEE 1800-2017 23.3.3.5, 7.4.6).
        if (actual_name.empty() && interface_formal
            && actual_expression.kind == semantic::sv::ExpressionKind::slice
            && (actual_expression.text == ":"
                || actual_expression.text == "+:"
                || actual_expression.text == "-:")
            && actual_expression.operands.size() == 3U) {
            const auto base = element_name(actual_expression.operands.front());
            const auto left = specialization.evaluate_integral_expression(
                actual_expression.operands[1]);
            const auto right = specialization.evaluate_integral_expression(
                actual_expression.operands[2]);
            if (base && left && right) {
                actual_name = *base + "["
                    + std::to_string(*left) + actual_expression.text
                    + std::to_string(*right) + "]";
            }
        }
        // `ifc[i].mp`: a modport of an interface array element (25.5).
        if (actual_name.empty() && interface_formal
            && actual_expression.kind == semantic::sv::ExpressionKind::call
            && actual_expression.marker
                == support::ExpressionMarker::sv_select
            && actual_expression.operands.size() == 1U) {
            const auto element = specialization.find_expression(
                actual_expression.operands.front());
            if (element && element->systemverilog != nullptr
                && element->systemverilog->kind
                    == semantic::sv::ExpressionKind::index
                && element->systemverilog->operands.size() == 2U) {
                const auto base = specialization.find_expression(
                    element->systemverilog->operands.front());
                const auto index = specialization.evaluate_integral_expression(
                    element->systemverilog->operands.back());
                if (base && base->systemverilog != nullptr && index) {
                    actual_name = base->systemverilog->text + "["
                        + std::to_string(*index) + "]."
                        + actual_expression.marker_argument;
                }
            }
        }
        if (actual_name.empty() && interface_formal) {
            return {
                PortActualStatus::invalid_child_port,
                { },
                PortActualDiagnostic {
                    "FSIM-ELAB-SVIFACE-001",
                    "interface port '" + std::string { child_path } + "."
                        + formal.name
                        + "' requires a whole interface-instance actual",
                },
            };
        }
        if (actual_expression.kind
                == semantic::sv::ExpressionKind::name
            && actual_expression.referenced_name
            && actual_expression.referenced_name->selected) {
            const auto declaration = specialization.find_declaration(
                *actual_expression.referenced_name->selected);
            if (declaration && declaration->systemverilog != nullptr) {
                actual_name = declaration->systemverilog->name;
                if (interface_formal) {
                    // Retain selected nested-interface members after the
                    // declaration chosen for the root name. An escaped root
                    // keeps the full written path because its identifier can
                    // contain the same punctuation as a path separator.
                    const auto suffix_start
                        = actual_expression.text.find_first_of(".[");
                    const auto escaped_start
                        = actual_expression.text.find('\\');
                    if (escaped_start != std::string::npos
                        && (suffix_start == std::string::npos
                            || escaped_start < suffix_start)) {
                        actual_name = actual_expression.text;
                    } else if (suffix_start != std::string::npos) {
                        actual_name += actual_expression.text.substr(
                            suffix_start);
                    }
                }
            }
        }
    } else if (binding.actual_declaration) {
        const auto declaration = specialization.find_declaration(
            *binding.actual_declaration);
        if (!declaration || declaration->systemverilog == nullptr) {
            return fatal(
                "compiled port '" + formal.name
                + "' references an unavailable wildcard declaration actual");
        }
        using ActualForm = semantic::sv::DeclarationForm;
        const auto actual_form = declaration->systemverilog->form;
        if (actual_form != ActualForm::port
            && actual_form != ActualForm::net
            && actual_form != ActualForm::variable) {
            return fatal(
                "compiled port '" + formal.name
                + "' requires a simple signal-name actual");
        }
        actual_name = declaration->systemverilog->name;
    } else if (binding.wildcard) {
        // A `.*` interface port: the interface instance of the formal's
        // own name (23.3.2.4), found by occurrence; the name is the text
        // the verify walk reads.
        actual_name = formal.name;
    } else {
        return fatal(
            "compiled port '" + formal.name
            + "' requires a simple signal-name actual");
    }

    return { PortActualStatus::ready, std::move(actual_name), std::nullopt };
}

} // namespace fsim::elaboration::hierarchy_sv_ports_detail

namespace fsim::elaboration {
using namespace runtime::simir;
using namespace elaboration_detail;
using namespace hierarchy_sv_parameters_detail;

namespace {

    std::string_view explicit_systemverilog_net_type(
        const semantic::sv::TypeReference& type) noexcept
    {
        auto* current = &type;
        while (true) {
            if (!current->systemverilog_net_type.empty()) {
                return current->systemverilog_net_type;
            }
            if (current->net_kind != support::SystemVerilogNetKind::none) {
                return std::string_view { current->target.spelling };
            }
            if (current->container_element_types.size() != 1U) {
                return { };
            }
            current = &current->container_element_types.front();
        }
    }

} // namespace

bool hierarchy_sv_ports_detail::is_simple_variable_output_port(
    const semantic::sv::Declaration& declaration,
    const semantic::sv::TypeReference& effective_type) noexcept
{
    if (!declaration.type
        || declaration.type->value_form
            != semantic::sv::TypeForm::packed_integral
        || effective_type.value_form
            != semantic::sv::TypeForm::packed_integral
        || declaration.type->virtual_interface
        || effective_type.virtual_interface
        || declaration.type->container_form
        || effective_type.container_form
        || !declaration.type->unpacked_dimensions.empty()
        || !effective_type.unpacked_dimensions.empty()
        || !declaration.type->systemverilog_resolution_function.empty()
        || !effective_type.systemverilog_resolution_function.empty()
        || !explicit_systemverilog_net_type(*declaration.type).empty()
        || !explicit_systemverilog_net_type(effective_type).empty()) {
        return false;
    }
    return frontend::systemverilog_scalar_kind(declaration.type->builtin)
            == frontend::SystemVerilogScalarKind::None
        && frontend::systemverilog_scalar_kind(effective_type.builtin)
            == frontend::SystemVerilogScalarKind::None;
}

std::optional<OccurrenceId> HierarchyBuilder::bound_interface_port_occurrence(
    const OccurrenceId holder, const semantic::DeclarationId formal,
    const std::vector<std::int64_t>& element) const
{
    const auto& instance = design_.occurrences_.at(holder);
    if (instance.kind != OccurrenceKind::instance || !instance.parent) {
        return std::nullopt;
    }
    const InterfacePortKey key { OccurrenceChildKey { *instance.parent,
                                     OccurrenceKind::instance,
                                     instance.instance.value(),
                                     instance.indices },
        formal };
    std::optional<std::uint64_t> bound;
    if (element.empty()) {
        if (const auto handle = design_.interface_port_handles_.find(key);
            handle != design_.interface_port_handles_.end()) {
            bound = handle->second;
        }
    } else if (const auto handle
               = occurrence_interface_tables_.port_element_handles.find(
                   InterfacePortElementKey { key, element });
               handle
               != occurrence_interface_tables_.port_element_handles.end()) {
        bound = handle->second;
    }
    if (!bound) {
        return std::nullopt;
    }
    const auto actual = design_.interface_handle_occurrences_.find(*bound);
    return actual == design_.interface_handle_occurrences_.end()
        ? std::nullopt
        : std::optional { actual->second };
}

std::optional<OccurrenceId> HierarchyBuilder::systemverilog_prefix_occurrence(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::HierarchicalName& reference, const std::size_t count,
    const OccurrenceId base) const
{
    std::vector<std::vector<std::int64_t>> indices(reference.components.size());
    for (std::size_t position { }; position < reference.components.size();
         ++position) {
        for (const auto index : reference.components[position].indices) {
            const auto value = specialization.evaluate_integral_expression(index);
            if (!value) {
                return std::nullopt;
            }
            indices[position].push_back(*value);
        }
    }
    return hierarchical_prefix_occurrence(design_.occurrences_, base,
        reference, count, indices,
        [&](const OccurrenceId holder, const semantic::DeclarationId formal,
            const std::vector<std::int64_t>& element) {
            return bound_interface_port_occurrence(holder, formal, element);
        },
        [&](const OccurrenceId occurrence, const std::string_view spelling)
            -> std::optional<semantic::DeclarationId> {
            const auto declarations
                = compiled_->systemverilog_declarations_named_in_scope(
                    design_.occurrences_.at(occurrence).scope, spelling);
            if (declarations) {
                for (const auto id : *declarations) {
                    const auto declaration = compiled_->find_declaration(id);
                    if (declaration && declaration->systemverilog != nullptr
                        && declaration->systemverilog->form
                            == semantic::sv::DeclarationForm::port
                        && !declaration->systemverilog->interface_type
                                .empty()) {
                        return id;
                    }
                }
            }
            return std::nullopt;
        });
}

std::optional<SignalId> HierarchyBuilder::systemverilog_named_signal(
    const semantic::SpecializedHirUnit& specialization,
    const std::optional<semantic::ExpressionId> expression,
    const SignalMap& working, const std::optional<OccurrenceId> base,
    const std::string_view name, const char* const site,
    const std::optional<semantic::DeclarationId> associated) const
{
    const auto record = expression ? specialization.find_expression(*expression)
                                   : std::nullopt;
    const auto* const node = record ? record->systemverilog : nullptr;
    if (node != nullptr && node->hierarchical
        && node->hierarchical->components.size() >= 2U) {
        // `u.x`, `bus.data`, `g[1].v`: the declaration named last in the
        // occurrence the components before it reach.
        const auto& reference = *node->hierarchical;
        std::optional<SignalId> keyed;
        const auto prefix = base
            ? systemverilog_prefix_occurrence(specialization, reference,
                  reference.components.size() - 1U, *base)
            : std::nullopt;
        if (prefix) {
            const auto declarations
                = compiled_->systemverilog_declarations_named_in_scope(
                    design_.occurrences_.at(*prefix).scope,
                    reference.components.back().name.spelling);
            if (declarations && declarations->size() == 1U) {
                if (const auto* const found = find_occurrence_storage(
                        design_.occurrences_, design_.declaration_signals_,
                        prefix, declarations->front(), StorageRole::value)) {
                    keyed = *found;
                }
            }
        }
        if (semantic::lookup_verify_enabled() && !name.empty()) {
            const auto found = working.find(std::string { name });
            if (found != working.end() && found->second != keyed) {
                std::fprintf(stderr,
                    "%s: hierarchical '%.*s': keyed %d, name %u\n", site,
                    static_cast<int>(name.size()), name.data(),
                    keyed ? static_cast<int>(*keyed) : -1,
                    static_cast<unsigned>(found->second));
                semantic::lookup_mismatch(site);
            }
        }
        return keyed;
    }
    // A simple name by its selected declaration; a `.*` actual (IEEE
    // 1800-2023 23.3.2.4) or a bind instance's actual (23.11) by the
    // declaration the association's specialization resolved (gate BE H6).
    // Only a name denotes an object: a call or operator actual merely
    // references declarations (its callee), so it names no signal.
    const bool name_actual = node == nullptr
        || (node->kind == semantic::sv::ExpressionKind::name
            && !node->hierarchical);
    if (!name_actual) {
        return std::nullopt;
    }
    auto declaration = node != nullptr && node->referenced_name
        ? node->referenced_name->selected
        : std::nullopt;
    if (!declaration) {
        declaration = associated;
    }
    return bound_systemverilog_object(working, declaration, name, site);
}

std::optional<HierarchyBuilder::InterfaceActual>
HierarchyBuilder::interface_actual_occurrence(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression, const OccurrenceId base) const
{
    const auto record = specialization.find_expression(expression);
    if (!record || record->systemverilog == nullptr) {
        return std::nullopt;
    }
    const auto& node = *record->systemverilog;
    const auto& handles = occurrence_interface_tables_.handles;
    const auto interface_instance = [&](const std::optional<OccurrenceId> id)
        -> std::optional<OccurrenceId> {
        return id && handles.contains(id->value()) ? id : std::nullopt;
    };
    // `bus.mp`, `ifc[1].mp`: the modport of the instance its operand names.
    if (node.kind == semantic::sv::ExpressionKind::call
        && node.marker == support::ExpressionMarker::sv_select
        && node.operands.size() == 1U) {
        auto instance = interface_actual_occurrence(
            specialization, node.operands.front(), base);
        if (instance && instance->modport.empty()) {
            instance->modport = node.marker_argument;
            return instance;
        }
        return std::nullopt;
    }
    // A hierarchical name (`top.bus`, `g[1].bus`), or one whose last
    // component is a modport of the instance before it.
    if (node.hierarchical && node.hierarchical->components.size() >= 2U) {
        const auto& reference = *node.hierarchical;
        if (const auto whole = interface_instance(
                systemverilog_prefix_occurrence(specialization, reference,
                    reference.components.size(), base))) {
            return InterfaceActual { *whole, { }, { } };
        }
        if (reference.components.back().indices.empty()) {
            if (const auto instance = interface_instance(
                    systemverilog_prefix_occurrence(specialization,
                        reference, reference.components.size() - 1U, base))) {
                return InterfaceActual { *instance,
                    reference.components.back().name.spelling, { } };
            }
        }
        return std::nullopt;
    }
    // A simple name or an element of an instance array (`bus`, `ifc[1]`,
    // `ifc[1][0]`): an interface port of the instantiating instance, else
    // the instance of that name in the scope or an enclosing one (23.9).
    std::vector<std::int64_t> indices;
    auto name_id = expression;
    for (;;) {
        const auto part = specialization.find_expression(name_id);
        if (!part || part->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto& current = *part->systemverilog;
        if (current.kind == semantic::sv::ExpressionKind::name) {
            break;
        }
        if (current.kind != semantic::sv::ExpressionKind::index
            || current.operands.size() != 2U
            || semantic::sv::index_selects_members(current)) {
            return std::nullopt;
        }
        const auto index = specialization.evaluate_integral_expression(
            current.operands.back());
        if (!index) {
            return std::nullopt;
        }
        indices.insert(indices.begin(), *index);
        name_id = current.operands.front();
    }
    const auto name_record = specialization.find_expression(name_id);
    const auto& name = *name_record->systemverilog;
    return interface_actual_named(
        name.referenced_name ? name.referenced_name->selected : std::nullopt,
        support::systemverilog_symbol(
            name.referenced_name ? name.referenced_name->spelling : name.text),
        indices, base);
}

std::optional<HierarchyBuilder::InterfaceActual>
HierarchyBuilder::interface_actual_named(
    const std::optional<semantic::DeclarationId> selected,
    const support::SymbolId symbol, const std::vector<std::int64_t>& indices,
    const OccurrenceId base) const
{
    const auto& handles = occurrence_interface_tables_.handles;
    const auto interface_instance = [&](const std::optional<OccurrenceId> id)
        -> std::optional<OccurrenceId> {
        return id && handles.contains(id->value()) ? id : std::nullopt;
    };
    if (selected) {
        const auto declaration
            = compiled_->find_declaration(*selected);
        if (declaration && declaration->systemverilog != nullptr
            && declaration->systemverilog->form
                == semantic::sv::DeclarationForm::port) {
            // The instance the port of the module instance enclosing `base`
            // is bound to (25.5).
            for (std::optional<OccurrenceId> outer = base; outer;
                 outer = design_.occurrences_.at(*outer).parent) {
                if (design_.occurrences_.at(*outer).kind
                    == OccurrenceKind::generate_block) {
                    continue;
                }
                if (const auto bound = interface_instance(
                        bound_interface_port_occurrence(*outer,
                            *selected, indices))) {
                    const auto& instance = design_.occurrences_.at(*outer);
                    const auto view = interface_port_views_.find(
                        InterfacePortKey { OccurrenceChildKey {
                                               *instance.parent,
                                               OccurrenceKind::instance,
                                               instance.instance.value(),
                                               instance.indices },
                            *selected });
                    return InterfaceActual { *bound, { },
                        view == interface_port_views_.end() ? std::string { }
                                                            : view->second };
                }
                return std::nullopt;
            }
            return std::nullopt;
        }
    }
    // A name analysis bound is an instance of the enclosing design element
    // (through its generate blocks); an unbound one is searched upward
    // (23.9).
    const bool bound = selected.has_value();
    for (std::optional<OccurrenceId> outer = base; outer;
         outer = design_.occurrences_.at(*outer).parent) {
        if (const auto child = interface_instance(
                design_.occurrences_.named_child(*outer, symbol, indices))) {
            return InterfaceActual { *child, { }, { } };
        }
        if (bound
            && design_.occurrences_.at(*outer).kind
                != OccurrenceKind::generate_block) {
            break;
        }
    }
    return std::nullopt;
}

std::optional<std::vector<std::pair<std::vector<std::int64_t>, OccurrenceId>>>
HierarchyBuilder::interface_array_named_elements(
    const std::optional<semantic::DeclarationId> selected,
    const support::SymbolId symbol, const OccurrenceId base,
    std::string* const restriction) const
{
    std::vector<std::pair<std::vector<std::int64_t>, OccurrenceId>> elements;
    bool found { };
    const auto declaration
        = selected ? compiled_->find_declaration(*selected) : std::nullopt;
    if (declaration && declaration->systemverilog != nullptr
        && declaration->systemverilog->form
            == semantic::sv::DeclarationForm::port) {
        // An interface port array of the instance enclosing `base` (25.5).
        std::optional<OccurrenceId> holder = base;
        while (holder
            && design_.occurrences_.at(*holder).kind
                == OccurrenceKind::generate_block) {
            holder = design_.occurrences_.at(*holder).parent;
        }
        if (!holder) {
            return std::nullopt;
        }
        const auto& instance = design_.occurrences_.at(*holder);
        if (instance.kind != OccurrenceKind::instance || !instance.parent) {
            return std::nullopt;
        }
        const InterfacePortKey port_key { OccurrenceChildKey {
                                              *instance.parent,
                                              OccurrenceKind::instance,
                                              instance.instance.value(),
                                              instance.indices },
            *selected };
        const auto indices = interface_port_array_indices_.find(port_key);
        if (indices == interface_port_array_indices_.end()) {
            return std::nullopt;
        }
        if (const auto view = interface_port_views_.find(port_key);
            restriction != nullptr && view != interface_port_views_.end()) {
            *restriction = view->second;
        }
        for (const auto& element : indices->second) {
            const auto actual
                = bound_interface_port_occurrence(*holder, *selected, element);
            if (!actual) {
                return std::nullopt;
            }
            elements.emplace_back(element, *actual);
        }
        found = true;
    } else {
        // An instance array of the scope or, for a name analysis did not
        // bind, an enclosing one (23.9).
        for (std::optional<OccurrenceId> outer = base; outer;
             outer = design_.occurrences_.at(*outer).parent) {
            if (const auto array = interface_array_elements_.find(
                    OccurrenceNameKey { *outer, symbol, { } });
                array != interface_array_elements_.end()) {
                for (const auto element : array->second) {
                    elements.emplace_back(
                        design_.occurrences_.at(element).indices, element);
                }
                found = true;
                break;
            }
            if (selected
                && design_.occurrences_.at(*outer).kind
                    != OccurrenceKind::generate_block) {
                break;
            }
        }
    }
    if (!found) {
        return std::nullopt;
    }
    return elements;
}

std::optional<std::vector<OccurrenceId>>
HierarchyBuilder::interface_array_actual_occurrences(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::ExpressionId expression, const OccurrenceId base,
    std::string* const restriction) const
{
    using Kind = semantic::sv::ExpressionKind;
    // A trailing slice.
    struct Slice {
        std::int64_t first;
        std::int64_t second;
        std::string_view operation;
    };
    std::optional<Slice> slice;
    auto current = expression;
    if (const auto view = specialization.find_expression(current);
        view && view->systemverilog != nullptr
        && view->systemverilog->kind == Kind::slice
        && view->systemverilog->operands.size() == 3U) {
        const auto& node = *view->systemverilog;
        const auto first
            = specialization.evaluate_integral_expression(node.operands[1]);
        const auto second
            = specialization.evaluate_integral_expression(node.operands[2]);
        if (!first || !second) {
            return std::nullopt;
        }
        slice = Slice { *first, *second, node.text };
        current = node.operands.front();
    }
    // Leading constant selects, outermost first.
    std::vector<std::int64_t> leading;
    for (;;) {
        const auto view = specialization.find_expression(current);
        if (!view || view->systemverilog == nullptr) {
            return std::nullopt;
        }
        const auto& node = *view->systemverilog;
        if (node.kind == Kind::name) {
            break;
        }
        if (node.kind != Kind::index || node.operands.size() != 2U
            || semantic::sv::index_selects_members(node)) {
            return std::nullopt;
        }
        const auto index
            = specialization.evaluate_integral_expression(node.operands[1]);
        if (!index) {
            return std::nullopt;
        }
        leading.insert(leading.begin(), *index);
        current = node.operands.front();
    }
    const auto& name = *specialization.find_expression(current)->systemverilog;
    auto whole = interface_array_named_elements(
        name.referenced_name ? name.referenced_name->selected : std::nullopt,
        support::systemverilog_symbol(
            name.referenced_name ? name.referenced_name->spelling : name.text),
        base, restriction);
    if (!whole) {
        return std::nullopt;
    }
    auto elements = std::move(*whole);
    // Leading selects choose a subarray: its elements keep the remaining
    // indices.
    if (!leading.empty()) {
        std::erase_if(elements, [&](const auto& element) {
            return element.first.size() <= leading.size()
                || !std::equal(leading.begin(), leading.end(),
                    element.first.begin());
        });
        for (auto& element : elements) {
            element.first.erase(element.first.begin(),
                element.first.begin()
                    + static_cast<std::ptrdiff_t>(leading.size()));
        }
    }
    std::vector<OccurrenceId> result;
    if (!slice) {
        result.reserve(elements.size());
        for (const auto& element : elements) {
            result.push_back(element.second);
        }
        return result;
    }
    // A slice of a one-dimensional (sub)array.
    auto range = std::pair { slice->first, slice->second };
    if (slice->operation == "+:" || slice->operation == "-:") {
        if (elements.empty() || slice->second <= 0
            || elements.front().first.size() != 1U) {
            return result;
        }
        // The declared direction: whether the leftmost element has the
        // larger index.
        const bool descending = elements.front().first.back()
            > elements.back().first.back();
        const auto width = slice->second;
        const auto low = slice->operation == "+:" ? slice->first
                                                  : slice->first - width + 1;
        const auto high = low + width - 1;
        range = descending ? std::pair { high, low } : std::pair { low, high };
    }
    std::unordered_map<std::int64_t, OccurrenceId> by_index;
    for (const auto& element : elements) {
        if (element.first.size() == 1U) {
            by_index.emplace(element.first.front(), element.second);
        }
    }
    const auto step = range.first <= range.second ? 1 : -1;
    for (auto index = range.first;; index += step) {
        const auto element = by_index.find(index);
        if (element == by_index.end()) {
            return std::vector<OccurrenceId> { };
        }
        result.push_back(element->second);
        if (index == range.second) {
            break;
        }
    }
    return result;
}

bool HierarchyBuilder::bind_compiled_systemverilog_ports(
    const CompiledSystemVerilogPortBindingContext& context)
{
    const auto& unit = context.unit;
    const auto& record = context.record;
    const auto& child = context.child;
    const auto& working_specialization = context.working_specialization;
    const auto& child_interface_specialization
        = context.child_interface_specialization;
    const auto& port_bindings = context.port_bindings;
    const auto& child_path = context.child_path;
    const auto working_path = context.working_path;
    const auto& working_signals = context.working_signals;
    const auto& working_read_only_signals
        = context.working_read_only_signals;
    const auto& working_strings = context.working_strings;
    const auto& working_read_only_strings
        = context.working_read_only_strings;
    const auto& working_containers = context.working_containers;
    const auto& working_read_only_containers
        = context.working_read_only_containers;
    const auto* external_binding = context.external_binding;
    const auto source_language = context.source_language;
    auto& concurrent_order = context.concurrent_order;
    const auto specialize_interface = context.specialize_interface;
    auto& child_aliases = context.child_aliases;
    auto& child_string_aliases = context.child_string_aliases;
    auto& child_container_aliases = context.child_container_aliases;
    auto& child_boundary_processes = context.child_boundary_processes;
    auto& child_ports_valid = context.child_ports_valid;

    const auto resolved_interface_path = [&](const std::string_view actual_name)
        -> std::optional<std::string> {
        auto candidate = std::string { working_path } + "."
            + std::string { actual_name };
        auto handle = systemverilog_interface_handles_.find(
            candidate);
        auto lexical_path = std::string { working_path };
        while (handle == systemverilog_interface_handles_.end()
            && lexical_path.find('.') != std::string::npos) {
            lexical_path.resize(lexical_path.rfind('.'));
            candidate = lexical_path + "."
                + std::string { actual_name };
            handle = systemverilog_interface_handles_.find(
                candidate);
        }
        if (handle == systemverilog_interface_handles_.end()) {
            return std::nullopt;
        }
        return candidate;
    };
    const auto forward_interface_port = [&](
                                            const semantic::sv::Declaration& formal,
                                            const std::string& source_path,
                                            std::vector<std::int64_t> indices
                                            = { },
                                            const std::optional<OccurrenceId>
                                                source_occurrence
                                            = std::nullopt,
                                            const std::string*
                                                source_restriction
                                            = nullptr) -> bool {
        // The names the port gives the instance's members (gate BE H5).
        ForwardedInterfaceNames names { formal.id, std::move(indices),
            formal.name, std::nullopt, { } };
        auto* const saved_names = forwarded_interface_names_;
        forwarded_interface_names_
            = context.made_objects != nullptr ? &names : nullptr;
        std::vector<CompiledSystemVerilogInterfaceDiagnostic> diagnostics;
        const auto port_key = context.child_key
            ? std::optional { InterfacePortKey { *context.child_key,
                  formal.id } }
            : std::nullopt;
        const auto forwarded
            = forward_compiled_systemverilog_interface_port(
                formal, *child->systemverilog,
                *child_interface_specialization,
                source_path, child_path, diagnostics,
                specialize_interface,
                child_aliases, port_key ? &*port_key : nullptr,
                source_occurrence, source_restriction);
        forwarded_interface_names_ = saved_names;
        if (context.made_objects != nullptr && !names.names.empty()) {
            context.made_objects->interface_names.push_back(std::move(names));
        }
        for (const auto& diagnostic : diagnostics) {
            report(
                diagnostic.code,
                diagnostic.message,
                compiled_source_span(*compiled_, diagnostic.source));
        }
        return forwarded;
    };
    // The elements of an interface instance array of this unit, or of an
    // interface port array forwarded into it, below the constant selects
    // `leading` (`irow[1]` of `irow[1:0][0:2]`): the array's path and the
    // remaining element suffixes, leftmost first (IEEE 1800-2017 23.3.3.5).
    const auto interface_array_elements = [&](const std::string& name,
                                              const std::string& leading)
        -> std::pair<std::optional<std::vector<std::string>>, std::string> {
        std::optional<std::vector<std::string>> actual_suffixes;
        std::string actual_base;
        for (const auto instance_id : unit.instances) {
            const auto candidate = compiled_->find_instance(instance_id);
            if (candidate && candidate->systemverilog != nullptr
                && candidate->systemverilog->name == name
                && (!candidate->systemverilog->array_indices.empty()
                    || candidate->systemverilog->array_left)) {
                std::vector<std::string> suffixes;
                const auto inner = compiled_instance_array_indices(
                    *candidate->systemverilog, working_specialization);
                for (const auto& outer : compiled_instance_outer_indices(
                         *candidate->systemverilog,
                         working_specialization)) {
                    std::string prefix;
                    for (const auto index : outer) {
                        prefix += "[" + std::to_string(index) + "]";
                    }
                    for (const auto index : inner) {
                        suffixes.push_back(
                            prefix + "[" + std::to_string(index) + "]");
                    }
                }
                actual_suffixes = std::move(suffixes);
                break;
            }
        }
        for (auto lexical = std::string { working_path };;) {
            const auto candidate = lexical + "." + name;
            if (!actual_suffixes) {
                if (const auto forwarded
                    = systemverilog_interface_array_indices_.find(
                        candidate);
                    forwarded
                    != systemverilog_interface_array_indices_.end()) {
                    actual_suffixes = forwarded->second;
                }
            }
            if (actual_suffixes && !leading.empty()) {
                std::vector<std::string> selected;
                for (const auto& suffix : *actual_suffixes) {
                    if (suffix.size() > leading.size()
                        && suffix.starts_with(leading)) {
                        selected.push_back(
                            suffix.substr(leading.size()));
                    }
                }
                actual_suffixes = std::move(selected);
            }
            if (actual_suffixes && !actual_suffixes->empty()
                && systemverilog_interface_handles_.contains(
                    candidate + leading
                    + actual_suffixes->front())) {
                actual_base = candidate + leading;
                break;
            }
            if (!leading.empty()) {
                actual_suffixes.reset();
            }
            if (lexical.find('.') == std::string::npos) {
                break;
            }
            lexical.resize(lexical.rfind('.'));
        }
        return { std::move(actual_suffixes), std::move(actual_base) };
    };
    for (const auto& binding : port_bindings.bindings) {
        const auto formal = compiled_->find_declaration(
            binding.formal);
        if (!formal || formal->systemverilog == nullptr
            || formal->systemverilog->form
                != semantic::sv::DeclarationForm::port) {
            report(
                "FSIM-ELAB-HIR-001",
                "compiled port association for '" + record.name
                    + "' has no port declaration",
                compiled_source_span(*compiled_, binding.source));
            return false;
        }
        const auto& formal_declaration = *formal->systemverilog;
        const auto direction = compiled_port_direction(
            formal_declaration);
        // The declaration a simple-name actual is bound to (gate BE H6).
        const auto actual_declaration = [&]()
            -> std::optional<semantic::DeclarationId> {
            const auto record = binding.expression
                ? working_specialization.find_expression(*binding.expression)
                : std::nullopt;
            // A name actual's declaration: its selected one, or for a `.*`
            // actual (no expression) or a bind instance's name actual the
            // association's. Another actual (a call, an operator) is no
            // object, though it references declarations (its callee).
            const bool name_actual = !record
                || (record->systemverilog != nullptr
                    && record->systemverilog->kind
                        == semantic::sv::ExpressionKind::name
                    && !record->systemverilog->hierarchical);
            if (!name_actual) {
                return std::nullopt;
            }
            const auto selected = record && record->systemverilog != nullptr
                    && record->systemverilog->referenced_name
                ? record->systemverilog->referenced_name->selected
                : std::nullopt;
            return selected ? selected : binding.actual_declaration;
        }();
        const auto port_actual = hierarchy_sv_ports_detail::normalize_port_actual(
            binding, formal_declaration,
            working_specialization, child_path);
        if (port_actual.status
            == hierarchy_sv_ports_detail::PortActualStatus::unconnected) {
            // SystemVerilog permits an unconnected input. Leaving the
            // child formal unaliased preserves its local X, Z, two-state,
            // or declaration-initializer value.
            continue;
        }
        if (port_actual.diagnostic) {
            report(
                port_actual.diagnostic->code,
                port_actual.diagnostic->message,
                compiled_source_span(*compiled_, binding.source));
        }
        if (port_actual.status
            == hierarchy_sv_ports_detail::PortActualStatus::fatal) {
            return false;
        }
        if (port_actual.status
            == hierarchy_sv_ports_detail::PortActualStatus::
                invalid_child_port) {
            child_ports_valid = false;
            continue;
        }
        auto actual_name = port_actual.actual_name;
        if (port_actual.status
            != hierarchy_sv_ports_detail::PortActualStatus::ready) {
            return false;
        }
        const auto formal_container_type = formal_declaration.type
            ? hierarchy_sv_type_layout_detail::
                  systemverilog_container_type(
                      *child_interface_specialization,
                      *formal_declaration.type)
            : std::nullopt;
        if (formal_container_type) {
            const auto bound = [&]() -> bool {
                const auto& expected = formal_container_type;
                const auto actual_expression = binding.expression
                    ? working_specialization.find_expression(
                          *binding.expression)
                    : std::nullopt;
                if (!expected || !actual_expression
                    || actual_expression->systemverilog == nullptr) {
                    report(
                        "FSIM-ELAB-SVPORT-005",
                        "container port actuals must be direct whole-container objects or static-array slices",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                const auto& expression
                    = *actual_expression->systemverilog;
                const bool sliced = expression.kind
                    == semantic::sv::ExpressionKind::slice;
                semantic::ExpressionId base_id
                    = binding.expression.value();
                if (sliced) {
                    if ((expression.text != ":"
                            && expression.text != "+:"
                            && expression.text != "-:")
                        || expression.operands.size() != 3U) {
                        report(
                            "FSIM-ELAB-SVPORT-005",
                            "container port slice actuals must be direct left:right or indexed selections of static-array objects",
                            compiled_source_span(
                                *compiled_, binding.source));
                        return false;
                    }
                    base_id = expression.operands.front();
                } else if (expression.kind
                    != semantic::sv::ExpressionKind::name) {
                    report(
                        "FSIM-ELAB-SVPORT-005",
                        "container port actuals must be direct whole-container objects or static-array slices",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                const auto base_expression
                    = working_specialization.find_expression(base_id);
                if (!base_expression
                    || base_expression->systemverilog == nullptr
                    || base_expression->systemverilog->kind
                        != semantic::sv::ExpressionKind::name) {
                    report(
                        "FSIM-ELAB-SVPORT-005",
                        "container port slice actuals must select a direct static-array object",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                actual_name = base_expression->systemverilog->text;
                if (base_expression->systemverilog->referenced_name
                    && base_expression->systemverilog
                        ->referenced_name->selected) {
                    const auto declaration
                        = working_specialization.find_declaration(
                            *base_expression->systemverilog
                                ->referenced_name->selected);
                    if (declaration
                        && declaration->systemverilog != nullptr) {
                        actual_name
                            = declaration->systemverilog->name;
                    }
                }
                // The object the actual's declaration binds (gate BE H6).
                const auto bound_actual = bound_systemverilog_object(
                    working_containers,
                    base_expression->systemverilog->referenced_name
                        ? base_expression->systemverilog->referenced_name
                              ->selected
                        : std::nullopt,
                    actual_name, "port container actual");
                // A package or `$unit` object is connected directly
                // (IEEE 1800-2017 23.3.3, 26.3).
                std::optional<ContainerObjectId> package_object;
                if (!bound_actual && context.package_container) {
                    const auto& reference
                        = base_expression->systemverilog->referenced_name;
                    const auto declaration = reference && reference->selected
                        ? reference->selected
                        : semantic::CompiledDesignResolver {
                              working_specialization
                          }.resolve_expression_name(base_id, { })
                              .unique();
                    if (declaration) {
                        package_object
                            = context.package_container(*declaration);
                    }
                }
                if (!bound_actual && !package_object) {
                    report(
                        "FSIM-ELAB-SVPORT-006",
                        "unknown container connection object '"
                            + actual_name + "' on instance '"
                            + child_path + "'",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                const auto actual_object = package_object
                    ? *package_object : *bound_actual;
                // BD2 E1 R2: object ids are info-table positions.
                const auto* const actual_info
                    = container_object_info_for(actual_object);
                if (actual_info == nullptr) {
                    report(
                        "FSIM-ELAB-SVPORT-006",
                        "container connection object '" + actual_name
                            + "' has no elaborated type",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                const auto actual_info_name = actual_info->name;
                auto selected_type = actual_info->type;
                std::optional<ContainerSliceAlias> slice_alias;
                std::optional<std::pair<std::int32_t, std::int32_t>>
                    driver_interval;
                const auto element_count = [](const ContainerType& type) {
                    return index_distance(type.index_left, type.index_right)
                        + 1U;
                };
                const auto same_element_profile = [](
                                                      const ContainerType& left,
                                                      const ContainerType& right) {
                    return left.element_kind == right.element_kind
                        && left.scalar_kind == right.scalar_kind
                        && left.element_width == right.element_width
                        && left.two_state == right.two_state
                        && left.signed_elements
                        == right.signed_elements
                        && left.element_nominal_type
                        == right.element_nominal_type
                        && left.element_nominal_type_id
                        == right.element_nominal_type_id;
                };
                if (sliced) {
                    if (!expected->fixed || !selected_type.fixed
                        || expected->dimensions.size() != 1U
                        || selected_type.dimensions.size() != 1U) {
                        report(
                            "FSIM-ELAB-SVPORT-005",
                            "container port slice actuals require fixed one-dimensional static arrays",
                            compiled_source_span(
                                *compiled_, binding.source));
                        return false;
                    }
                    const auto first = working_specialization
                                           .evaluate_integral_expression(
                                               expression.operands[1]);
                    const auto second = working_specialization
                                            .evaluate_integral_expression(
                                                expression.operands[2]);
                    if (!first || !second
                        || *first
                            < std::numeric_limits<std::int32_t>::min()
                        || *first
                            > std::numeric_limits<std::int32_t>::max()
                        || *second
                            < std::numeric_limits<std::int32_t>::min()
                        || *second
                            > std::numeric_limits<std::int32_t>::max()) {
                        report(
                            "FSIM-ELAB-SVSLICE-002",
                            "static-array slice port bounds must be locally constant known signed 32-bit values",
                            compiled_source_span(
                                *compiled_, binding.source));
                        return false;
                    }
                    auto left = *first;
                    auto right = *second;
                    const bool actual_descending
                        = selected_type.index_left
                        >= selected_type.index_right;
                    if (expression.text != ":") {
                        if (*second <= 0) {
                            report(
                                "FSIM-ELAB-SVSLICE-002",
                                "a static-array indexed slice port width must be positive",
                                compiled_source_span(
                                    *compiled_, binding.source));
                            return false;
                        }
                        const auto distance = *second - 1;
                        const auto lower = expression.text == "+:"
                            ? *first
                            : *first - distance;
                        const auto upper = expression.text == "+:"
                            ? *first + distance
                            : *first;
                        if (actual_descending) {
                            left = upper;
                            right = lower;
                        } else {
                            left = lower;
                            right = upper;
                        }
                    }
                    const auto low = std::min(
                        selected_type.index_left,
                        selected_type.index_right);
                    const auto high = std::max(
                        selected_type.index_left,
                        selected_type.index_right);
                    const bool selected_descending = left >= right;
                    if ((left != right
                            && actual_descending
                                != selected_descending)
                        || left < low || left > high
                        || right < low || right > high) {
                        report(
                            "FSIM-ELAB-SVSLICE-003",
                            "a static-array slice port actual must preserve its declared direction and remain in range",
                            compiled_source_span(
                                *compiled_, binding.source));
                        return false;
                    }
                    selected_type.index_left
                        = static_cast<std::int32_t>(left);
                    selected_type.index_right
                        = static_cast<std::int32_t>(right);
                    selected_type.dimensions.front() = {
                        selected_type.index_left,
                        selected_type.index_right,
                    };
                    if (element_count(selected_type)
                            != element_count(*expected)
                        || !same_element_profile(
                            selected_type, *expected)) {
                        report(
                            "FSIM-ELAB-SVPORT-007",
                            "static-array slice port actuals require equal element counts and identical element profiles",
                            compiled_source_span(
                                *compiled_, binding.source));
                        return false;
                    }
                    slice_alias = ContainerSliceAlias {
                        actual_object,
                        selected_type.index_left,
                        selected_type.index_right,
                    };
                    driver_interval = std::pair {
                        std::min(selected_type.index_left,
                            selected_type.index_right),
                        std::max(selected_type.index_left,
                            selected_type.index_right),
                    };
                } else {
                    if (selected_type != *expected) {
                        const auto supported_element_kind = [](
                            const ContainerElementKind kind) {
                            return kind == ContainerElementKind::Packed
                                || kind == ContainerElementKind::Scalar;
                        };
                        const bool ordinally_compatible
                            = expected->fixed && selected_type.fixed
                            && !expected->queue && !selected_type.queue
                            && !expected->associative
                            && !selected_type.associative
                            && expected->dimensions.size() == 1U
                            && selected_type.dimensions.size() == 1U
                            && supported_element_kind(
                                expected->element_kind)
                            && element_count(selected_type)
                                == element_count(*expected)
                            && same_element_profile(
                                selected_type, *expected);
                        if (!ordinally_compatible) {
                            report(
                                "FSIM-ELAB-SVPORT-007",
                                "whole-container port actuals require an exact container type match",
                                compiled_source_span(
                                    *compiled_, binding.source));
                            return false;
                        }

                        // A whole-array port connection preserves array
                        // declaration order even when the actual and formal
                        // use different index bounds or directions. Reuse the
                        // existing ordinal view so the child sees its formal
                        // range while reads and writes map across the actual's
                        // complete declared range.
                        slice_alias = ContainerSliceAlias {
                            actual_object,
                            selected_type.index_left,
                            selected_type.index_right,
                        };
                    }
                    if (selected_type.fixed) {
                        driver_interval = std::pair {
                            std::min(selected_type.index_left,
                                selected_type.index_right),
                            std::max(selected_type.index_left,
                                selected_type.index_right),
                        };
                    }
                }
                const bool writable
                    = direction == frontend::PortDirection::Output
                    || direction == frontend::PortDirection::Inout;
                if (writable
                    && working_read_only_containers.contains(
                        actual_object)) {
                    report(
                        "FSIM-ELAB-SVPORT-009",
                        "an input container port cannot be connected to a descendant output or inout port",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                auto connected_object = actual_object;
                if (slice_alias) {
                    const auto index
                        = design_.container_objects_.size();
                    connected_object
                        = static_cast<ContainerObjectId>(index);
                    if (static_cast<std::size_t>(connected_object)
                        != index) {
                        throw std::length_error(
                            "too many elaborated container objects");
                    }
                    const auto full_name = child_path + "."
                        + formal_declaration.name;
                    if (context.made_objects != nullptr) { // gate BE H5
                        context.made_objects->containers.push_back(
                            static_cast<ContainerObjectId>(design_.container_object_info_.size()));
                    }
                    design_.container_object_info_.push_back(
                        ContainerObjectInfo {
                            connected_object,
                            full_name,
                            *expected,
                            compiled_source_span(
                                *compiled_, binding.source),
                            true,
                            direction,
                            slice_alias,
                        });
                    design_.container_objects_.push_back(
                        ContainerObject {
                            full_name,
                            default_container_value(*expected),
                            slice_alias,
                        });
                }
                if (writable) {
                    auto& drivers = container_boundary_driver_paths_[actual_object];
                    const auto nested_with = [](
                                                 const std::string_view left,
                                                 const std::string_view right) {
                        const auto left_prefix
                            = std::string { left } + ".";
                        const auto right_prefix
                            = std::string { right } + ".";
                        return left == right
                            || left.starts_with(right_prefix)
                            || right.starts_with(left_prefix);
                    };
                    const auto overlaps = [&](
                                              const ContainerBoundaryDriver& driver) {
                        return !driver_interval
                            || !driver.selected_interval
                            || (driver_interval->first
                                    <= driver.selected_interval->second
                                && driver.selected_interval->first
                                    <= driver_interval->second);
                    };
                    if (std::ranges::any_of(
                            drivers,
                            [&](const ContainerBoundaryDriver& driver) {
                                return overlaps(driver)
                                    && !nested_with(
                                        child_path, driver.path);
                            })) {
                        report(
                            "FSIM-ELAB-SVPORT-008",
                            "container object '" + actual_info_name
                                + "' has overlapping output/inout module container-port drivers",
                            compiled_source_span(
                                *compiled_, binding.source));
                    }
                    drivers.push_back(ContainerBoundaryDriver {
                        child_path, driver_interval });
                }
                // The formal is found by its declaration (gate BE H6).
                child_container_aliases.assign_storage(
                    systemverilog_object_key(formal_declaration.id),
                    connected_object);
                if (!child_container_aliases.emplace(
                                                formal_declaration.name,
                                                connected_object)
                        .second) {
                    report(
                        "FSIM-ELAB-HIR-001",
                        "duplicate compiled container port binding for '"
                            + formal_declaration.name + "'",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                return true;
            }();
            if (!bound) {
                child_ports_valid = false;
            }
            continue;
        }
        // A port of a typedef of string is a string port too.
        const bool string_port = formal_declaration.type
            && compiled_systemverilog_string_declaration(
                *child_interface_specialization, formal_declaration);
        if (string_port) {
            const auto actual_string = bound_systemverilog_object(
                working_strings, actual_declaration, actual_name,
                "port string actual");
            // An instance array's string port connected to a fixed string
            // array takes one element per instance, row-major and leftmost
            // first (IEEE 1800-2023 23.3.3.5): the port's object is that
            // element's storage.
            std::optional<StringObjectId> element_object;
            bool element_refused { };
            const auto connect_element
                = [&](const ContainerObjectId container, const std::size_t ordinal) {
                      const bool writable_port
                          = direction == frontend::PortDirection::Output
                          || direction == frontend::PortDirection::Inout
                          || direction == frontend::PortDirection::Ref;
                      if (writable_port
                          && working_read_only_containers.contains(container)) {
                          report(
                              "FSIM-ELAB-SVPORT-011",
                              "an input mutable string port cannot be "
                              "connected to a descendant output or inout "
                              "port",
                              compiled_source_span(*compiled_, binding.source));
                          element_refused = true;
                          return;
                      }
                      const auto index = design_.string_objects_.size();
                      const auto id = static_cast<StringObjectId>(index);
                      if (static_cast<std::size_t>(id) != index) {
                          throw std::length_error(
                              "too many elaborated string objects");
                      }
                      const auto full_name
                          = child_path + "." + formal_declaration.name;
                      if (context.made_objects != nullptr) { // gate BE H5
                          context.made_objects->strings.push_back(
                              static_cast<StringObjectId>(
                                  design_.string_object_info_.size()));
                      }
                      design_.string_object_info_.push_back(StringObjectInfo {
                          id,
                          full_name,
                          compiled_source_span(*compiled_, binding.source),
                          true,
                          direction,
                      });
                      StringObject object { full_name, { } };
                      object.element_alias = StringElementAlias {
                          container, static_cast<std::uint32_t>(ordinal) };
                      design_.string_objects_.push_back(std::move(object));
                      element_object = id;
                  };
            // Whether each element of the object is a string this port can
            // be the storage of.
            const auto dense_string_array = [&](const ContainerObjectId container) {
                const auto& object = design_.container_objects_[container];
                const auto& type = object.initial_value.type;
                return type.fixed && !type.queue && !type.associative && !type.sparse
                    && type.element_kind == ContainerElementKind::String
                    && !object.slice_alias;
            };
            if (!actual_string && context.array_position) {
                const auto container = bound_systemverilog_object(
                    working_containers, actual_declaration, actual_name,
                    "port string array actual");
                const auto [ordinal, instance_count]
                    = *context.array_position;
                if (container
                    && *container < design_.container_objects_.size()
                    && dense_string_array(*container)
                    && design_.container_objects_[*container]
                            .initial_value.string_elements.size()
                        == instance_count
                    && ordinal < instance_count) {
                    connect_element(*container, ordinal);
                }
            }
            // `.s(p[i])` and `.s(m[i][j])`: the port is that element, whose
            // indices are constant (23.3.3.2). `.s(m[i])` of an instance
            // array takes one element of the row per instance (23.3.3.5).
            if (!actual_string && !element_object && !element_refused
                && binding.expression) {
                std::vector<semantic::ExpressionId> indices;
                auto current = working_specialization.find_expression(
                    *binding.expression);
                while (current && current->systemverilog != nullptr
                    && current->systemverilog->kind
                        == semantic::sv::ExpressionKind::index
                    && current->systemverilog->operands.size() == 2U) {
                    indices.push_back(current->systemverilog->operands.back());
                    current = working_specialization.find_expression(
                        current->systemverilog->operands.front());
                }
                std::ranges::reverse(indices);
                const bool named = !indices.empty() && current
                    && current->systemverilog != nullptr
                    && current->systemverilog->kind
                        == semantic::sv::ExpressionKind::name
                    && !current->systemverilog->hierarchical
                    && current->systemverilog->referenced_name
                    && current->systemverilog->referenced_name->selected;
                const auto container = named
                    ? bound_systemverilog_object(working_containers,
                          current->systemverilog->referenced_name->selected,
                          current->systemverilog->text,
                          "port string array element actual")
                    : std::nullopt;
                if (container
                    && *container < design_.container_objects_.size()
                    && dense_string_array(*container)
                    && indices.size()
                        <= design_.container_objects_[*container]
                               .initial_value.type.dimensions.size()) {
                    const auto& value
                        = design_.container_objects_[*container].initial_value;
                    // Row-major: the last dimension varies fastest, each
                    // from its left bound (7.4.5).
                    std::uint64_t ordinal { };
                    std::uint64_t rest { 1U };
                    bool constant { true };
                    bool inside { true };
                    for (std::size_t dimension { };
                        dimension < value.type.dimensions.size(); ++dimension) {
                        const auto [left, right] = value.type.dimensions[dimension];
                        const auto low = static_cast<std::int64_t>(std::min(left, right));
                        const auto high = static_cast<std::int64_t>(std::max(left, right));
                        const auto extent = static_cast<std::uint64_t>(high - low) + 1U;
                        if (dimension >= indices.size()) {
                            rest *= extent;
                            continue;
                        }
                        const auto index
                            = working_specialization.evaluate_integral_expression(
                                indices[dimension]);
                        if (!index) {
                            constant = false;
                            break;
                        }
                        if (*index < low || *index > high) {
                            inside = false;
                            break;
                        }
                        ordinal = ordinal * extent
                            + static_cast<std::uint64_t>(
                                left >= right ? left - *index : *index - left);
                    }
                    if (!constant || !inside) {
                        report(
                            "FSIM-ELAB-SVPORT-010",
                            !constant
                                ? "the index of the string array element "
                                  "connected to port '"
                                    + formal_declaration.name + "' on instance '"
                                    + child_path + "' is not constant"
                                : "the string array element connected to port '"
                                    + formal_declaration.name + "' on instance '"
                                    + child_path + "' is outside the array",
                            compiled_source_span(*compiled_, binding.source));
                        return false;
                    }
                    if (rest != 1U && context.array_position
                        && context.array_position->second == rest
                        && context.array_position->first < rest) {
                        ordinal = ordinal * rest + context.array_position->first;
                        rest = 1U;
                    }
                    if (rest == 1U && ordinal < value.string_elements.size()) {
                        connect_element(
                            *container, static_cast<std::size_t>(ordinal));
                    }
                }
            }
            if (element_refused) {
                return false;
            }
            if (element_object) {
                child_string_aliases.assign_storage(
                    systemverilog_object_key(formal_declaration.id),
                    *element_object);
                if (!child_string_aliases.emplace(
                                             formal_declaration.name,
                                             *element_object)
                        .second) {
                    report(
                        "FSIM-ELAB-HIR-001",
                        "duplicate compiled string port binding for '"
                            + formal_declaration.name + "'",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                continue;
            }
            if (!actual_string) {
                report(
                    "FSIM-ELAB-SVPORT-010",
                    "unknown mutable string port actual '"
                        + actual_name + "' on instance '"
                        + child_path + "'",
                    compiled_source_span(
                        *compiled_, binding.source));
                return false;
            }
            const bool writable
                = direction == frontend::PortDirection::Output
                || direction == frontend::PortDirection::Inout;
            if (writable
                && working_read_only_strings.contains(
                    *actual_string)) {
                report(
                    "FSIM-ELAB-SVPORT-011",
                    "an input mutable string port cannot be "
                    "connected to a descendant output or inout "
                    "port",
                    compiled_source_span(
                        *compiled_, binding.source));
                return false;
            }
            if (writable) {
                auto& drivers
                    = string_boundary_driver_paths_[*actual_string];
                const auto nested_with = [](
                                             const std::string_view left,
                                             const std::string_view right) {
                    const auto left_prefix
                        = std::string { left } + ".";
                    const auto right_prefix
                        = std::string { right } + ".";
                    return left == right
                        || left.starts_with(right_prefix)
                        || right.starts_with(left_prefix);
                };
                if (std::ranges::any_of(drivers,
                        [&](const std::string& driver) {
                            return !nested_with(
                                child_path, driver);
                        })) {
                    report(
                        "FSIM-ELAB-SVPORT-012",
                        "a mutable string object has conflicting "
                        "output/inout module port drivers",
                        compiled_source_span(
                            *compiled_, binding.source));
                }
                if (std::ranges::find(drivers, child_path)
                    == drivers.end()) {
                    drivers.push_back(child_path);
                }
            }
            child_string_aliases.assign_storage(
                systemverilog_object_key(formal_declaration.id),
                *actual_string);
            if (!child_string_aliases.emplace(
                                         formal_declaration.name,
                                         *actual_string)
                    .second) {
                report(
                    "FSIM-ELAB-HIR-001",
                    "duplicate compiled string port binding for '"
                        + formal_declaration.name + "'",
                    compiled_source_span(
                        *compiled_, binding.source));
                return false;
            }
            continue;
        }
        const auto interface_port
            = !formal_declaration.interface_type.empty()
            || (formal_declaration.type
                && formal_declaration.type->target.spelling
                    == "interface");
        if (interface_port && formal_declaration.type
            && !formal_declaration.type->unpacked_dimensions.empty()
            && !formal_declaration.type->container_form) {
            // An interface port array binds element by element, left to
            // right, to the connected interface array (IEEE 1800-2017
            // 25.5).
            const auto& dimensions
                = formal_declaration.type->unpacked_dimensions;
            const auto bound = [&](const std::optional<std::int64_t>& value,
                                   const std::optional<semantic::ExpressionId>&
                                       expression)
                -> std::optional<std::int64_t> {
                if (value) {
                    return value;
                }
                return expression
                    ? child_interface_specialization
                          ->evaluate_integral_expression(*expression)
                    : std::nullopt;
            };
            // Element suffixes (`[i][j]`) of every dimension, left to
            // right, outermost first.
            const auto expand = [](std::vector<std::string>& suffixes,
                                   const std::int64_t left,
                                   const std::int64_t right) {
                std::vector<std::string> expanded;
                for (const auto& prefix : suffixes) {
                    for (auto index = left;; index += left > right ? -1 : 1) {
                        expanded.push_back(
                            prefix + "[" + std::to_string(index) + "]");
                        if (index == right) {
                            break;
                        }
                    }
                }
                suffixes = std::move(expanded);
            };
            // The same elements as indices (gate BE R3 port half).
            const auto expand_indices
                = [](std::vector<std::vector<std::int64_t>>& elements,
                      const std::int64_t left, const std::int64_t right) {
                      std::vector<std::vector<std::int64_t>> expanded;
                      for (const auto& prefix : elements) {
                          for (auto index = left;;
                               index += left > right ? -1 : 1) {
                              auto element = prefix;
                              element.push_back(index);
                              expanded.push_back(std::move(element));
                              if (index == right) {
                                  break;
                              }
                          }
                      }
                      elements = std::move(expanded);
                  };
            std::vector<std::vector<std::int64_t>> formal_indices { { } };
            std::vector<std::string> formal_suffixes { std::string { } };
            for (const auto& dimension : dimensions) {
                const auto left
                    = bound(dimension.left, dimension.left_expression);
                const auto right
                    = bound(dimension.right, dimension.right_expression);
                if (!left || !right
                    || (*left > *right ? *left - *right : *right - *left)
                        >= (std::int64_t { 1 } << 16)) {
                    formal_suffixes.clear();
                    break;
                }
                expand(formal_suffixes, *left, *right);
                expand_indices(formal_indices, *left, *right);
            }
            // The actual's elements: an interface instance array of this
            // unit, or an interface port array forwarded into it, or a
            // slice `a[l:r]` of either.
            // The elements by occurrences (gate BE H6); the element paths
            // below only verify them.
            std::string keyed_restriction;
            auto keyed_elements = binding.expression && context.child_key
                ? interface_array_actual_occurrences(working_specialization,
                      *binding.expression, context.child_key->parent,
                      &keyed_restriction)
                : std::nullopt;
            const bool keyed_decides = binding.expression
                && context.child_key.has_value();
            std::optional<std::vector<std::string>> actual_suffixes;
            std::string actual_base;
            if (!keyed_decides || semantic::lookup_verify_enabled()) {
                std::optional<std::pair<std::int64_t, std::int64_t>> slice;
                // `+:`/`-:` count from a base in the array's own direction.
                std::optional<std::pair<std::int64_t, std::int64_t>> part_select;
                bool part_up { };
                if (const auto open = actual_name.rfind('[');
                    open != std::string::npos && actual_name.ends_with(']')) {
                    const auto colon = actual_name.find(':', open);
                    if (colon != std::string::npos) {
                        const bool indexed = colon > open + 1U
                            && (actual_name[colon - 1U] == '+'
                                || actual_name[colon - 1U] == '-');
                        std::int64_t left { };
                        std::int64_t right { };
                        const auto* const text = actual_name.data();
                        const auto parsed_left = std::from_chars(
                            text + open + 1U,
                            text + colon - (indexed ? 1U : 0U), left);
                        const auto parsed_right = std::from_chars(
                            text + colon + 1U, text + actual_name.size() - 1U,
                            right);
                        if (parsed_left.ec == std::errc { }
                            && parsed_right.ec == std::errc { }) {
                            if (indexed) {
                                part_select = std::pair { left, right };
                                part_up = actual_name[colon - 1U] == '+';
                            } else {
                                slice = std::pair { left, right };
                            }
                            actual_name.resize(open);
                        }
                    }
                }
                // Leading constant selects, `irow[1]` of `irow[1:0][0:2]`,
                // choose a subarray: its elements keep the remaining suffixes.
                std::string selected_prefix;
                if (const auto open = actual_name.find('[');
                    open != std::string::npos) {
                    selected_prefix = actual_name.substr(open);
                    actual_name.resize(open);
                }
                std::tie(actual_suffixes, actual_base)
                    = interface_array_elements(actual_name, selected_prefix);
                if (part_select && actual_suffixes
                    && !actual_suffixes->empty() && part_select->second > 0) {
                    // The declared direction: whether the leftmost element has
                    // the larger index.
                    std::int64_t first { };
                    std::int64_t last { };
                    const auto parse = [](const std::string& suffix,
                                           std::int64_t& value) {
                        const auto* const text = suffix.data();
                        return suffix.size() > 2U
                            && std::from_chars(text + suffix.rfind('[') + 1U,
                                   text + suffix.size() - 1U, value)
                                .ec == std::errc { };
                    };
                    if (parse(actual_suffixes->front(), first)
                        && parse(actual_suffixes->back(), last)) {
                        const bool descending = first > last;
                        const auto width = part_select->second;
                        const auto low = part_up ? part_select->first
                                                 : part_select->first - width + 1;
                        const auto high = low + width - 1;
                        slice = descending ? std::pair { high, low }
                                           : std::pair { low, high };
                    }
                }
                if (slice && actual_suffixes) {
                    std::vector<std::string> selected;
                    const auto step = slice->first <= slice->second ? 1 : -1;
                    for (auto index = slice->first;; index += step) {
                        auto suffix = "[" + std::to_string(index) + "]";
                        if (std::ranges::find(*actual_suffixes, suffix)
                            == actual_suffixes->end()) {
                            selected.clear();
                            break;
                        }
                        selected.push_back(std::move(suffix));
                        if (index == slice->second) {
                            break;
                        }
                    }
                    actual_suffixes = std::move(selected);
                }
            }
            // An instance array whose actual has one formal's worth of
            // elements per instance connects each instance to its own
            // contiguous run, in row-major order (IEEE 1800-2017 23.3.3.5).
            if (actual_suffixes && context.array_position
                && !formal_suffixes.empty()
                && context.array_position->second > 1U
                && actual_suffixes->size()
                    == formal_suffixes.size()
                        * context.array_position->second) {
                const auto first = static_cast<std::ptrdiff_t>(
                    context.array_position->first * formal_suffixes.size());
                actual_suffixes = std::vector<std::string> {
                    actual_suffixes->begin() + first,
                    actual_suffixes->begin() + first
                        + static_cast<std::ptrdiff_t>(
                            formal_suffixes.size()) };
            }
            if (keyed_elements && context.array_position
                && !formal_suffixes.empty()
                && context.array_position->second > 1U
                && keyed_elements->size()
                    == formal_suffixes.size()
                        * context.array_position->second) {
                const auto first = static_cast<std::ptrdiff_t>(
                    context.array_position->first * formal_suffixes.size());
                keyed_elements = std::vector<OccurrenceId> {
                    keyed_elements->begin() + first,
                    keyed_elements->begin() + first
                        + static_cast<std::ptrdiff_t>(
                            formal_suffixes.size()) };
            }
            const bool text_valid = actual_suffixes && !actual_base.empty()
                && actual_suffixes->size() == formal_suffixes.size();
            const bool keyed_valid = keyed_elements
                && keyed_elements->size() == formal_suffixes.size();
            if (keyed_decides && semantic::lookup_verify_enabled()) {
                bool same = text_valid == keyed_valid;
                for (std::size_t position = 0U;
                     same && keyed_valid && position < keyed_elements->size();
                     ++position) {
                    same = design_.occurrences_
                               .at((*keyed_elements)[position])
                               .path
                        == actual_base + (*actual_suffixes)[position];
                }
                if (!same) {
                    std::fprintf(stderr,
                        "interface port array actual '%s' of '%s': keyed "
                        "%zu elements, text %zu\n",
                        actual_name.c_str(), child_path.c_str(),
                        keyed_elements ? keyed_elements->size() : 0U,
                        actual_suffixes ? actual_suffixes->size() : 0U);
                    semantic::lookup_mismatch("interface port array actual");
                }
            }
            if (formal_suffixes.empty()
                || !(keyed_decides ? keyed_valid : text_valid)) {
                report(
                    "FSIM-ELAB-SVIFACE-002",
                    "interface port array '" + formal_declaration.name
                        + "' requires an interface array actual of the "
                          "same size; '"
                        + actual_name + "' is not one",
                    compiled_source_span(*compiled_, binding.source));
                child_ports_valid = false;
                continue;
            }
            for (std::size_t position = 0;
                position < formal_suffixes.size(); ++position) {
                auto element = formal_declaration;
                element.name += formal_suffixes[position];
                const auto keyed_element = keyed_decides
                    ? std::optional { (*keyed_elements)[position] }
                    : std::nullopt;
                const auto element_actual = keyed_element
                    ? design_.occurrences_.at(*keyed_element).path
                    : actual_base + (*actual_suffixes)[position];
                std::optional<std::uint64_t> handle;
                if (keyed_element) {
                    if (const auto found
                        = occurrence_interface_tables_.handles.find(
                            keyed_element->value());
                        found != occurrence_interface_tables_.handles.end()) {
                        handle = found->second;
                    }
                } else if (const auto found
                           = systemverilog_interface_handles_.find(
                               element_actual);
                           found != systemverilog_interface_handles_.end()) {
                    handle = found->second;
                }
                if (semantic::lookup_verify_enabled() && keyed_element) {
                    const auto text_view
                        = systemverilog_interface_modport_views_.find(
                            actual_base + (*actual_suffixes)[position]);
                    if ((text_view
                                == systemverilog_interface_modport_views_
                                       .end()
                            ? std::string { }
                            : text_view->second)
                        != keyed_restriction) {
                        semantic::lookup_mismatch(
                            "interface port array restriction");
                    }
                }
                if (!forward_interface_port(element, element_actual,
                        { static_cast<std::int64_t>(position) },
                        keyed_element,
                        keyed_element ? &keyed_restriction : nullptr)) {
                    child_ports_valid = false;
                } else if (context.child_key && handle) {
                    // Each element's binding by the port and the element's
                    // indices (gate BE R3 port half, 25.5).
                    occurrence_interface_tables_.port_element_handles
                        .insert_or_assign(
                            InterfacePortElementKey {
                                InterfacePortKey { *context.child_key,
                                    formal_declaration.id },
                                formal_indices[position] },
                            *handle);
                }
            }
            if (context.child_key) {
                // The port array's elements in order, for an actual that
                // names it (gate BE H6).
                interface_port_array_indices_.insert_or_assign(
                    InterfacePortKey { *context.child_key,
                        formal_declaration.id },
                    formal_indices);
            }
            systemverilog_interface_array_indices_.insert_or_assign(
                child_path + "." + formal_declaration.name,
                std::move(formal_suffixes));
            continue;
        }
        // The interface instance the actual names, by occurrences (gate BE
        // H6); the path text walks below only verify it.
        // A `.*` actual names the formal's own name (23.3.2.4): the port
        // of that name the association resolved, or the interface instance
        // of that name (found F-BE-16).
        const bool wildcard_interface = interface_port && binding.wildcard
            && !binding.expression && context.child_key.has_value();
        auto keyed_interface = interface_port && binding.expression
                && context.child_key
            ? interface_actual_occurrence(working_specialization,
                  *binding.expression, context.child_key->parent)
            : wildcard_interface
            ? interface_actual_named(binding.actual_declaration,
                  support::systemverilog_symbol(formal_declaration.name),
                  { }, context.child_key->parent)
            : std::nullopt;
        // An instance array's interface port connected to an interface
        // array of as many elements takes its own element, row-major and
        // leftmost first (IEEE 1800-2017 23.3.3.5).
        // Whether the key answered a form the path text has none for: a
        // subarray `bb[1]` of a multidimensional instance array (found
        // F-BE-17) or a `.*` instance array (found F-BE-16).
        bool keyed_without_text_form { };
        if (!keyed_interface && wildcard_interface && context.array_position) {
            const auto [ordinal, count] = *context.array_position;
            std::string restriction;
            if (const auto elements = interface_array_named_elements(
                    binding.actual_declaration,
                    support::systemverilog_symbol(formal_declaration.name),
                    context.child_key->parent, &restriction);
                elements && elements->size() == count && ordinal < count) {
                keyed_interface = InterfaceActual {
                    (*elements)[ordinal].second, { }, std::move(restriction) };
                keyed_without_text_form = true;
            }
        }
        if (!keyed_interface && interface_port && binding.expression
            && context.child_key && context.array_position) {
            const auto view
                = working_specialization.find_expression(*binding.expression);
            const auto [ordinal, count] = *context.array_position;
            // The whole array, a slice of it, or a subarray its leading
            // selects choose (23.3.3.5; found F-BE-17: a subarray was
            // refused).
            if (view && view->systemverilog != nullptr) {
                const bool whole_name = view->systemverilog->kind
                    == semantic::sv::ExpressionKind::name;
                std::string restriction;
                if (const auto elements = interface_array_actual_occurrences(
                        working_specialization, *binding.expression,
                        context.child_key->parent, &restriction);
                    elements && elements->size() == count
                    && ordinal < count) {
                    keyed_interface = InterfaceActual { (*elements)[ordinal],
                        { }, std::move(restriction) };
                    keyed_without_text_form = !whole_name;
                }
            }
        }
        // The key decides where the actual has one.
        const bool keyed_decides = (interface_port && binding.expression
                                       && context.child_key.has_value())
            || wildcard_interface;
        const bool text_interface = interface_port
            && ((!keyed_interface && !keyed_decides)
                || semantic::lookup_verify_enabled());
        auto interface_path
            = text_interface
            ? resolved_interface_path(actual_name)
            : std::nullopt;
        // An actual may select a modport of an interface instance
        // (`.port(bus.initiator)`, IEEE 1800-2017 25.5).
        auto viewed_formal = formal_declaration;
        if (text_interface && !interface_path) {
            const std::string_view actual_view { actual_name };
            const auto dot = actual_view.rfind('.');
            if (dot != std::string_view::npos) {
                const auto modport = std::string {
                    actual_view.substr(dot + 1U) };
                if (auto instance_path = resolved_interface_path(
                        actual_view.substr(0U, dot));
                    instance_path
                    && (viewed_formal.modport.empty()
                        || viewed_formal.modport == modport)) {
                    interface_path = std::move(instance_path);
                    viewed_formal.modport = modport;
                }
            }
        }
        // An instance array's interface port connected to an interface
        // array of as many elements takes its own element, row-major and
        // leftmost first (IEEE 1800-2017 23.3.3.5).
        if (text_interface && !interface_path && context.array_position
            && actual_name.find_first_of(".[") == std::string::npos) {
            const auto [suffixes, base]
                = interface_array_elements(actual_name, { });
            const auto [ordinal, count] = *context.array_position;
            if (suffixes && !base.empty() && suffixes->size() == count
                && ordinal < count) {
                interface_path = base + (*suffixes)[ordinal];
            }
        }
        if (keyed_interface) {
            const auto& keyed_path
                = design_.occurrences_.at(keyed_interface->occurrence).path;
            if (semantic::lookup_verify_enabled()
                && !(keyed_without_text_form && !interface_path)) {
                // A port's path names the instance it is bound to: compare
                // the handles, the selected modport and the restriction.
                const auto keyed_handle
                    = occurrence_interface_tables_.handles.find(
                        keyed_interface->occurrence.value());
                const auto text_handle = interface_path
                    ? systemverilog_interface_handles_.find(*interface_path)
                    : systemverilog_interface_handles_.end();
                const auto text_view = interface_path
                    ? systemverilog_interface_modport_views_.find(
                          *interface_path)
                    : systemverilog_interface_modport_views_.end();
                const auto text_restriction
                    = text_view == systemverilog_interface_modport_views_.end()
                    ? std::string { }
                    : text_view->second;
                if (keyed_handle == occurrence_interface_tables_.handles.end()
                    || text_handle == systemverilog_interface_handles_.end()
                    || keyed_handle->second != text_handle->second
                    || (!keyed_interface->modport.empty()
                        && viewed_formal.modport
                            != keyed_interface->modport)
                    || text_restriction != keyed_interface->restriction) {
                    std::fprintf(stderr,
                        "interface port actual '%s' of '%s': keyed '%s' "
                        "modport '%s' restriction '%s', text '%s' "
                        "restriction '%s'\n",
                        actual_name.c_str(), child_path.c_str(),
                        keyed_path.c_str(), keyed_interface->modport.c_str(),
                        keyed_interface->restriction.c_str(),
                        interface_path ? interface_path->c_str() : "none",
                        text_restriction.c_str());
                    semantic::lookup_mismatch("interface port actual");
                }
            }
            interface_path = keyed_path;
            viewed_formal = formal_declaration;
            if (!keyed_interface->modport.empty()) {
                viewed_formal.modport = keyed_interface->modport;
            }
        } else if (keyed_decides && interface_path) {
            std::fprintf(stderr,
                "interface port actual '%s' of '%s': keyed none, text '%s'\n",
                actual_name.c_str(), child_path.c_str(),
                interface_path->c_str());
            semantic::lookup_mismatch("interface port actual");
        }
        if (interface_port && !interface_path) {
            report(
                "FSIM-ELAB-SVIFACE-002",
                "interface actual '" + actual_name
                    + "' must name an earlier interface instance",
                compiled_source_span(*compiled_, binding.source));
            child_ports_valid = false;
            continue;
        }
        if (interface_path
            && !forward_interface_port(viewed_formal, *interface_path, { },
                keyed_interface ? std::optional { keyed_interface->occurrence }
                                : std::nullopt,
                keyed_interface ? &keyed_interface->restriction : nullptr)) {
            child_ports_valid = false;
            continue;
        }
        // The signal the actual names, by its declaration or the
        // occurrences its record reaches (gate BE H6).
        const auto named_actual = systemverilog_named_signal(
            working_specialization, binding.expression, working_signals,
            context.child_key ? std::optional { context.child_key->parent }
                              : std::nullopt,
            actual_name, "port signal actual", binding.actual_declaration);
        std::optional<SignalId> actual_signal;
        std::optional<SignalId> variable_output_actual_net;
        if (named_actual) {
            actual_signal = named_actual;
        } else if (interface_path) {
            // The instance's handle, by its occurrence (gate BE H6).
            std::optional<std::uint64_t> handle;
            if (keyed_interface) {
                if (const auto found = occurrence_interface_tables_.handles.find(
                        keyed_interface->occurrence.value());
                    found != occurrence_interface_tables_.handles.end()) {
                    handle = found->second;
                }
            } else if (const auto found
                       = systemverilog_interface_handles_.find(*interface_path);
                       found != systemverilog_interface_handles_.end()) {
                handle = found->second;
            }
            if (handle
                && design_.signals_.size()
                    <= std::numeric_limits<SignalId>::max()) {
                const auto id = static_cast<SignalId>(
                    design_.signals_.size());
                const auto full_name = child_path + "."
                    + formal_declaration.name;
                SignalInfo info;
                info.id = id;
                info.name = full_name;
                info.width = 64U;
                info.type_name
                    = formal_declaration.interface_type;
                info.source_domain
                    = frontend::ValueDomain::Bit2;
                info.systemverilog_scalar
                    = frontend::SystemVerilogScalarKind::Chandle;
                info.is_port = true;
                info.direction = compiled_port_direction(
                    formal_declaration);
                info.declaration_span = compiled_source_span(
                    *compiled_, formal_declaration.source);
                if (context.made_objects != nullptr) { // gate BE H5
                    context.made_objects->signals.push_back(
                        static_cast<SignalId>(design_.signal_info_.size()));
                }
                design_.signal_info_.push_back(std::move(info));
                design_.signals_.push_back(
                    runtime::simir::Signal {
                        full_name,
                        PackedLogic4::from_aval_bval(
                            64U, *handle, 0U),
                        ResolutionKind::none,
                        ValueKind::logic4,
                        std::nullopt,
                        { StrengthRank::pull,
                            StrengthRank::pull },
                        std::nullopt,
                        std::nullopt,
                        frontend::SystemVerilogScalarKind::Chandle,
                    });
                design_.signal_by_name_.insert_or_assign(
                    full_name, id);
                actual_signal = id;
            }
        } else if (direction == frontend::PortDirection::Inout
            && actual_name.find('.') != std::string::npos
            && actual_name.find('[') == std::string::npos) {
            // A hierarchical name of a net, such as an interface instance's
            // member, is the same net as a simple name: the port joins it
            // rather than copying through it (IEEE 1800-2023 23.3.3).
            const auto hierarchical = design_.signal_by_name_.find(
                std::string { working_path } + "." + actual_name);
            if (hierarchical != design_.signal_by_name_.end()) {
                actual_signal = hierarchical->second;
            }
        }
        const auto actual_expression = binding.expression
            ? working_specialization.find_expression(
                  *binding.expression)
            : std::nullopt;
        const bool direct_name_actual
            = actual_expression
            && actual_expression->systemverilog != nullptr
            && actual_expression->systemverilog->kind
                == semantic::sv::ExpressionKind::name;
        // In Verilog an output or inout port connects to a net expression,
        // never a variable (IEEE 1364-2005 12.3.9.2); SystemVerilog relaxes
        // this for output ports (IEEE 1800-2017 23.3.3.2).
        if ((direction == frontend::PortDirection::Output
                || direction == frontend::PortDirection::Inout)
            && binding.expression
            && working_specialization.language()
                == semantic::Language::verilog) {
            const auto variable_operand = [&](const auto& self,
                                              const semantic::ExpressionId id)
                -> std::optional<std::string> {
                const auto operand = working_specialization.find_expression(id);
                if (!operand || operand->systemverilog == nullptr) {
                    return std::nullopt;
                }
                const auto& source = *operand->systemverilog;
                if (source.kind == semantic::sv::ExpressionKind::concatenation) {
                    for (const auto part : source.operands) {
                        if (auto found = self(self, part)) {
                            return found;
                        }
                    }
                    return std::nullopt;
                }
                if ((source.kind == semantic::sv::ExpressionKind::index
                        || source.kind == semantic::sv::ExpressionKind::slice)
                    && !source.operands.empty()) {
                    return self(self, source.operands.front());
                }
                if (source.kind != semantic::sv::ExpressionKind::name
                    || !source.referenced_name
                    || !source.referenced_name->selected) {
                    return std::nullopt;
                }
                const auto declaration = working_specialization.find_declaration(
                    *source.referenced_name->selected);
                if (!declaration || declaration->systemverilog == nullptr
                    || declaration->systemverilog->form
                        != semantic::sv::DeclarationForm::variable
                    || !declaration->systemverilog->type
                    || !declaration->systemverilog->type
                            ->systemverilog_net_type.empty()) {
                    return std::nullopt;
                }
                // Net arrays are kept as containers; only Verilog variable
                // types are variables here (IEEE 1364-2005 4.2).
                using Builtin = support::SystemVerilogBuiltinType;
                const auto builtin
                    = declaration->systemverilog->type->builtin;
                return builtin == Builtin::reg || builtin == Builtin::integer
                        || builtin == Builtin::time || builtin == Builtin::real
                        || builtin == Builtin::realtime
                    ? std::optional { declaration->systemverilog->name }
                    : std::nullopt;
            };
            if (const auto variable
                = variable_operand(variable_operand, *binding.expression)) {
                report(
                    "FSIM-ELAB-SVPORT-013",
                    "Verilog " + std::string {
                        direction == frontend::PortDirection::Output
                            ? "output" : "inout" }
                        + " port actual must be a net, not variable '"
                        + *variable + "'",
                    compiled_source_span(*compiled_, binding.source));
                return false;
            }
        }
        struct ScalarArrayOutputElement {
            ContainerObjectId object { };
            std::int32_t index { };
            // A multidimensional actual is addressed by its row-major
            // element ordinal.
            bool linear { };
        };
        std::optional<ScalarArrayOutputElement>
            scalar_array_output_element;
        if (direction == frontend::PortDirection::Output
            && direct_name_actual
            && context.array_position
            && formal_declaration.type && !formal_container_type) {
            const auto actual_container = bound_systemverilog_object(
                working_containers, actual_declaration, actual_name,
                "port scalar array output actual");
            if (actual_container) {
                // BD2 E1 R2: object ids are info-table positions.
                const auto* const actual_info
                    = container_object_info_for(*actual_container);
                if (actual_info == nullptr
                    || *actual_container
                        >= design_.container_objects_.size()) {
                    report(
                        "FSIM-ELAB-SVPORT-006",
                        "container connection object '" + actual_name
                            + "' has no elaborated type",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                if (working_read_only_containers.contains(
                        *actual_container)) {
                    report(
                        "FSIM-ELAB-SVPORT-009",
                        "an input container port cannot be connected to a "
                        "descendant output or inout port",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                const auto& actual_type = actual_info->type;
                const auto& actual_object
                    = design_.container_objects_[*actual_container];
                // Every element of every dimension: an instance array of
                // any shape connects in row-major order, leftmost first
                // (IEEE 1800-2023 23.3.3.5).
                const auto element_count = [](const ContainerType& type) {
                    std::uint64_t count = 1U;
                    for (const auto& [left, right] : type.dimensions) {
                        count *= index_distance(left, right) + 1U;
                    }
                    return count;
                };
                const bool supported_array
                    = actual_type.fixed && !actual_type.queue
                    && !actual_type.associative
                    && !actual_type.string_indices
                    && !actual_type.aggregate_value
                    && actual_type.element_kind
                        == ContainerElementKind::Packed
                    && actual_type.element_width != 0U
                    && !actual_type.dimensions.empty()
                    && actual_type.index_left
                        == actual_type.dimensions.front().first
                    && actual_type.index_right
                        == actual_type.dimensions.front().second
                    && actual_object.initial_value.type == actual_type;
                if (!supported_array) {
                    report(
                        "FSIM-ELAB-SVPORT-007",
                        "an instance-array scalar output requires a fixed "
                        "packed array actual",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                const auto [ordinal, instance_count]
                    = *context.array_position;
                const auto actual_count = element_count(actual_type);
                if (actual_count != instance_count
                    || ordinal >= actual_count
                    || actual_object.initial_value.elements.size()
                        != actual_count) {
                    report(
                        "FSIM-ELAB-SVPORT-007",
                        "an instance-array scalar output requires one actual "
                        "array element per instance",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                // Reuse the type-layout resolver for the formal scalar's
                // width, domain, signedness, and nominal identity.
                semantic::sv::TypeReference formal_element_array;
                formal_element_array.container_form
                    = semantic::sv::TypeForm::static_array;
                semantic::sv::PackedRange formal_element_range;
                formal_element_range.left = 0;
                formal_element_range.right = 0;
                formal_element_array.unpacked_dimensions.push_back(
                    std::move(formal_element_range));
                formal_element_array.container_element_types.push_back(
                    *formal_declaration.type);
                const auto formal_element_profile
                    = hierarchy_sv_type_layout_detail::
                        systemverilog_container_type(
                            *child_interface_specialization,
                            formal_element_array);
                // IEEE 1800-2017 6.22.2(c) makes packed arrays, structures,
                // and unions equivalent when their representation matches.
                // Keep enum identity strict because it is not in that rule.
                const auto is_packed_aggregate_nominal =
                    [](const ContainerType& profile,
                        const semantic::SpecializedHirUnit& specialization) {
                        const auto type = semantic::sv::nominal_index_type(
                            profile.element_nominal_type_id);
                        const auto definition = type
                            ? specialization.find_type(*type)
                            : std::nullopt;
                        if (!definition
                            || definition->systemverilog == nullptr) {
                            return false;
                        }
                        const auto form = definition->systemverilog->form;
                        return form
                                   == semantic::sv::TypeForm::packed_structure
                            || form
                                   == semantic::sv::TypeForm::packed_union;
                    };
                const auto same_element_profile =
                    [&is_packed_aggregate_nominal,
                        &working_specialization,
                        &child_interface_specialization](
                        const ContainerType& left,
                        const ContainerType& right) {
                        if (left.element_kind != right.element_kind
                            || left.scalar_kind != right.scalar_kind
                            || left.element_width != right.element_width
                            || left.two_state != right.two_state
                            || left.signed_elements
                                != right.signed_elements) {
                            return false;
                        }
                        if (left.element_nominal_type
                                == right.element_nominal_type
                            && left.element_nominal_type_id
                                == right.element_nominal_type_id) {
                            return true;
                        }
                        const auto has_nominal = [](const ContainerType&
                                                        profile) {
                            return !profile.element_nominal_type.empty()
                                || profile.element_nominal_type_id;
                        };
                        if (has_nominal(left)
                            && !is_packed_aggregate_nominal(
                                left, working_specialization)) {
                            return false;
                        }
                        return !has_nominal(right)
                            || is_packed_aggregate_nominal(
                                right, *child_interface_specialization);
                    };
                if (!formal_element_profile
                    || formal_element_profile->element_kind
                        != ContainerElementKind::Packed
                    || !same_element_profile(
                        actual_type, *formal_element_profile)) {
                    report(
                        "FSIM-ELAB-SVPORT-007",
                        "an instance-array scalar output requires an "
                        "identical packed element profile",
                        compiled_source_span(
                            *compiled_, binding.source));
                    return false;
                }
                const auto has_signal_backing = [&] {
                    auto object = *actual_container;
                    for (std::size_t depth = 0U;
                        depth < design_.container_objects_.size();
                        ++depth) {
                        if (!design_.container_element_alias_positions(object)
                                .empty()
                            || std::ranges::any_of(
                                design_.container_aggregate_signal_aliases_,
                                [object](const ContainerAggregateSignalAlias& alias) {
                                    return alias.object == object;
                                })) {
                            return true;
                        }
                        const auto direct_positions
                            = design_.container_alias_positions(object);
                        const auto direct_alias = direct_positions.empty()
                            ? design_.container_signal_aliases_.end()
                            : design_.container_signal_aliases_.begin()
                                + direct_positions.front();
                        if (direct_alias
                            != design_.container_signal_aliases_.end()) {
                            if (!direct_alias->writable
                                || direct_alias->signal
                                    >= design_.signal_info_.size()
                                || direct_alias->signal
                                    >= design_.signals_.size()) {
                                return true;
                            }
                            const auto& proxy_info
                                = design_.signal_info_[direct_alias->signal];
                            const auto& proxy_signal
                                = design_.signals_[direct_alias->signal];
                            // A variable array's aggregate bridge is writable
                            // through WriteContainerObjectElement, which
                            // commits only that element's packed slice. Net
                            // or resolved proxies still need element drivers.
                            return !proxy_info.systemverilog_net_type.empty()
                                || proxy_signal.resolution
                                    != ResolutionKind::none;
                        }
                        const auto& container_object
                            = design_.container_objects_[object];
                        if (!container_object.slice_alias) {
                            return false;
                        }
                        object = container_object.slice_alias->object;
                        if (object >= design_.container_objects_.size()) {
                            return true;
                        }
                    }
                    return true;
                };
                // This bridge writes variable-array storage only. A
                // signal-backed array needs per-element driver regions.
                if (!has_signal_backing()) {
                    const bool linear = actual_type.dimensions.size() > 1U;
                    const auto left
                        = static_cast<std::int64_t>(
                            actual_type.index_left);
                    const auto ordinal_offset
                        = static_cast<std::int64_t>(ordinal);
                    const auto index = linear ? ordinal_offset
                        : actual_type.index_left >= actual_type.index_right
                        ? left - ordinal_offset
                        : left + ordinal_offset;
                    if (index
                            < std::numeric_limits<std::int32_t>::min()
                        || index
                            > std::numeric_limits<std::int32_t>::max()) {
                        report(
                            "FSIM-ELAB-SVPORT-007",
                            "an instance-array output element index is out of range",
                            compiled_source_span(
                                *compiled_, binding.source));
                        return false;
                    }
                    scalar_array_output_element
                        = ScalarArrayOutputElement {
                            *actual_container,
                            static_cast<std::int32_t>(index),
                            linear,
                        };
                }
            }
        }
        if (direction == frontend::PortDirection::Output
            && direct_name_actual && actual_signal
            && formal_declaration.type
            && *actual_signal < design_.signal_info_.size()
            && *actual_signal < design_.signals_.size()) {
            const semantic::CompiledDesignResolver type_resolver {
                *child_interface_specialization
            };
            const auto effective_type
                = type_resolver.underlying_systemverilog_type(
                                   *formal_declaration.type,
                                   formal_declaration.scope)
                      .value_or(*formal_declaration.type);
            const auto& actual_info
                = design_.signal_info_[*actual_signal];
            const auto actual_native_resolution
                = native_resolution(actual_info);
            // A net of a user-defined nettype: the port is one of its
            // drivers (IEEE 1800-2023 23.3.3.7.1, 6.6.7).
            const auto supported_user_resolved_net
                = systemverilog_function_resolvers_.contains(*actual_signal)
                || systemverilog_unresolved_nettype_nets_.contains(
                    *actual_signal);
            // The unresolved uwire form remains single-driver checked by
            // validate_process_drivers(); it does not acquire a resolver.
            const auto single_driver_uwire
                = actual_info.systemverilog_net_kind
                == support::SystemVerilogNetKind::uwire;
            const auto formal_width
                = hierarchy_sv_type_layout_detail::
                    systemverilog_declaration_width(
                        *child_interface_specialization,
                        formal_declaration);
            const auto formal_domain
                = formal_declaration.type->four_state
                        || effective_type.four_state
                    ? frontend::ValueDomain::Logic4
                    : frontend::ValueDomain::Bit2;
            // A resolved VHDL std_logic signal reached through SystemVerilog
            // port nets is a net as well: each of its sources is one driver
            // (IEEE 1076-2019 14.7.3.2), so a variable port drives it once.
            // A net, of a built-in or user-defined net type, keeps the type's
            // name in systemverilog_net_type; empty means a variable.
            const auto vhdl_resolved_actual
                = actual_native_resolution != ResolutionKind::none
                && actual_info.systemverilog_net_type.empty()
                && actual_info.source_domain
                    == frontend::ValueDomain::Logic9
                && formal_domain != frontend::ValueDomain::Logic9;
            if (hierarchy_sv_ports_detail::is_simple_variable_output_port(
                    formal_declaration, effective_type)
                && (actual_native_resolution != ResolutionKind::none
                    || supported_user_resolved_net
                    || single_driver_uwire)
                && (!actual_info.systemverilog_net_type.empty()
                    || vhdl_resolved_actual)
                && formal_width && *formal_width != 0U
                && *formal_width == actual_info.width
                && (formal_domain == actual_info.source_domain
                    || vhdl_resolved_actual
                    || (formal_domain == frontend::ValueDomain::Bit2
                        && actual_info.source_domain
                            == frontend::ValueDomain::Logic4))) {
                // An output variable has its own initialized state. The
                // implicit port connection drives the resolved actual; it
                // does not alias the variable's storage onto that net.
                variable_output_actual_net = *actual_signal;
                actual_signal.reset();
            }
        }
        // A port whose actual has a different packed width cannot share the
        // actual's storage; it connects through an adapter that pads or
        // truncates like a continuous assignment (IEEE 1800-2017 23.3.3).
        // An inout of an instance array instead joins its own slice of
        // the actual net through a switch (23.3.3.5).
        const auto instance_array_inout
            = direction == frontend::PortDirection::Inout
            && context.array_position && context.array_position->second > 1U;
        std::optional<SignalId> inout_array_actual;
        // The adapter net this formal gets when its actual is an expression.
        std::optional<SignalId> formal_adapter_net;
        if (actual_signal && direct_name_actual && !interface_port
            && formal_declaration.type
            && (direction == frontend::PortDirection::Input
                || direction == frontend::PortDirection::Output
                || instance_array_inout)
            && *actual_signal < design_.signal_info_.size()) {
            const auto formal_width
                = hierarchy_sv_type_layout_detail::
                    systemverilog_declaration_width(
                        *child_interface_specialization,
                        formal_declaration);
            if (formal_width && *formal_width != 0U
                && *formal_width
                    != design_.signal_info_[*actual_signal].width) {
                if (instance_array_inout) {
                    inout_array_actual = actual_signal;
                }
                actual_signal.reset();
            }
        }
        if (!actual_signal && binding.expression
            && !interface_port && formal_declaration.type) {
            const auto width = hierarchy_sv_type_layout_detail::systemverilog_declaration_width(
                *child_interface_specialization,
                formal_declaration);
            const semantic::CompiledDesignResolver type_resolver {
                *child_interface_specialization
            };
            const auto effective_type
                = type_resolver.underlying_systemverilog_type(
                                   *formal_declaration.type,
                                   formal_declaration.scope)
                      .value_or(*formal_declaration.type);
            if (width && *width != 0U
                && design_.signals_.size()
                    <= std::numeric_limits<SignalId>::max()) {
                const auto id = static_cast<SignalId>(
                    design_.signals_.size());
                const auto adapter_name = child_path
                    + ".$actual_" + formal_declaration.name;
                const auto domain
                    = formal_declaration.type->four_state
                        || effective_type.four_state
                    ? frontend::ValueDomain::Logic4
                    : frontend::ValueDomain::Bit2;
                SignalInfo info;
                info.id = id;
                info.name = adapter_name;
                info.width = *width;
                info.type_name
                    = formal_declaration.type->target.spelling;
                info.source_domain = domain;
                info.systemverilog_scalar
                    = frontend::systemverilog_scalar_kind(
                        effective_type.builtin);
                if (info.systemverilog_scalar
                    == frontend::SystemVerilogScalarKind::None) {
                    info.systemverilog_scalar
                        = frontend::systemverilog_scalar_kind(
                            formal_declaration.type->builtin);
                }
                const auto adapter_scalar
                    = info.systemverilog_scalar;
                info.is_signed = semantic::systemverilog_type_signed(
                    *child_interface_specialization, *formal_declaration.type,
                    formal_declaration.scope);
                if (effective_type.packed_range) {
                    const auto& range
                        = *effective_type.packed_range;
                    const auto left = range.left_expression
                        ? child_interface_specialization
                              ->evaluate_integral_expression(
                                  *range.left_expression)
                        : range.left;
                    const auto right = range.right_expression
                        ? child_interface_specialization
                              ->evaluate_integral_expression(
                                  *range.right_expression)
                        : range.right;
                    if (left && right) {
                        info.packed_range = frontend::PackedRange {
                            *left, *right, range.descending
                        };
                    }
                }
                info.declaration_span = compiled_source_span(
                    *compiled_, binding.source);
                auto initial_value = PackedLogic4(
                    *width,
                    domain == frontend::ValueDomain::Logic4
                        ? Logic4::x
                        : Logic4::zero);
                if (variable_output_actual_net
                    && formal_declaration.initializer) {
                    const auto initial
                        = child_interface_specialization
                              ->evaluate_integral_expression(
                                  *formal_declaration.initializer);
                    if (!initial || *width > 64U) {
                        report(
                            "FSIM-ELAB-HIR-001",
                            "compiled initializer for '"
                                + formal_declaration.name
                                + "' is not a bounded integral value",
                            compiled_source_span(
                                *compiled_, formal_declaration.source));
                        return false;
                    }
                    initial_value = PackedLogic4::from_aval_bval(
                        *width,
                        static_cast<std::uint64_t>(*initial),
                        0U);
                }
                info.origin = support::GeneratedObjectOrigin::actual_adapter;
                formal_adapter_net = id;
                if (context.made_objects != nullptr) { // gate BE H5
                    context.made_objects->signals.push_back(
                        static_cast<SignalId>(design_.signal_info_.size()));
                }
                design_.signal_info_.push_back(std::move(info));
                design_.signals_.push_back(
                    runtime::simir::Signal {
                        adapter_name,
                        std::move(initial_value),
                        ResolutionKind::none,
                        value_kind(domain),
                        std::nullopt,
                        { StrengthRank::pull,
                            StrengthRank::pull },
                        std::nullopt,
                        std::nullopt,
                        adapter_scalar,
                    });
                design_.signal_by_name_.emplace(adapter_name, id);
                Lowerer actual_lowerer {
                    design_,
                    working_signals,
                    working_read_only_signals,
                    working_strings,
                    working_read_only_strings,
                    working_containers,
                    working_read_only_containers,
                    diagnostics_,
                };
                actual_lowerer.set_specialized_hir_unit(
                    &working_specialization);
                // Actuals are lowered in the instantiating occurrence (gate
                // BE H3).
                if (context.child_key) {
                    actual_lowerer.set_occurrence(context.child_key->parent);
                }
                if (context.package_signal) {
                    actual_lowerer.set_package_constant_signal(
                        context.package_signal);
                }
                if (context.package_container) {
                    actual_lowerer.set_package_container_object(
                        context.package_container);
                }
                if (context.package_string) {
                    actual_lowerer.set_package_string_object(
                        context.package_string);
                }
                actual_lowerer.set_systemverilog_interface_handles(
                    &systemverilog_interface_handles_, &systemverilog_interface_types_,
            &systemverilog_instance_specializations_,
            &systemverilog_interface_exports_,
            &systemverilog_design_element_instances_);
                actual_lowerer.set_occurrence_interface_tables(
                    &occurrence_interface_tables_);
                const auto append_adapter = [&](std::optional<Process> lowered) {
                    if (!lowered) {
                        return false;
                    }
                    lowered->language_standard = unit.standard;
                    lowered->compatibility_profile
                        = unit.compatibility_profile;
                    canonicalize_process_operations(*lowered);
                    child_boundary_processes.push_back(
                        lowered->id);
                    design_.append_process_record(
                        std::move(*lowered), actual_lowerer.occurrence());
                    return true;
                };
                const auto accepts_input
                    = direction == frontend::PortDirection::Input
                    || direction
                        == frontend::PortDirection::Inout;
                const auto produces_output
                    = direction == frontend::PortDirection::Output
                    || direction
                        == frontend::PortDirection::Inout;
                bool adapted = true;
                // An inout port whose actual is a constant select of a net
                // (`bus[0]`) is a bidirectional connection: a switch joins
                // the formal net to the selected bits, so drivers on either
                // side resolve together (IEEE 1800-2017 23.3.3.3). Copying
                // each way instead would hold an unknown value forever.
                auto inout_actual
                    = direction == frontend::PortDirection::Inout
                        && domain == frontend::ValueDomain::Logic4
                    ? actual_lowerer.hir_inout_actual(*binding.expression)
                    : std::nullopt;
                if (!inout_actual && inout_array_actual
                    && domain == frontend::ValueDomain::Logic4
                    && *width != 0U) {
                    const auto [ordinal, count] = *context.array_position;
                    if (design_.signal_info_[*inout_array_actual].width
                        == *width * count) {
                        inout_actual = std::vector {
                            Lowerer::HirInoutActual {
                                *inout_array_actual,
                                (count - 1U - ordinal) * *width,
                                *width,
                                0U,
                            },
                        };
                    }
                }
                const auto joinable = [&] {
                    if (!inout_actual) {
                        return false;
                    }
                    std::size_t total { };
                    for (const auto& piece : *inout_actual) {
                        if (piece.signal >= design_.signals_.size()
                            || native_resolution(
                                   design_.signal_info_[piece.signal])
                                != ResolutionKind::sv_wire
                            || piece.offset + piece.width
                                > design_.signals_[piece.signal]
                                      .initial_value.width()) {
                            return false;
                        }
                        total += piece.width;
                    }
                    return total == *width;
                }();
                if (joinable) {
                    design_.signal_info_[id].systemverilog_net_type
                        = std::string { support::systemverilog_net_kind_name(
                            support::SystemVerilogNetKind::wire) };
                    design_.signal_info_[id].systemverilog_net_kind
                        = support::SystemVerilogNetKind::wire;
                    auto& formal_signal = design_.signals_[id];
                    formal_signal.resolution = ResolutionKind::sv_wire;
                    formal_signal.initial_value
                        = PackedLogic4(*width, Logic4::z);
                    std::size_t ordinal { };
                    for (const auto& piece : *inout_actual) {
                        const auto process_index = design_.process_count();
                        const auto process_id
                            = static_cast<ProcessId>(process_index);
                        if (static_cast<std::size_t>(process_id)
                            != process_index) {
                            throw std::length_error {
                                "too many SimIR processes" };
                        }
                        Process process;
                        process.id = process_id;
                        process.name = adapter_name + ".$inout_"
                            + std::to_string(ordinal++);
                        process.origin
                            = support::GeneratedObjectOrigin::inout_adapter;
                        process.scheduling_domain
                            = ProcessSchedulingDomain::systemverilog;
                        process.switch_source = piece.signal;
                        process.switch_target = id;
                        process.switch_source_offset = piece.offset;
                        process.switch_target_offset = piece.formal_offset;
                        process.switch_width = piece.width;
                        process.switch_bidirectional = true;
                        process.initialize = false;
                        process.operations.emplace_back(Halt { });
                        child_boundary_processes.push_back(process.id);
                        // Made while binding the child's port in the
                        // instantiating occurrence (gate BE H5).
                        design_.append_process_record(std::move(process),
                            context.child_key
                                ? std::optional { context.child_key->parent }
                                : std::nullopt);
                    }
                    actual_signal = id;
                    adapted = false;
                }
                // An instance of an instance array connects to its own
                // slice of an actual as wide as all the instances' ports,
                // the leftmost instance to the leftmost bits (23.3.3.5).
                std::optional<std::pair<std::uint32_t, std::uint32_t>>
                    actual_slice;
                if (!joinable && !scalar_array_output_element
                    && context.array_position
                    && context.array_position->second > 1U) {
                    const auto [ordinal, count] = *context.array_position;
                    const auto natural = actual_lowerer.hir_actual_width(
                        *binding.expression);
                    if (natural && *width != 0U
                        && *natural == *width * count
                        && *natural <= std::numeric_limits<std::uint32_t>::max()) {
                        actual_slice = std::pair {
                            static_cast<std::uint32_t>(
                                (count - 1U - ordinal) * *width),
                            static_cast<std::uint32_t>(*width),
                        };
                    }
                }
                if (scalar_array_output_element) {
                    // A scalar output of an instance array writes the
                    // matching declared-order element of an unpacked
                    // variable actual. Writing through a slice view lets
                    // the existing ContainerSliceAlias path propagate the
                    // element to the connected parent array.
                    Process element_output;
                    const auto process_index = design_.process_count();
                    element_output.id = static_cast<ProcessId>(process_index);
                    if (static_cast<std::size_t>(element_output.id)
                        != process_index) {
                        throw std::length_error {
                            "too many SimIR processes" };
                    }
                    element_output.name
                        = adapter_name + ".$array_element_output";
                    element_output.origin = support::GeneratedObjectOrigin::
                        array_element_output_adapter;
                    element_output.language_standard = unit.standard;
                    element_output.compatibility_profile
                        = unit.compatibility_profile;
                    element_output.scheduling_domain
                        = ProcessSchedulingDomain::systemverilog;
                    element_output.static_sensitivity.push_back({
                        id, EdgeKind::any
                    });
                    element_output.operations.emplace_back(
                        ReadSignal { 0U, SignalRef::direct(id) });
                    element_output.operations.emplace_back(LoadConstant {
                        1U,
                        PackedLogic4::from_aval_bval(
                            32U,
                            static_cast<std::uint32_t>(
                                scalar_array_output_element->index),
                            0U),
                    });
                    element_output.operations.emplace_back(
                        WriteContainerObjectElement {
                            scalar_array_output_element->object,
                            1U,
                            0U,
                            !scalar_array_output_element->linear,
                            scalar_array_output_element->linear,
                            false,
                            std::nullopt,
                            std::nullopt,
                            { },
                            { },
                        });
                    element_output.operations.emplace_back(
                        WaitSensitivity { });
                    element_output.operations.emplace_back(Jump { 0U });
                    element_output.register_count = 2U;
                    element_output.register_value_kinds.push_back(
                        design_.signals_[id].value_kind);
                    element_output.register_value_kinds.push_back(
                        ValueKind::logic4);
                    adapted = append_adapter(
                        std::optional<Process> {
                            std::move(element_output) });
                    if (adapted) {
                        actual_signal = id;
                    }
                }
                if (!joinable && accepts_input) {
                    adapted = append_adapter(
                        actual_lowerer.lower_hir_input_actual(
                            *binding.expression,
                            id,
                            source_language,
                            working_path,
                            concurrent_order++,
                            std::nullopt,
                            actual_slice));
                }
                if (adapted && produces_output && !actual_signal) {
                    adapted = append_adapter(
                        actual_lowerer.lower_hir_output_actual(
                            id,
                            *binding.expression,
                            source_language,
                            working_path,
                            concurrent_order++,
                            actual_slice));
                }
                if (adapted && !actual_signal) {
                    actual_signal = id;
                }
            }
        }
        if (!actual_signal) {
            report(
                "FSIM-ELAB-HIR-001",
                "compiled port actual '" + actual_name
                    + "' is not a signal in '"
                    + std::string { working_path } + "'",
                compiled_source_span(*compiled_, binding.source));
            return false;
        }
        if (formal_declaration.type
            && *actual_signal < design_.signal_info_.size()) {
            const semantic::CompiledDesignResolver type_resolver {
                *child_interface_specialization
            };
            const auto effective_type
                = type_resolver.underlying_systemverilog_type(
                                   *formal_declaration.type,
                                   formal_declaration.scope)
                      .value_or(*formal_declaration.type);
            auto formal_scalar
                = frontend::systemverilog_scalar_kind(
                    effective_type.builtin);
            if (formal_scalar
                == frontend::SystemVerilogScalarKind::None) {
                formal_scalar
                    = frontend::systemverilog_scalar_kind(
                        formal_declaration.type->builtin);
            }
            if (interface_port) {
                formal_scalar
                    = frontend::SystemVerilogScalarKind::Chandle;
            }
            const auto actual_scalar
                = design_.signal_info_[*actual_signal]
                      .systemverilog_scalar;
            if (formal_scalar != actual_scalar
                && (formal_scalar
                        != frontend::SystemVerilogScalarKind::None
                    || actual_scalar
                        != frontend::SystemVerilogScalarKind::None)) {
                report(
                    "FSIM-ELAB-BIND-019",
                    "incompatible SystemVerilog scalar types on '"
                        + child_path + "."
                        + formal_declaration.name + "'",
                    compiled_source_span(
                        *compiled_, binding.source));
                return false;
            }
        }
        const auto& parent_signal = named_actual;
        if (!interface_port && variable_output_actual_net
            && parent_signal
            && *parent_signal == *variable_output_actual_net) {
            note_boundary_driver(
                *variable_output_actual_net,
                external_binding,
                child_path + "." + formal_declaration.name,
                compiled_source_span(*compiled_, binding.source));
        } else if (!interface_port
            && (direction == frontend::PortDirection::Output
                || direction == frontend::PortDirection::Inout)
            && parent_signal
            && *parent_signal == *actual_signal) {
            note_boundary_driver(
                *actual_signal,
                external_binding,
                child_path + "." + formal_declaration.name,
                compiled_source_span(*compiled_, binding.source));
        }
        // A pull port (`inout tri0 z`) merged with a plain wire or tri
        // actual makes the merged net that pull type (IEEE 1800-2017
        // 23.3.3.7, Table 23-1).
        if (!interface_port && formal_declaration.type
            && *actual_signal < design_.signals_.size()
            && *actual_signal < design_.signal_info_.size()) {
            using NetKind = support::SystemVerilogNetKind;
            // The formal's built-in net type (IEEE 1800-2023 6.7); a
            // user-defined nettype has none.
            const auto formal_net
                = formal_declaration.type->systemverilog_net_type.empty()
                ? formal_declaration.type->net_kind
                : formal_declaration.type->net_type_kind;
            auto& merged = design_.signals_[*actual_signal];
            auto& merged_info = design_.signal_info_[*actual_signal];
            // A port whose actual is an expression has its own net, of the
            // port's net type (23.3.3.7).
            // A net, of a built-in or user-defined net type, keeps the type's
            // name in systemverilog_net_type; empty means a variable.
            const bool formal_own_net
                = merged_info.systemverilog_net_type.empty()
                && (merged_info.name
                        == child_path + "." + formal_declaration.name
                    || formal_adapter_net == *actual_signal);
            if ((formal_net == NetKind::tri0 || formal_net == NetKind::tri1)
                && !merged.implicit_driver
                && (merged_info.systemverilog_net_kind == NetKind::wire
                    || merged_info.systemverilog_net_kind == NetKind::tri
                    || formal_own_net)) {
                const auto pull = formal_net == NetKind::tri0
                    ? Logic4::zero : Logic4::one;
                merged.implicit_driver = pull;
                merged.initial_value = PackedLogic4 {
                    merged.initial_value.width(), pull };
                merged_info.systemverilog_net_type = std::string {
                    support::systemverilog_net_kind_name(formal_net)
                };
                merged_info.systemverilog_net_kind = formal_net;
            }
            // A supply port makes the merged net that supply type, whatever
            // the actual's net type other than the other supply (Table
            // 23-1).
            if ((formal_net == NetKind::supply0 || formal_net == NetKind::supply1)
                && merged_info.systemverilog_net_kind != NetKind::supply0
                && merged_info.systemverilog_net_kind != NetKind::supply1) {
                const auto supply = formal_net == NetKind::supply0
                    ? Logic4::zero : Logic4::one;
                merged.implicit_driver = supply;
                merged.implicit_drive_strength = {
                    StrengthRank::supply, StrengthRank::supply
                };
                merged.initial_value = PackedLogic4 {
                    merged.initial_value.width(), supply };
                merged_info.systemverilog_net_type = std::string {
                    support::systemverilog_net_kind_name(formal_net)
                };
                merged_info.systemverilog_net_kind = formal_net;
            }
        }
        // An output variable port shares its actual variable's storage; the
        // port's declaration initializer is that variable's value at time
        // zero (IEEE 1800-2017 23.2.2.3, 6.8).
        if (!interface_port
            && direction == frontend::PortDirection::Output
            && formal_declaration.initializer
            && *actual_signal < design_.signals_.size()
            && *actual_signal < design_.signal_info_.size()
            && design_.signal_info_[*actual_signal]
                   .systemverilog_net_type.empty()) {
            // A net, of a built-in or user-defined net type, keeps the type's
            // name in systemverilog_net_type; empty means a variable.
            std::string constant_error;
            if (const auto constant = evaluate_hir_systemverilog_constant(
                    *child_interface_specialization,
                    *formal_declaration.initializer, constant_error)) {
                auto& merged = design_.signals_[*actual_signal];
                const auto width = merged.initial_value.width();
                auto initial = PackedLogic4(width, Logic4::zero);
                for (std::size_t bit { };
                     bit < width && bit < constant->packed.width(); ++bit) {
                    initial.set(bit, constant->packed.get(bit));
                }
                if (constant->signed_value && constant->packed.width() != 0U) {
                    const auto sign = constant->packed.get(
                        constant->packed.width() - 1U);
                    for (auto bit = constant->packed.width(); bit < width;
                         ++bit) {
                        initial.set(bit, sign);
                    }
                }
                merged.initial_value = std::move(initial);
            }
        }
        child_aliases.assign_storage(
            systemverilog_object_key(formal_declaration.id), *actual_signal);
        if (!child_aliases.emplace(
                              formal_declaration.name, *actual_signal)
                .second) {
            report(
                "FSIM-ELAB-HIR-001",
                "duplicate compiled port binding for '"
                    + formal_declaration.name + "'",
                compiled_source_span(*compiled_, binding.source));
            return false;
        }
    }

    return true;
}

} // namespace fsim::elaboration
