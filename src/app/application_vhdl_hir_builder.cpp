// SPDX-License-Identifier: Apache-2.0
#include "application_vhdl_hir_internal.hpp"
#include "application_internal.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <set>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {

VhdlHirBuilder::VhdlHirBuilder(semantic::Model& model, vh::Hir& hir)
    : model_(model)
    , hir_(hir)
{
    for (const auto& value : model_.values()) {
        values_by_lookup_key_.try_emplace(
            ValueLookupKey { value.scope, value.source,
                support::canonical_vhdl_spelling(value.name) },
            value.id);
    }
}

void VhdlHirBuilder::add_design(const frontend::ParsedDesign& parsed)
{
    profile_compatible_ = parsed.vhdl_profile_compatible;
    for (std::size_t index = 0; index < parsed.units.size(); ++index) {
        const auto& unit = parsed.units[index];
        if (unit.language == frontend::Language::Vhdl2008) {
            add_unit(unit, semantic::UnitId::from_index(static_cast<std::uint32_t>(index)));
        }
    }
    // The mode views are composed after name analysis, on the names it
    // stores (compose_vhdl_mode_views; gate BD2 K3).
    link_deferred_package_constants(parsed);
    rebuild_overload_sets();
    mark_foreign_subprograms();
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_parameter(
    const frontend::ParameterDeclaration& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    vh::DeclarationForm form = vh::DeclarationForm::generic_constant;
    semantic::DeclarationKind kind = semantic::DeclarationKind::generic;
    switch (input.kind) {
    case frontend::ParameterKind::Type:
        form = vh::DeclarationForm::generic_type;
        kind = semantic::DeclarationKind::type;
        break;
    case frontend::ParameterKind::Function:
        form = vh::DeclarationForm::generic_function;
        kind = semantic::DeclarationKind::function;
        break;
    case frontend::ParameterKind::Procedure:
        form = vh::DeclarationForm::generic_procedure;
        kind = semantic::DeclarationKind::procedure;
        break;
    case frontend::ParameterKind::Package:
        form = vh::DeclarationForm::generic_package;
        kind = semantic::DeclarationKind::package_instance;
        break;
    case frontend::ParameterKind::Value:
        if (input.local) {
            form = vh::DeclarationForm::constant;
            kind = semantic::DeclarationKind::constant;
        }
        break;
    }
    const auto id = add_declaration_record(
        scope, form, kind, input.name, input.span, parent);
    auto& output = declaration(id);
    output.local = input.local;
    output.deferred = input.vhdl_deferred;
    output.object_class = vhdl_object_class(input.object_class);
    output.direction = vhdl_direction(input.direction);
    output.subtype = subtype(input.type, input.span, scope, output.origin);
    if (input.default_type) {
        output.default_type = subtype(
            *input.default_type, input.span, scope, output.origin);
    }
    if (input.kind == frontend::ParameterKind::Type) {
        output.declared_type = ensure_type(
            input.name,
            scope,
            semantic::TypeKind::declaration,
            *output.subtype,
            output.source,
            output.origin);
    } else if (input.kind == frontend::ParameterKind::Value) {
        output.declared_value = ensure_value(
            input.name,
            scope,
            input.local ? semantic::ValueKind::constant
                        : semantic::ValueKind::parameter,
            *output.subtype,
            output.source,
            output.origin);
        if (input.default_value.valid()) {
            output.initializer = expression(
                input.default_value, scope, output.origin);
        }
    }
    if (input.function_profile) {
        const auto parameter_origin = output.origin;
        const auto parameter_source = output.source;
        const auto profile_scope = nested_scope(
            scope, input.name, parameter_source, parameter_origin);
        vh::CallableProfile profile;
        profile.function = true;
        profile.pure = input.function_profile->pure;
        profile.defined = false;
        if (input.function_profile->default_name) {
            profile.default_callable = name(
                *input.function_profile->default_name,
                input.function_profile->span,
                scope);
        }
        profile.default_box = input.function_profile->default_box;
        profile.return_type = subtype(
            input.function_profile->return_type,
            input.function_profile->span,
            profile_scope,
            parameter_origin);
        for (const auto& argument : input.function_profile->arguments) {
            profile.formals.push_back(add_function_argument(
                argument, profile_scope, parameter_origin));
        }
        auto& updated = declaration(id);
        updated.nested_scope = profile_scope;
        updated.children = profile.formals;
        updated.callable = std::move(profile);
    } else if (input.procedure_profile) {
        const auto parameter_origin = output.origin;
        const auto parameter_source = output.source;
        const auto profile_scope = nested_scope(
            scope, input.name, parameter_source, parameter_origin);
        vh::CallableProfile profile;
        profile.function = false;
        profile.defined = false;
        if (input.procedure_profile->default_name) {
            profile.default_callable = name(
                *input.procedure_profile->default_name,
                input.procedure_profile->span,
                scope);
        }
        profile.default_box = input.procedure_profile->default_box;
        for (const auto& argument : input.procedure_profile->arguments) {
            profile.formals.push_back(add_procedure_argument(
                argument, profile_scope, parameter_origin));
        }
        auto& updated = declaration(id);
        updated.nested_scope = profile_scope;
        updated.children = profile.formals;
        updated.callable = std::move(profile);
    } else if (input.package_profile) {
        vh::PackageProfile profile;
        profile.template_name = name(
            input.package_profile->template_name,
            input.package_profile->span,
            scope);
        profile.generic_map = associations(
            input.package_profile->generic_map, scope, output.origin);
        profile.generic_map_box = input.package_profile->generic_map_box;
        declaration(id).package = std::move(profile);
    }
    // The anonymous parts of a classified generic type are interface types
    // of the generic clause's region (6.5.3).
    if (input.kind == frontend::ParameterKind::Type && declaration(id).subtype
        && !declaration(id).subtype->unspecified_components.empty()) {
        auto subtype = *declaration(id).subtype;
        add_interface_type_parts(subtype, input.type, scope, declaration(id).origin);
        declaration(id).subtype = std::move(subtype);
    }
    return id;
}

void VhdlHirBuilder::add_interface_type_parts(vh::SubtypeIndication& owner,
    const frontend::Type& written, const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    if (!written.vhdl_unspecified
        || written.vhdl_unspecified->component_types.size()
            != owner.unspecified_components.size()) {
        return;
    }
    for (std::size_t index = 0U; index < owner.unspecified_components.size(); ++index) {
        auto& part = owner.unspecified_components[index];
        const auto& written_part = written.vhdl_unspecified->component_types[index];
        if (part.unspecified_class == vh::UnspecifiedTypeClass::none
            || !written_part.vhdl_unspecified) {
            continue; // a named part: its written type mark
        }
        add_interface_type_parts(part, written_part, scope, parent);
        // No name: not visible (12.3); the part's mark selects it. Its span
        // is the part's own text (`type is private`).
        const auto part_id = add_declaration_record(scope,
            vh::DeclarationForm::interface_type_part,
            semantic::DeclarationKind::type, std::string { },
            written_part.vhdl_unspecified->span, parent);
        const auto part_type = model_.add_type(scope,
            semantic::TypeKind::declaration, std::string { }, part.type_mark,
            declaration(part_id).source, declaration(part_id).origin);
        declaration(part_id).subtype = part;
        declaration(part_id).declared_type = part_type;
        vh::Name mark;
        mark.selected = part_id;
        mark.analyzed = true;
        part.written_type_mark = std::move(mark);
        part.type_mark.target = part_type;
    }
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_generate_parameter(
    const std::string_view name, const frontend::SourceSpan& span,
    const semantic::ScopeId scope, const semantic::OriginId parent)
{
    // Declared by the generate statement's header, before its body.
    auto declared_span = span;
    declared_span.end = declared_span.begin;
    const auto parameter_source = source(declared_span);
    const auto parameter_origin = origin(parameter_source, parent, name);
    const auto id = model_.add_declaration(scope,
        semantic::DeclarationKind::constant, std::string { name },
        parameter_source, parameter_origin);
    // The parameter's type is that of its discrete range (11.8), which the
    // compile-time typing stores on the mark; the HIR starts from the
    // INTEGER placeholder a loop parameter also starts from (10.10).
    frontend::Type integer_type;
    integer_type.domain = frontend::ValueDomain::Integer;
    integer_type.spelling = "integer";
    integer_type.is_signed = true;
    vh::Declaration output;
    output.id = id;
    output.scope = scope;
    output.form = vh::DeclarationForm::generate_parameter;
    output.name = name;
    output.source = parameter_source;
    output.origin = parameter_origin;
    output.object_class = vh::ObjectClass::constant;
    vh::SubtypeIndication subtype;
    subtype.type_mark = type_reference(integer_type, declared_span, scope);
    // A range the typing leaves undecided (not discrete: 11.8 makes it an
    // error at elaboration) keeps STANDARD INTEGER as a stored STANDARD row,
    // no written name, as a loop parameter's does (10.10).
    vh::Name integer_mark;
    integer_mark.standard = support::StandardDeclaration::integer;
    integer_mark.analyzed = true;
    subtype.written_type_mark = std::move(integer_mark);
    subtype.provided_type = vh::ProvidedType::integer;
    subtype.domain = vh::ValueDomain::integer;
    subtype.signed_value = true;
    // No model value: the parameter has no storage; each elaborated
    // iteration binds its value (14.5.3).
    output.subtype = subtype;
    hir_.mutable_declarations().push_back(std::move(output));
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_signal(
    const frontend::SignalDeclaration& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_object(
        input,
        scope,
        parent,
        input.is_port ? vh::DeclarationForm::port
                      : vh::DeclarationForm::signal,
        input.is_port ? semantic::DeclarationKind::port
                      : semantic::DeclarationKind::signal,
        input.is_port ? semantic::ValueKind::port
                      : semantic::ValueKind::signal,
        input.vhdl_variable_port ? vh::ObjectClass::variable
                                 : vh::ObjectClass::signal,
        vhdl_direction(input.direction),
        input.default_value);
    declaration(id).linkage = input.vhdl_linkage;
    declaration(id).formal_conversion_signal = input.vhdl_formal_conversion_signal;
    declaration(id).guarded_kind = input.vhdl_guarded_kind;
    attach_interface_view(id, input, scope);
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_variable(
    const frontend::VariableDeclaration& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto form = input.vhdl_file
        ? vh::DeclarationForm::file
        : vh::DeclarationForm::variable;
    const auto id = add_object(
        input,
        scope,
        parent,
        form,
        input.vhdl_file ? semantic::DeclarationKind::file
                        : semantic::DeclarationKind::variable,
        semantic::ValueKind::variable,
        input.vhdl_file ? vh::ObjectClass::file
                        : vh::ObjectClass::variable,
        vh::Direction::unknown,
        input.initializer);
    declaration(id).shared = input.vhdl_shared;
    declaration(id).local = input.vhdl_private;
    if (input.vhdl_file_open_kind) {
        declaration(id).file_open_kind = expression(
            *input.vhdl_file_open_kind, scope,
            declaration(id).origin);
    }
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_alias(
    const frontend::SignalAliasDeclaration& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_declaration_record(
        scope,
        vh::DeclarationForm::alias,
        semantic::DeclarationKind::alias,
        input.name,
        input.span,
        parent);
    auto& output = declaration(id);
    if (!input.type.spelling.empty() || !input.type.named_type.empty()) {
        output.subtype
            = subtype(input.type, input.span, scope, output.origin);
    }
    output.direction = vhdl_direction(input.direction);
    output.alias_target = name(input.actual, input.span, scope);
    if (input.signature) {
        const auto origin = output.origin;
        declaration(id).alias_signature
            = signature(*input.signature, input.span, scope, origin);
    }
    if (input.actual_expression) {
        // An element or slice target is kept as the alias's expression.
        const auto target = expression(
            *input.actual_expression, scope, declaration(id).origin);
        declaration(id).initializer = target;
    }
    return id;
}

[[nodiscard]] std::vector<vh::Association> VhdlHirBuilder::associations(
    const std::vector<frontend::ParameterOverride>& inputs,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    std::vector<vh::Association> result;
    result.reserve(inputs.size());
    for (const auto& input : inputs) {
        vh::Association output;
        output.source = source(input.span);
        if (input.name) {
            output.formal = name(*input.name, input.span, scope);
        }
        if (input.default_box) {
            output.kind = vh::AssociationKind::default_box;
        } else if (input.type_value) {
            output.kind = vh::AssociationKind::type;
            output.type = subtype(
                *input.type_value, input.span, scope, parent);
        } else {
            output.kind = vh::AssociationKind::expression;
            output.expression = expression(input.value, scope, parent);
        }
        result.push_back(std::move(output));
    }
    return result;
}

[[nodiscard]] semantic::InstanceId VhdlHirBuilder::add_instance(
    const frontend::Instance& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto instance_source = source(input.span);
    semantic::InstanceId id;
    // BD2 E1 R2: the first model instance with (scope, source, name), from
    // the local map (model instances only grow).
    catch_up_model_instances();
    if (const auto found = lookups_.model_instance_by_key.find(
            LookupKey { scope.value(), instance_source.value(), input.name });
        found != lookups_.model_instance_by_key.end()) {
        id = found->second;
    }
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 scan of the model
        // instances (first record with the key).
        semantic::InstanceId old_id;
        for (const auto& instance : model_.instances()) {
            if (instance.scope == scope && instance.source == instance_source
                && instance.name == input.name) {
                old_id = instance.id;
                break;
            }
        }
        if (old_id != id) {
            semantic::detail::lookup_shadow_mismatch(
                "application_vhdl_hir_builder.cpp:add_instance: model "
                "instance by (scope, source, name)");
        }
    }
    const auto instance_origin = origin(
        instance_source, parent, input.name);
    if (!id.valid()) {
        id = model_.add_instance(scope, input.name, input.unit_name,
            instance_source, instance_origin);
    }
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find.
        const bool old_present = std::ranges::find(
                                     hir_.instances(), id, &vh::Instance::id)
            != hir_.instances().end();
        if (old_present != (hir_.find_instance(id) != nullptr)) {
            semantic::detail::lookup_shadow_mismatch(
                "application_vhdl_hir_builder.cpp:add_instance: HIR "
                "instance by id");
        }
    }
    if (hir_.find_instance(id) != nullptr) {
        return id;
    }
    vh::Instance output;
    output.id = id;
    output.scope = scope;
    output.target = name(input.unit_name, input.span, scope);
    if (!input.vhdl_unit_name_spelling.empty()) {
        output.target.spelling = input.vhdl_unit_name_spelling;
        if (!input.vhdl_architecture_name_spelling.empty()) {
            output.target.spelling += '(';
            output.target.spelling += input.vhdl_architecture_name_spelling;
            output.target.spelling += ')';
        }
    }
    output.name = input.name;
    output.generic_map = associations(
        input.parameter_overrides, scope, instance_origin);
    output.port_map = associations(
        input.connections, scope, instance_origin);
    output.component = input.vhdl_component_instance;
    output.configuration = input.vhdl_configuration_instance;
    output.source = instance_source;
    output.origin = instance_origin;
    hir_.mutable_instances().push_back(std::move(output));
    return id;
}

[[nodiscard]] std::vector<vh::Association> VhdlHirBuilder::associations(
    const std::vector<frontend::PortConnection>& inputs,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    std::vector<vh::Association> result;
    result.reserve(inputs.size());
    for (const auto& input : inputs) {
        vh::Association output;
        output.source = source(input.span);
        if (input.port) {
            output.formal = name(*input.port, input.span, scope);
        }
        switch (input.kind) {
        case frontend::PortActualKind::Open:
            output.kind = vh::AssociationKind::open;
            break;
        case frontend::PortActualKind::Default:
            output.kind = vh::AssociationKind::default_box;
            break;
        case frontend::PortActualKind::Expression:
            output.kind = vh::AssociationKind::expression;
            output.expression = expression(input.value, scope, parent);
            break;
        }
        result.push_back(std::move(output));
    }
    return result;
}

[[nodiscard]] semantic::ScopeId VhdlHirBuilder::nested_scope(
    const semantic::ScopeId parent_scope,
    const std::string_view scope_name,
    const semantic::SourceSpanId span,
    const semantic::OriginId scope_origin,
    const semantic::ScopeRole role)
{
    return model_.add_scope(
        scope_unit(parent_scope),
        parent_scope,
        std::string { scope_name },
        span,
        scope_origin,
        role);
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_function_argument(
    const frontend::FunctionArgument& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    return add_object(
        input,
        scope,
        parent,
        vh::DeclarationForm::port,
        semantic::DeclarationKind::port,
        semantic::ValueKind::parameter,
        input.vhdl_file ? vh::ObjectClass::file
            : input.vhdl_signal ? vh::ObjectClass::signal
                                : vh::ObjectClass::constant,
        vhdl_direction(input.direction),
        input.default_value);
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_procedure_argument(
    const frontend::ProcedureArgument& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_object(
        input,
        scope,
        parent,
        vh::DeclarationForm::port,
        semantic::DeclarationKind::port,
        semantic::ValueKind::parameter,
        vhdl_object_class(input.object_class),
        vhdl_direction(input.direction),
        input.default_value);
    attach_interface_view(id, input, scope);
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_component_port(
    const frontend::VhdlComponentPort& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_object(
        input,
        scope,
        parent,
        vh::DeclarationForm::port,
        semantic::DeclarationKind::port,
        semantic::ValueKind::port,
        vh::ObjectClass::signal,
        vhdl_direction(input.direction),
        input.default_value);
    attach_interface_view(id, input, scope);
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_component(
    const frontend::VhdlComponentDeclaration& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_declaration_record(
        scope,
        vh::DeclarationForm::component,
        semantic::DeclarationKind::component,
        input.name,
        input.span,
        parent);
    const auto declaration_span = declaration(id).source;
    const auto declaration_origin = declaration(id).origin;
    const auto component_scope = nested_scope(
        scope, input.name, declaration_span, declaration_origin);
    vh::ComponentProfile profile;
    profile.end_name = input.end_name;
    profile.owner_library = input.owner_library;
    profile.owner_name = input.owner_name;
    profile.scope_path = input.scope_path;
    for (const auto& generic : input.generics) {
        profile.generics.push_back(add_parameter(
            generic, component_scope, declaration_origin));
    }
    for (const auto& port : input.ports) {
        profile.ports.push_back(add_component_port(
            port, component_scope, declaration_origin));
    }
    auto& output = declaration(id);
    output.nested_scope = component_scope;
    output.children = profile.generics;
    output.children.insert(
        output.children.end(), profile.ports.begin(), profile.ports.end());
    output.component = std::move(profile);
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_package_instance(
    const frontend::PackageInstantiation& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_declaration_record(
        scope,
        vh::DeclarationForm::package_instance,
        semantic::DeclarationKind::package_instance,
        input.name,
        input.span,
        parent);
    const auto declaration_origin = declaration(id).origin;
    vh::PackageProfile profile;
    profile.template_name = name(input.template_name, input.span, scope);
    profile.generic_map = associations(
        input.generic_map, scope, declaration_origin);
    profile.generic_map_box = input.generic_map_box;
    declaration(id).package = std::move(profile);
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_local_package(
    const frontend::DesignUnit& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    // A package declaration or body that is a declarative item (IEEE
    // 1076-2019 4.7, 4.8, 11.2): a declaration of this region, its generic
    // clause and declarations in a nested region of its own (12.1).
    const bool body = !input.primary_name.empty();
    const auto id = add_declaration_record(
        scope,
        body ? vh::DeclarationForm::package_body
             : vh::DeclarationForm::package_declaration,
        semantic::DeclarationKind::package,
        input.name,
        input.span,
        parent);
    const auto declaration_span = declaration(id).source;
    const auto declaration_origin = declaration(id).origin;
    const auto package_scope = nested_scope(
        scope, input.name, declaration_span, declaration_origin);
    std::vector<semantic::DeclarationId> children;
    queue_unit_declarations(input, package_scope, declaration_origin, children);
    auto& output = declaration(id);
    output.nested_scope = package_scope;
    output.children = std::move(children);
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_attribute(
    const frontend::VhdlAttributeDeclaration& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_declaration_record(
        scope,
        input.specification
            ? vh::DeclarationForm::attribute_specification
            : vh::DeclarationForm::attribute_declaration,
        semantic::DeclarationKind::attribute,
        input.name,
        input.span,
        parent);
    const auto declaration_origin = declaration(id).origin;
    vh::AttributeProfile profile;
    profile.specification = input.specification;
    if (!input.specification) {
        profile.subtype = subtype(
            input.type, input.span, scope, declaration_origin);
    } else {
        profile.designator = name(input.name, input.span, scope);
        profile.entity_class = input.entity_class;
        profile.entity_class_kind = input.entity_class_kind;
        profile.name_list = input.name_list;
        for (const auto& entity_name : input.entity_names) {
            profile.entity_names.push_back(name(entity_name, input.span, scope));
        }
        if (input.value.valid()) {
            profile.value = expression(input.value, scope, declaration_origin);
        }
    }
    declaration(id).attribute = std::move(profile);
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_group(
    const frontend::VhdlGroupDeclaration& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_declaration_record(
        scope,
        input.template_declaration ? vh::DeclarationForm::group_template
                                   : vh::DeclarationForm::group_instance,
        semantic::DeclarationKind::group,
        input.name,
        input.span,
        parent);
    vh::GroupProfile profile;
    profile.template_declaration = input.template_declaration;
    if (!input.template_name.empty()) {
        profile.template_name = name(input.template_name, input.span, scope);
    }
    for (const auto& entry : input.entries) {
        profile.entries.push_back(name(entry, input.span, scope));
    }
    declaration(id).group = std::move(profile);
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_generic_function_instance(
    const frontend::GenericSubprogramInstantiation& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_declaration_record(
        scope,
        vh::DeclarationForm::generic_function_instance,
        semantic::DeclarationKind::function,
        input.name,
        input.span,
        parent);
    const auto declaration_origin = declaration(id).origin;
    vh::PackageProfile profile;
    profile.template_name = name(input.template_name, input.span, scope);
    profile.generic_map = associations(
        input.generic_map, scope, declaration_origin);
    profile.generic_map_box = input.generic_map_box;
    declaration(id).package = std::move(profile);
    // The signature selecting an overloaded template.
    if (input.template_signature) {
        declaration(id).alias_signature = signature(
            *input.template_signature, input.span, scope, declaration_origin);
    }
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_generic_procedure_instance(
    const frontend::GenericSubprogramInstantiation& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_generic_function_instance(input, scope, parent);
    declaration(id).form = vh::DeclarationForm::generic_procedure_instance;
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_generic_function_template(
    const frontend::GenericFunctionTemplate& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_declaration_record(
        scope,
        vh::DeclarationForm::generic_function_template,
        semantic::DeclarationKind::function,
        input.function.name,
        input.span,
        parent);
    const auto declaration_span = declaration(id).source;
    const auto declaration_origin = declaration(id).origin;
    const auto template_scope = nested_scope(
        scope, input.function.name, declaration_span, declaration_origin);
    std::vector<semantic::DeclarationId> children;
    add_children(
        input.generic_parameters,
        template_scope,
        declaration_origin,
        children,
        &VhdlHirBuilder::add_parameter);
    children.push_back(add_function(
        input.function, template_scope, declaration_origin));
    auto& output = declaration(id);
    output.nested_scope = template_scope;
    output.children = std::move(children);
    return id;
}

[[nodiscard]] semantic::DeclarationId VhdlHirBuilder::add_generic_procedure_template(
    const frontend::GenericProcedureTemplate& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    const auto id = add_declaration_record(
        scope,
        vh::DeclarationForm::generic_procedure_template,
        semantic::DeclarationKind::procedure,
        input.procedure.name,
        input.span,
        parent);
    const auto declaration_span = declaration(id).source;
    const auto declaration_origin = declaration(id).origin;
    const auto template_scope = nested_scope(
        scope, input.procedure.name, declaration_span, declaration_origin);
    std::vector<semantic::DeclarationId> children;
    add_children(
        input.generic_parameters,
        template_scope,
        declaration_origin,
        children,
        &VhdlHirBuilder::add_parameter);
    children.push_back(add_procedure(
        input.procedure, template_scope, declaration_origin));
    auto& output = declaration(id);
    output.nested_scope = template_scope;
    output.children = std::move(children);
    return id;
}

[[nodiscard]] vh::BindingIndication VhdlHirBuilder::binding(
    const frontend::VhdlBindingIndication& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    vh::BindingIndication output;
    switch (input.kind) {
    case frontend::VhdlBindingAspectKind::Entity:
        output.kind = vh::BindingKind::entity;
        break;
    case frontend::VhdlBindingAspectKind::Configuration:
        output.kind = vh::BindingKind::configuration;
        break;
    case frontend::VhdlBindingAspectKind::Open:
        output.kind = vh::BindingKind::open;
        break;
    }
    output.entity = name(input.entity_name, input.span, scope);
    output.architecture = input.architecture_name;
    output.configuration = name(
        input.configuration_name, input.span, scope);
    output.generic_map = associations(input.generic_map, scope, parent);
    output.port_map = associations(input.port_map, scope, parent);
    // `f(s) => d` parses as the individual-association group of a formal
    // `f`, the same as `p(3 downto 2) => a(3 downto 2)` (IEEE 1076-2019
    // 6.5.7.1): whether `f` converts the entity port `s` is known once the
    // entity is. The call `f(s)` the conversion lowers is built with the
    // group, one per element whose choice is a simple name; name analysis
    // marks the association.
    for (std::size_t index = 0;
         index < input.port_map.size() && index < output.port_map.size();
         ++index) {
        const auto& connection = input.port_map[index];
        const auto& group = connection.value;
        if (!connection.port
            || connection.kind != frontend::PortActualKind::Expression
            || group.kind != frontend::ExpressionKind::Aggregate
            || group.marker
                != support::ExpressionMarker::vhdl_formal_subelements
            || group.operands.empty()
            || group.aggregate_choice_expressions.size()
                != group.operands.size()) {
            continue;
        }
        std::vector<semantic::ExpressionId> calls;
        for (const auto& choices : group.aggregate_choice_expressions) {
            if (choices.size() != 1U
                || choices.front().kind != frontend::ExpressionKind::Identifier) {
                calls.clear();
                break;
            }
            const frontend::Expression call {
                frontend::ExpressionKind::Call, *connection.port,
                { choices.front() }, connection.span
            };
            const auto id = expression(call, scope, parent);
            if (!id) {
                calls.clear();
                break;
            }
            calls.push_back(*id);
        }
        output.port_map[index].formal_conversion_calls = std::move(calls);
    }
    output.source = source(input.span);
    return output;
}

[[nodiscard]] vh::ComponentConfiguration VhdlHirBuilder::component_configuration(
    const frontend::VhdlComponentConfiguration& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    vh::ComponentConfiguration output;
    switch (input.selection) {
    case frontend::VhdlInstantiationSelectionKind::Labels:
        output.selection = vh::InstanceSelection::labels;
        break;
    case frontend::VhdlInstantiationSelectionKind::All:
        output.selection = vh::InstanceSelection::all;
        break;
    case frontend::VhdlInstantiationSelectionKind::Others:
        output.selection = vh::InstanceSelection::others;
        break;
    }
    output.labels = input.labels;
    output.component = name(input.component_name, input.span, scope);
    output.binding = binding(input.binding, scope, parent);
    if (input.block_configuration) {
        output.block_configuration = block_configuration(
            *input.block_configuration, scope, parent);
    }
    output.source = source(input.span);
    return output;
}

[[nodiscard]] vh::BlockConfiguration VhdlHirBuilder::block_configuration(
    const frontend::VhdlBlockConfiguration& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    vh::BlockConfiguration output;
    output.block = name(input.block_name, input.span, scope);
    if (input.generate_index) {
        output.generate_index = expression(
            *input.generate_index, scope, parent);
    }
    for (const auto& component : input.component_configurations) {
        output.components.push_back(component_configuration(
            component, scope, parent));
    }
    // Preserve the label set that an `others` choice excluded when this
    // configuration was compiled.  Besides retaining the source semantics,
    // this lets the bundle validator distinguish an intentionally broad
    // `others` rule from a damaged bundle whose explicit sibling rule was
    // removed after compilation.
    for (auto& component : output.components) {
        if (component.selection != vh::InstanceSelection::others) {
            continue;
        }
        const auto component_name = support::canonical_vhdl_spelling(
            component.component.spelling);
        for (const auto& sibling : output.components) {
            if (sibling.selection != vh::InstanceSelection::labels
                || support::canonical_vhdl_spelling(sibling.component.spelling)
                    != component_name) {
                continue;
            }
            component.labels.insert(component.labels.end(),
                sibling.labels.begin(), sibling.labels.end());
        }
        const auto canonical = [](const std::string& label) {
            return support::canonical_vhdl_spelling(label);
        };
        std::ranges::sort(component.labels, {}, canonical);
        const auto duplicate = std::ranges::unique(
            component.labels, {}, canonical);
        component.labels.erase(duplicate.begin(), component.labels.end());
    }
    for (const auto& block : input.block_configurations) {
        output.blocks.push_back(block_configuration(block, scope, parent));
    }
    output.source = source(input.span);
    return output;
}

void VhdlHirBuilder::queue_body_declarations(
    const frontend::GenerateBody& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent,
    std::vector<semantic::DeclarationId>& declarations)
{
    std::vector<Pending> pending;
    const auto queue = [&]<typename Range, typename Builder>(
                           const Range& range,
                           const std::size_t category,
                           Builder builder) {
        for (std::size_t index = 0; index < range.size(); ++index) {
            const auto& item = range[index];
            pending.push_back({ frontend::physical_source(item.span),
                item.span.begin.offset,
                category,
                index,
                [&, item_ptr = &item, builder] {
                    return (this->*builder)(*item_ptr, scope, parent);
                } });
        }
    };
    queue(input.constants, 0, &VhdlHirBuilder::add_parameter);
    queue(input.type_aliases, 1, &VhdlHirBuilder::add_type_declaration);
    queue(input.signals, 2, &VhdlHirBuilder::add_signal);
    queue(input.signal_aliases, 3, &VhdlHirBuilder::add_alias);
    queue(input.variables, 4, &VhdlHirBuilder::add_variable);
    queue(input.functions, 5, &VhdlHirBuilder::add_function);
    queue(input.procedures, 6, &VhdlHirBuilder::add_procedure);
    queue(
        input.generic_function_templates,
        7,
        &VhdlHirBuilder::add_generic_function_template);
    queue(
        input.generic_procedure_templates,
        8,
        &VhdlHirBuilder::add_generic_procedure_template);
    queue(
        input.generic_function_instances,
        9,
        &VhdlHirBuilder::add_generic_function_instance);
    queue(
        input.generic_procedure_instances,
        10,
        &VhdlHirBuilder::add_generic_procedure_instance);
    queue(input.package_instances, 11, &VhdlHirBuilder::add_package_instance);
    queue(
        input.vhdl_component_declarations,
        12,
        &VhdlHirBuilder::add_component);
    queue(input.vhdl_attributes, 13, &VhdlHirBuilder::add_attribute);
    queue(input.vhdl_groups, 14, &VhdlHirBuilder::add_group);
    queue(input.vhdl_local_packages, 15, &VhdlHirBuilder::add_local_package);
    std::stable_sort(pending.begin(), pending.end(), [](const auto& left, const auto& right) {
        return std::tuple {
            left.physical_source, left.offset, left.category, left.index
        }
        < std::tuple {
              right.physical_source,
              right.offset,
              right.category,
              right.index
          };
    });
    for (auto& item : pending) {
        declarations.push_back(item.build());
    }
}

void VhdlHirBuilder::queue_vhdl_local_declarations(
    const std::span<const frontend::ParameterDeclaration> constants,
    const std::span<const frontend::TypeAliasDeclaration> type_aliases,
    const std::span<const frontend::SignalAliasDeclaration> signal_aliases,
    const std::span<const frontend::PackageInstantiation> package_instances,
    const std::span<const frontend::FunctionDeclaration> functions,
    const std::span<const frontend::ProcedureDeclaration> procedures,
    const std::span<const frontend::VariableDeclaration> variables,
    const std::span<const frontend::VhdlAttributeDeclaration> attributes,
    const std::span<const frontend::VhdlGroupDeclaration> groups,
    const std::optional<std::string_view> omitted_type_alias,
    const semantic::ScopeId scope,
    const semantic::OriginId parent,
    std::vector<semantic::DeclarationId>& declarations,
    const std::span<const frontend::GenericSubprogramInstantiation>
        function_instances,
    const std::span<const frontend::GenericSubprogramInstantiation>
        procedure_instances)
{
    // VHDL elaborates local declarations in source order. The parser retains
    // them in category-specific vectors, so merge those vectors before the
    // lowerer records declaration-time values and subtype constraints.
    std::vector<Pending> pending;
    const auto queue = [&]<typename Range, typename Builder>(
                           const Range& range,
                           const std::size_t category,
                           Builder builder) {
        for (std::size_t index = 0; index < range.size(); ++index) {
            const auto& item = range[index];
            pending.push_back({ frontend::physical_source(item.span),
                item.span.begin.offset,
                category,
                index,
                [&, item_ptr = &item, builder] {
                    return (this->*builder)(*item_ptr, scope, parent);
                } });
        }
    };
    queue(constants, 0, &VhdlHirBuilder::add_parameter);
    for (std::size_t index = 0; index < type_aliases.size(); ++index) {
        const auto& item = type_aliases[index];
        if (omitted_type_alias && item.name == *omitted_type_alias) {
            continue;
        }
        pending.push_back({ frontend::physical_source(item.span),
            item.span.begin.offset,
            1U,
            index,
            [&, item_ptr = &item] {
                return add_type_declaration(
                    *item_ptr, scope, parent);
            } });
    }
    queue(signal_aliases, 2, &VhdlHirBuilder::add_alias);
    queue(package_instances, 3, &VhdlHirBuilder::add_package_instance);
    queue(functions, 4, &VhdlHirBuilder::add_function);
    queue(procedures, 5, &VhdlHirBuilder::add_procedure);
    queue(variables, 6, &VhdlHirBuilder::add_variable);
    queue(attributes, 7, &VhdlHirBuilder::add_attribute);
    queue(groups, 8, &VhdlHirBuilder::add_group);
    queue(function_instances, 9, &VhdlHirBuilder::add_generic_function_instance);
    queue(procedure_instances, 10,
        &VhdlHirBuilder::add_generic_procedure_instance);
    std::stable_sort(pending.begin(), pending.end(), [](const auto& left, const auto& right) {
        return std::tuple {
            left.physical_source, left.offset, left.category, left.index
        }
        < std::tuple {
              right.physical_source,
              right.offset,
              right.category,
              right.index
          };
    });
    for (auto& item : pending) {
        declarations.push_back(item.build());
    }
}

void VhdlHirBuilder::add_generate_body(
    const frontend::GenerateBody& input,
    vh::GenerateRegion& output)
{
    queue_body_declarations(
        input, output.scope, output.origin, output.declarations);
    add_disconnection_specifications(
        input.vhdl_disconnections,
        output.scope,
        output.origin,
        output.disconnection_specifications);
    for (const auto& instance : input.instances) {
        output.instances.push_back(add_instance(
            instance, output.scope, output.origin));
    }
    for (const auto& process : input.processes) {
        output.processes.push_back(add_process_skeleton(
            process, output.scope, output.origin));
    }
    for (const auto& nested : input.generate_regions) {
        output.nested.push_back(add_generate(
            nested, output.scope, output.origin));
    }
}

[[nodiscard]] semantic::ProcessId VhdlHirBuilder::add_process_skeleton(
    const frontend::Process& input,
    const semantic::ScopeId parent_scope,
    const semantic::OriginId parent_origin)
{
    const auto process_source = source(input.span);
    const auto process_name = input.name.empty()
        ? "<process>"
        : input.name;
    const auto process_origin = origin(
        process_source, parent_origin, process_name);
    const auto process_scope = nested_scope(
        parent_scope, process_name, process_source, process_origin,
        input.name.empty() ? semantic::ScopeRole::unnamed_process
                           : semantic::ScopeRole::named);
    const auto id = model_.add_process_identity(
        process_scope,
        process_name,
        process_source,
        process_origin);
    vh::Process output;
    output.id = id;
    output.scope = process_scope;
    output.name = process_name;
    output.postponed = input.vhdl_postponed;
    output.source = process_source;
    output.origin = process_origin;
    const auto span = [](const auto& values) {
        return std::span { values.data(), values.size() };
    };
    queue_vhdl_local_declarations(
        span(input.constants),
        span(input.type_aliases),
        span(input.signal_aliases),
        span(input.package_instances),
        span(input.functions),
        span(input.procedures),
        span(input.variables),
        span(input.vhdl_attributes),
        span(input.vhdl_groups),
        std::nullopt,
        process_scope,
        process_origin,
        output.declarations,
        span(input.generic_function_instances),
        span(input.generic_procedure_instances));
    add_statement_regions(
        input.statements, process_scope, process_origin);
    hir_.mutable_processes().push_back(std::move(output));
    return id;
}

[[nodiscard]] vh::GenerateRegion VhdlHirBuilder::add_generate(
    const frontend::GenerateRegion& input,
    const semantic::ScopeId parent_scope,
    const semantic::OriginId parent_origin)
{
    const auto label = !input.then_scope.empty()
        ? input.then_scope
        : (!input.variable.empty() ? input.variable : "<generate>");
    const auto declaration_id = add_declaration_record(
        parent_scope,
        vh::DeclarationForm::generated,
        semantic::DeclarationKind::generate,
        label,
        input.span,
        parent_origin);
    const auto declaration_source = declaration(declaration_id).source;
    const auto declaration_origin = declaration(declaration_id).origin;
    vh::GenerateRegion output;
    output.declaration = declaration_id;
    output.scope = nested_scope(
        parent_scope, label, declaration_source, declaration_origin);
    switch (input.kind) {
    case frontend::GenerateKind::StaticBlock:
        output.kind = vh::GenerateKind::block;
        break;
    case frontend::GenerateKind::Conditional:
        output.kind = vh::GenerateKind::conditional;
        break;
    case frontend::GenerateKind::Iterative:
        output.kind = vh::GenerateKind::iterative;
        break;
    case frontend::GenerateKind::Selection:
        output.kind = vh::GenerateKind::selection;
        break;
    }
    output.label = input.then_scope;
    output.alternative_label = input.else_scope;
    output.iterator = input.variable;
    if (output.kind == vh::GenerateKind::iterative && !input.variable.empty()) {
        output.parameter = add_generate_parameter(
            input.variable, input.span, output.scope, declaration_origin);
    }
    output.initial = expression(
        input.initial, output.scope, declaration_origin);
    output.condition = expression(
        input.condition, output.scope, declaration_origin);
    output.iteration = expression(
        input.iteration, output.scope, declaration_origin);
    output.generic_map = associations(
        input.block_generic_map, parent_scope, declaration_origin);
    output.port_map = associations(
        input.block_port_map, output.scope, declaration_origin);
    output.source = declaration_source;
    output.origin = declaration_origin;
    declaration(declaration_id).nested_scope = output.scope;
    for (const auto& generic : input.block_generics) {
        output.declarations.push_back(add_parameter(
            generic, output.scope, declaration_origin));
    }
    for (const auto& port : input.block_ports) {
        output.declarations.push_back(add_signal(
            port, output.scope, declaration_origin));
    }
    if (output.kind == vh::GenerateKind::block
        && input.condition.valid()) {
        frontend::SignalDeclaration guard;
        guard.name = "guard";
        guard.type.spelling = "boolean";
        guard.type.domain = frontend::ValueDomain::Boolean;
        // Declared before the guard condition, which drives it (11.2): in
        // force from the condition's start.
        guard.span = input.condition.span;
        guard.span.end = guard.span.begin;
        const auto guard_id = add_signal(guard, output.scope, declaration_origin);
        // GUARD is of type STD.STANDARD.BOOLEAN (11.2), whatever BOOLEAN is
        // visible: the mark denotes that row and is no written name.
        if (auto& subtype = declaration(guard_id).subtype) {
            vh::Name boolean;
            boolean.standard = support::StandardDeclaration::boolean;
            boolean.analyzed = true;
            subtype->written_type_mark = std::move(boolean);
        }
        output.declarations.push_back(guard_id);
    }
    add_generate_body(input.then_body, output);

    if (!input.else_scope.empty()
        || !input.else_body.constants.empty()
        || !input.else_body.signals.empty()
        || !input.else_body.generate_regions.empty()) {
        frontend::GenerateRegion synthetic;
        synthetic.kind = frontend::GenerateKind::StaticBlock;
        synthetic.then_scope = input.else_scope.empty()
            ? label + ".else"
            : input.else_scope;
        synthetic.then_body = input.else_body;
        synthetic.span = input.span;
        auto else_region = add_generate(synthetic, output.scope, declaration_origin);
        else_region.else_branch = true;
        output.nested.push_back(std::move(else_region));
    }
    for (const auto& alternative : input.alternatives) {
        vh::GenerateRegion::Alternative retained;
        retained.scope = output.scope;
        retained.label = alternative.scope;
        retained.is_default = alternative.is_default;
        retained.source = source(alternative.span);
        for (const auto& input_choice : alternative.choices) {
            const auto left = expression(
                input_choice.left, output.scope, declaration_origin);
            if (!left) {
                continue;
            }
            retained.choices.push_back({ *left,
                input_choice.right
                    ? expression(*input_choice.right, output.scope,
                          declaration_origin)
                    : std::nullopt,
                input_choice.descending,
                source(input_choice.span) });
        }
        output.alternatives.push_back(std::move(retained));
        frontend::GenerateRegion synthetic;
        synthetic.kind = frontend::GenerateKind::StaticBlock;
        synthetic.then_scope = alternative.scope.empty()
            ? label + ".alternative"
            : alternative.scope;
        synthetic.then_body = alternative.body;
        synthetic.span = alternative.span;
        output.nested.push_back(add_generate(
            synthetic, output.scope, declaration_origin));
    }
    declaration(declaration_id).children = output.declarations;
    return output;
}

[[nodiscard]] vh::PslExpressionClass VhdlHirBuilder::psl_expression_class(
    const frontend::VhdlPslExpressionClass kind) const noexcept
{
    switch (kind) {
    case frontend::VhdlPslExpressionClass::Invalid:
        return vh::PslExpressionClass::invalid;
    case frontend::VhdlPslExpressionClass::Boolean:
        return vh::PslExpressionClass::boolean;
    case frontend::VhdlPslExpressionClass::Sequence:
        return vh::PslExpressionClass::sequence;
    case frontend::VhdlPslExpressionClass::Property:
        return vh::PslExpressionClass::property;
    case frontend::VhdlPslExpressionClass::Endpoint:
        return vh::PslExpressionClass::endpoint;
    case frontend::VhdlPslExpressionClass::StaticInteger:
        return vh::PslExpressionClass::static_integer;
    }
    return vh::PslExpressionClass::invalid;
}

[[nodiscard]] vh::PslTemporalOperatorKind VhdlHirBuilder::psl_operator_kind(
    const frontend::VhdlPslTemporalOperatorKind kind) const noexcept
{
    switch (kind) {
    case frontend::VhdlPslTemporalOperatorKind::SequenceConcatenation:
        return vh::PslTemporalOperatorKind::sequence_concatenation;
    case frontend::VhdlPslTemporalOperatorKind::SequenceFusion:
        return vh::PslTemporalOperatorKind::sequence_fusion;
    case frontend::VhdlPslTemporalOperatorKind::ConsecutiveRepetition:
        return vh::PslTemporalOperatorKind::consecutive_repetition;
    case frontend::VhdlPslTemporalOperatorKind::NonconsecutiveRepetition:
        return vh::PslTemporalOperatorKind::nonconsecutive_repetition;
    case frontend::VhdlPslTemporalOperatorKind::GotoRepetition:
        return vh::PslTemporalOperatorKind::goto_repetition;
    case frontend::VhdlPslTemporalOperatorKind::OverlappedSuffixImplication:
        return vh::PslTemporalOperatorKind::overlapped_suffix_implication;
    case frontend::VhdlPslTemporalOperatorKind::NonoverlappedSuffixImplication:
        return vh::PslTemporalOperatorKind::nonoverlapped_suffix_implication;
    case frontend::VhdlPslTemporalOperatorKind::Next:
        return vh::PslTemporalOperatorKind::next;
    case frontend::VhdlPslTemporalOperatorKind::Previous:
        return vh::PslTemporalOperatorKind::previous;
    case frontend::VhdlPslTemporalOperatorKind::Eventually:
        return vh::PslTemporalOperatorKind::eventually;
    case frontend::VhdlPslTemporalOperatorKind::Always:
        return vh::PslTemporalOperatorKind::always;
    case frontend::VhdlPslTemporalOperatorKind::Until:
        return vh::PslTemporalOperatorKind::until;
    case frontend::VhdlPslTemporalOperatorKind::Before:
        return vh::PslTemporalOperatorKind::before;
    case frontend::VhdlPslTemporalOperatorKind::Within:
        return vh::PslTemporalOperatorKind::within;
    }
    return vh::PslTemporalOperatorKind::sequence_concatenation;
}

[[nodiscard]] std::vector<std::string> VhdlHirBuilder::psl_token_texts(
    const std::vector<frontend::Token>& tokens) const
{
    std::vector<std::string> result;
    result.reserve(tokens.size());
    for (const auto& token : tokens) {
        result.push_back(token.text);
    }
    return result;
}

[[nodiscard]] vh::PslClock VhdlHirBuilder::psl_clock(
    const frontend::VhdlPslClock& input)
{
    return vh::PslClock {
        psl_token_texts(input.expression_tokens),
        input.canonical_identity,
        input.explicit_override,
        input.unknown_is_no_edge,
        source(input.span)
    };
}

[[nodiscard]] vh::PslAnalyzedExpression VhdlHirBuilder::psl_expression(
    const frontend::VhdlPslAnalyzedExpression& input)
{
    vh::PslAnalyzedExpression output;
    output.expression_class = psl_expression_class(input.expression_class);
    output.expression_tokens = psl_token_texts(input.expression_tokens);
    output.sampled_names = input.sampled_names;
    output.source = source(input.span);
    if (input.clock) {
        output.clock = psl_clock(*input.clock);
    }
    for (const auto& reference : input.references) {
        output.references.push_back(vh::PslReference {
            reference.name,
            psl_expression_class(reference.expression_class),
            source(reference.span) });
    }
    for (const auto& operation : input.temporal_operators) {
        vh::PslTemporalOperator converted;
        converted.kind = psl_operator_kind(operation.kind);
        converted.left_tokens = psl_token_texts(operation.left_tokens);
        converted.right_tokens = psl_token_texts(operation.right_tokens);
        converted.source = source(operation.span);
        if (operation.range) {
            converted.range = vh::PslStaticRange {
                operation.range->minimum,
                operation.range->maximum,
                operation.range->minimum_formal,
                operation.range->maximum_formal,
                operation.range->unbounded,
                source(operation.range->span)
            };
        }
        output.temporal_operators.push_back(std::move(converted));
    }
    return output;
}

void VhdlHirBuilder::add_unit(
    const frontend::DesignUnit& input,
    const semantic::UnitId unit_id)
{
    current_vhdl_standard_ = input.vhdl_standard;
    unit_spellings_.clear();
    unit_spellings_.insert(
        input.vhdl_spellings.begin(), input.vhdl_spellings.end());
    const auto& common_unit = model_.units()[unit_id.value()];
    vh::Unit output;
    output.id = unit_id;
    output.scope = common_unit.scope;
    output.kind = vhdl_unit_kind(input.kind);
    output.library = input.library;
    output.name = input.name;
    output.extended_name = input.vhdl_extended_name;
    output.primary_name = input.primary_name;
    output.extended_primary_name = input.vhdl_extended_primary_name;
    output.source = common_unit.source;
    output.origin = common_unit.origin;
    output.compilation_unit_identity = input.compilation_unit_identity;
    output.standard = std::string { frontend::to_string(
        input.vhdl_standard) };
    output.compatibility_profile = input.vhdl_compatibility_profile;
    output.profile_compatible = profile_compatible_;
    output.predefined_environment = vh::PredefinedEnvironment {
        input.vhdl_predefined_environment.identity,
        input.vhdl_predefined_environment.working_library,
        input.vhdl_predefined_environment.implicit_libraries,
        input.vhdl_predefined_environment.implicit_packages,
        input.vhdl_predefined_environment.declarations,
        input.vhdl_predefined_environment.operator_profiles,
        input.vhdl_predefined_environment.time_units,
        input.vhdl_predefined_environment.default_time_unit,
        input.vhdl_predefined_environment.attributes};
    output.standard_package_revision = input.standard_package_revision;
    output.standard_package_form = input.standard_package_form;
    output.standard_package_declarations
        = input.standard_package_declarations;
    output.standard_package_operator_profiles
        = input.standard_package_operator_profiles;
    output.source_dependencies = input.source_dependencies;
    for (const auto& item : input.vhdl_context) {
        vh::ContextItem converted;
        switch (item.kind) {
        case frontend::VhdlContextItemKind::LibraryClause:
            converted.kind = vh::ContextKind::library_clause;
            break;
        case frontend::VhdlContextItemKind::UseClause:
            converted.kind = vh::ContextKind::use_clause;
            break;
        case frontend::VhdlContextItemKind::ContextReference:
            converted.kind = vh::ContextKind::context_reference;
            break;
        }
        converted.source = source(item.span);
        for (const auto& selected : item.selected_names) {
            converted.selected_names.push_back(
                name(selected, item.span, common_unit.scope));
        }
        output.context.push_back(std::move(converted));
    }
    current_unit_ = &output;
    if (input.vhdl_psl_verification_unit) {
        vh::PslVerificationUnit converted;
        switch (input.vhdl_psl_verification_unit->kind) {
        case frontend::VhdlPslVerificationUnitKind::Unit:
            converted.kind = vh::PslVerificationUnitKind::unit;
            break;
        case frontend::VhdlPslVerificationUnitKind::Property:
            converted.kind = vh::PslVerificationUnitKind::property;
            break;
        case frontend::VhdlPslVerificationUnitKind::Mode:
            converted.kind = vh::PslVerificationUnitKind::mode;
            break;
        }
        converted.comment_embedded = input.vhdl_psl_verification_unit->comment_embedded;
        for (const auto& token :
            input.vhdl_psl_verification_unit->target_tokens) {
            converted.target_tokens.push_back(token.text);
        }
        output.psl_verification_unit = std::move(converted);
    }
    for (const auto& declaration : input.vhdl_psl_declarations) {
        vh::PslDeclaration converted;
        switch (declaration.kind) {
        case frontend::VhdlPslDeclarationKind::DefaultClock:
            converted.kind = vh::PslDeclarationKind::default_clock;
            break;
        case frontend::VhdlPslDeclarationKind::Boolean:
            converted.kind = vh::PslDeclarationKind::boolean;
            break;
        case frontend::VhdlPslDeclarationKind::Sequence:
            converted.kind = vh::PslDeclarationKind::sequence;
            break;
        case frontend::VhdlPslDeclarationKind::Property:
            converted.kind = vh::PslDeclarationKind::property;
            break;
        case frontend::VhdlPslDeclarationKind::Endpoint:
            converted.kind = vh::PslDeclarationKind::endpoint;
            break;
        }
        converted.name = declaration.name;
        converted.comment_embedded = declaration.comment_embedded;
        converted.source = source(declaration.span);
        for (const auto& formal : declaration.formals) {
            vh::PslFormal converted_formal;
            converted_formal.name = formal.name;
            converted_formal.expression_class = psl_expression_class(formal.expression_class);
            converted_formal.static_default = formal.static_default;
            converted_formal.source = source(formal.span);
            for (const auto& token : formal.profile_tokens) {
                converted_formal.profile_tokens.push_back(token.text);
            }
            converted.formals.push_back(std::move(converted_formal));
        }
        for (const auto& token : declaration.body_tokens) {
            converted.body_tokens.push_back(token.text);
        }
        if (declaration.analyzed_expression) {
            converted.analyzed_expression = psl_expression(*declaration.analyzed_expression);
        }
        output.psl_declarations.push_back(std::move(converted));
    }
    for (const auto& directive : input.vhdl_psl_directives) {
        vh::PslDirective converted;
        switch (directive.kind) {
        case frontend::VhdlPslDirectiveKind::Assert:
            converted.kind = vh::PslDirectiveKind::assert_directive;
            break;
        case frontend::VhdlPslDirectiveKind::Assume:
            converted.kind = vh::PslDirectiveKind::assume;
            break;
        case frontend::VhdlPslDirectiveKind::Restrict:
            converted.kind = vh::PslDirectiveKind::restrict;
            break;
        case frontend::VhdlPslDirectiveKind::Cover:
            converted.kind = vh::PslDirectiveKind::cover;
            break;
        }
        converted.label = directive.label;
        converted.comment_embedded = directive.comment_embedded;
        converted.source = source(directive.span);
        for (const auto& token : directive.property_tokens) {
            converted.property_tokens.push_back(token.text);
        }
        if (directive.analyzed_property) {
            converted.analyzed_property = psl_expression(*directive.analyzed_property);
        }
        output.psl_directives.push_back(std::move(converted));
    }
    if (input.vhdl_package_instance) {
        // A design-unit package instantiation (4.9): the profile of a local
        // instance (add_package_instance); the unit's scope holds the copy
        // semantic analysis makes.
        vh::PackageProfile profile;
        profile.template_name = name(
            input.vhdl_package_instance->template_name,
            input.vhdl_package_instance->span, output.scope);
        profile.generic_map = associations(
            input.vhdl_package_instance->generic_map, output.scope,
            output.origin);
        profile.generic_map_box = input.vhdl_package_instance->generic_map_box;
        output.package_instance = std::move(profile);
    }
    add_unit_declarations(input, output);
    add_disconnection_specifications(
        input.vhdl_disconnections,
        output.scope,
        output.origin,
        output.disconnection_specifications);
    for (const auto& instance : input.instances) {
        output.instances.push_back(add_instance(
            instance, output.scope, output.origin));
    }
    for (const auto& generate : input.generate_regions) {
        output.generates.push_back(add_generate(
            generate, output.scope, output.origin));
    }
    for (const auto& process : input.processes) {
        output.processes.push_back(add_process_skeleton(
            process, output.scope, output.origin));
    }
    for (const auto& configuration :
        input.vhdl_configuration_specifications) {
        output.component_configurations.push_back(component_configuration(
            configuration, output.scope, output.origin));
    }
    if (input.vhdl_configuration) {
        output.configuration = block_configuration(
            input.vhdl_configuration->block, output.scope, output.origin);
    }
    current_unit_ = nullptr;
    hir_.mutable_units().push_back(std::move(output));
}

void VhdlHirBuilder::add_unit_declarations(
    const frontend::DesignUnit& input,
    vh::Unit& output)
{
    queue_unit_declarations(
        input, output.scope, output.origin, output.declarations);
}

void VhdlHirBuilder::queue_unit_declarations(
    const frontend::DesignUnit& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent,
    std::vector<semantic::DeclarationId>& declarations)
{
    std::vector<Pending> pending;
    const auto queue = [&]<typename Range, typename Builder>(
                           const Range& range,
                           const std::size_t category,
                           Builder builder) {
        for (std::size_t index = 0; index < range.size(); ++index) {
            const auto& item = range[index];
            pending.push_back({ frontend::physical_source(item.span),
                item.span.begin.offset,
                category,
                index,
                [&, item_ptr = &item, builder] {
                    return (this->*builder)(*item_ptr, scope, parent);
                } });
        }
    };
    queue(input.parameters, 0, &VhdlHirBuilder::add_parameter);
    queue(input.ports, 1, &VhdlHirBuilder::add_signal);
    queue(input.type_aliases, 2, &VhdlHirBuilder::add_type_declaration);
    queue(input.signals, 3, &VhdlHirBuilder::add_signal);
    queue(input.signal_aliases, 4, &VhdlHirBuilder::add_alias);
    queue(input.variables, 5, &VhdlHirBuilder::add_variable);
    queue(input.functions, 6, &VhdlHirBuilder::add_function);
    queue(input.procedures, 7, &VhdlHirBuilder::add_procedure);
    queue(
        input.generic_function_templates,
        8,
        &VhdlHirBuilder::add_generic_function_template);
    queue(
        input.generic_procedure_templates,
        9,
        &VhdlHirBuilder::add_generic_procedure_template);
    queue(
        input.generic_function_instances,
        10,
        &VhdlHirBuilder::add_generic_function_instance);
    queue(
        input.generic_procedure_instances,
        11,
        &VhdlHirBuilder::add_generic_procedure_instance);
    queue(input.package_instances, 12, &VhdlHirBuilder::add_package_instance);
    queue(
        input.vhdl_component_declarations,
        13,
        &VhdlHirBuilder::add_component);
    queue(input.vhdl_attributes, 14, &VhdlHirBuilder::add_attribute);
    queue(input.vhdl_groups, 15, &VhdlHirBuilder::add_group);
    queue(input.vhdl_local_packages, 16, &VhdlHirBuilder::add_local_package);
    std::stable_sort(pending.begin(), pending.end(), [](const auto& left, const auto& right) {
        return std::tuple {
            left.physical_source, left.offset, left.category, left.index
        }
        < std::tuple {
              right.physical_source,
              right.offset,
              right.category,
              right.index
          };
    });
    for (auto& declaration_builder : pending) {
        declarations.push_back(declaration_builder.build());
    }
}

void VhdlHirBuilder::link_deferred_package_constants(
    const frontend::ParsedDesign& parsed)
{
    // BD2 E1 R2: unit id -> first position, built once for this pass (the
    // HIR units are complete here).
    std::unordered_map<std::uint32_t, std::size_t> unit_position_by_id;
    for (std::size_t position = 0; position < hir_.units().size(); ++position) {
        unit_position_by_id.try_emplace(
            hir_.units()[position].id.value(), position);
    }
    const auto find_unit = [&](const std::size_t index) -> const vh::Unit* {
        const auto id = semantic::UnitId::from_index(
            static_cast<std::uint32_t>(index));
        const auto found = unit_position_by_id.find(id.value());
        const auto* const result = found == unit_position_by_id.end()
            ? nullptr
            : &hir_.units()[found->second];
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
            const auto old_found = std::ranges::find_if(
                hir_.units(),
                [&](const vh::Unit& unit) { return unit.id == id; });
            const auto* const old_result
                = old_found == hir_.units().end() ? nullptr : &*old_found;
            if (old_result != result) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_vhdl_hir_builder.cpp:"
                    "link_deferred_package_constants: unit by id");
            }
        }
        return result;
    };
    // The package body of a package specification: the first unit that is a
    // VHDL package with primary_name == name == the specification's name in
    // its library (an empty library is "work"), keyed (library, name).
    std::map<std::pair<std::string, std::string>, std::size_t>
        body_index_by_key;
    for (std::size_t body = 0; body < parsed.units.size(); ++body) {
        const auto& candidate = parsed.units[body];
        if (candidate.kind != frontend::UnitKind::VhdlPackage
            || candidate.primary_name != candidate.name) {
            continue;
        }
        body_index_by_key.try_emplace(
            { candidate.library.empty() ? std::string { "work" }
                                        : candidate.library,
                candidate.name },
            body);
    }
    const auto find_constant = [&](const vh::Unit& unit,
                                   const std::string_view name_value)
        -> std::optional<semantic::DeclarationId> {
        const auto found = std::ranges::find_if(
            unit.declarations, [&](const semantic::DeclarationId id) {
                const auto& candidate = hir_.declarations()[id.value()];
                return candidate.form == vh::DeclarationForm::constant
                    && candidate.name == name_value;
            });
        return found == unit.declarations.end()
            ? std::nullopt
            : std::optional { *found };
    };
    for (std::size_t spec_index = 0; spec_index < parsed.units.size();
        ++spec_index) {
        const auto& spec = parsed.units[spec_index];
        if (spec.kind != frontend::UnitKind::VhdlPackage
            || !spec.primary_name.empty()) {
            continue;
        }
        const auto body_found = body_index_by_key.find(
            { spec.library.empty() ? std::string { "work" } : spec.library,
                spec.name });
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over the
            // parsed units for the package body.
            const auto old_body = std::ranges::find_if(
                parsed.units, [&](const frontend::DesignUnit& candidate) {
                    const auto candidate_library = candidate.library.empty()
                        ? std::string_view { "work" }
                        : std::string_view { candidate.library };
                    const auto spec_library = spec.library.empty()
                        ? std::string_view { "work" }
                        : std::string_view { spec.library };
                    return candidate.kind == frontend::UnitKind::VhdlPackage
                        && candidate.primary_name == spec.name
                        && candidate.name == spec.name
                        && candidate_library == spec_library;
                });
            if ((old_body == parsed.units.end())
                    != (body_found == body_index_by_key.end())
                || (old_body != parsed.units.end()
                    && static_cast<std::size_t>(std::distance(
                           parsed.units.begin(), old_body))
                        != body_found->second)) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_vhdl_hir_builder.cpp:"
                    "link_deferred_package_constants: package body");
            }
        }
        if (body_found == body_index_by_key.end()) {
            continue;
        }
        const auto body_offset = body_found->second;
        const auto* spec_unit = find_unit(spec_index);
        const auto* body_unit = find_unit(body_offset);
        if (spec_unit == nullptr || body_unit == nullptr) {
            continue;
        }
        for (const auto& parameter : spec.parameters) {
            if (!parameter.vhdl_deferred) {
                continue;
            }
            const auto spec_declaration = find_constant(*spec_unit, parameter.name);
            const auto body_declaration = find_constant(*body_unit, parameter.name);
            if (!spec_declaration || !body_declaration) {
                continue;
            }
            auto& output = declaration(*spec_declaration);
            output.completion = *body_declaration;
            output.completion_source = declaration(*body_declaration).source;
        }
    }
}

void VhdlHirBuilder::mark_foreign_subprograms()
{
    std::set<std::pair<semantic::ScopeId, std::string>> named;
    for (const auto& declaration : hir_.declarations()) {
        if (declaration.form != vh::DeclarationForm::attribute_specification
            || !declaration.attribute
            || support::canonical_vhdl_spelling(declaration.name)
                != "foreign") {
            continue;
        }
        if (declaration.attribute->entity_class_kind != support::VhdlEntityClass::function
            && declaration.attribute->entity_class_kind
                != support::VhdlEntityClass::procedure) {
            continue;
        }
        for (const auto& name : declaration.attribute->entity_names) {
            named.emplace(declaration.scope,
                support::canonical_vhdl_spelling(name.spelling));
        }
    }
    if (named.empty()) {
        return;
    }
    // The body completing a foreign subprogram declaration is foreign too.
    std::vector<semantic::DeclarationId> completions;
    auto& declarations = hir_.mutable_declarations();
    for (auto& declaration : declarations) {
        if (declaration.callable
            && (declaration.form == vh::DeclarationForm::function
                || declaration.form == vh::DeclarationForm::procedure)
            && named.contains({ declaration.scope,
                support::canonical_vhdl_spelling(declaration.name) })) {
            declaration.callable->foreign = true;
            if (declaration.completion) {
                completions.push_back(*declaration.completion);
            }
        }
    }
    for (const auto id : completions) {
        // BD2 E1 R2: the indexed find (first record with the id).
        const auto* found = hir_.find_declaration(id);
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find.
            const auto old_found = std::ranges::find(
                declarations, id, &vh::Declaration::id);
            const auto* const old_result
                = old_found == declarations.end() ? nullptr : &*old_found;
            if (old_result != found) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_vhdl_hir_builder.cpp:"
                    "mark_foreign_subprograms: declaration by id");
            }
        }
        if (found != nullptr && found->callable) {
            declarations[static_cast<std::size_t>(
                             found - hir_.declarations().data())]
                .callable->foreign = true;
        }
    }
}

void VhdlHirBuilder::rebuild_overload_sets()
{
    std::map<std::pair<semantic::ScopeId, std::string>,
        std::vector<semantic::DeclarationId>>
        groups;
    for (const auto& declaration : hir_.declarations()) {
        // An unnamed declaration (an anonymous interface type part, 6.5.3)
        // has no designator: it is in no overload set (12.3).
        if (declaration.name.empty()) {
            continue;
        }
        groups[{ declaration.scope,
                   support::canonical_vhdl_spelling(declaration.name) }]
            .push_back(declaration.id);
    }
    auto& overloads = hir_.mutable_overload_sets();
    overloads.clear();
    overloads.reserve(groups.size());
    for (auto& [key, declarations] : groups) {
        overloads.push_back(
            { key.first, std::move(key.second), std::move(declarations) });
    }
}
} // namespace fsim::app::application_detail
