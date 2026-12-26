// SPDX-License-Identifier: Apache-2.0
#include "compiled_design_vhdl_instantiation.hpp"
#include "compiled_design_vhdl_typing_internal.hpp"

#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/vhdl_interface_package_map.hpp"

#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <boost/pfr/core.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::semantic {
namespace {

template <typename T>
struct IsVector : std::false_type { };
template <typename T, typename Allocator>
struct IsVector<std::vector<T, Allocator>> : std::true_type { };

template <typename T>
struct IsOptional : std::false_type { };
template <typename T>
struct IsOptional<std::optional<T>> : std::true_type { };
template <typename T>
struct IsOptional<support::RareOptional<T>> : std::true_type { };

template <typename T>
struct IsPair : std::false_type { };
template <typename First, typename Second>
struct IsPair<std::pair<First, Second>> : std::true_type { };

template <typename T>
struct IsSharedPtr : std::false_type { };
template <typename T>
struct IsSharedPtr<std::shared_ptr<T>> : std::true_type { };

using IdMap = std::unordered_map<std::uint32_t, std::uint32_t>;

/// Template id value -> copy id value, per id kind; ids not in a map (the
/// declarations of other units, the actuals) are kept (4.9).
struct CopyMap {
    IdMap scope;
    IdMap declaration;
    IdMap type;
    IdMap value;
    IdMap expression;
    IdMap statement;
    /// A formal generic type's TypeDefinition id value -> the actual's type.
    std::unordered_map<std::uint32_t, vhdl::TypeIdentity> generic_type_identity;
    /// By the formal generic type's model type id value: the actual type's
    /// explicit operations its implicit "=" / "/=" denote (6.5.3).
    std::unordered_map<std::uint32_t, const std::unordered_map<std::uint8_t, DeclarationId>*>
        generic_type_operations;
    /// A formal generic type's declaration id value -> the actual's subtype.
    std::unordered_map<std::uint32_t, const vhdl::SubtypeIndication*>
        generic_type_subtype;
    /// The template's formal generic packages (declaration id value) -> the
    /// actual instance's copy maps: its copies by template declaration,
    /// TypeDefinition and value (6.5.5, 4.9).
    std::unordered_map<std::uint32_t, const VhdlInstantiationResult*> package_copies;
    /// A formal generic subprogram (declaration id value) whose actual is a
    /// predefined operation (no declaration): what a call of it becomes.
    struct PredefinedSubprogram {
        support::StandardDeclaration standard { support::StandardDeclaration::none };
        vhdl::PredefinedOperation operation { vhdl::PredefinedOperation::none };
        std::string designator;
        // A function that is not an operator: the call keeps its form.
        std::string identifier;
    };
    std::unordered_map<std::uint32_t, PredefinedSubprogram> predefined_subprograms;
    /// The template's HIR (unchanged while copies are built): an operation's
    /// operand types are read from the template's operands.
    const vhdl::Hir* hir { };
    /// Substitute mode (substitute_vhdl_interface_actuals): records keep
    /// their ids and only references are rewritten.
    bool substitute { };
};

template <typename Tag>
const IdMap* map_for(const CopyMap& map)
{
    if constexpr (std::same_as<Tag, ScopeTag>) {
        return &map.scope;
    } else if constexpr (std::same_as<Tag, DeclarationTag>) {
        return &map.declaration;
    } else if constexpr (std::same_as<Tag, TypeTag>) {
        return &map.type;
    } else if constexpr (std::same_as<Tag, ValueTag>) {
        return &map.value;
    } else if constexpr (std::same_as<Tag, ExpressionTag>) {
        return &map.expression;
    } else if constexpr (std::same_as<Tag, StatementTag>) {
        return &map.statement;
    } else {
        // Source files, spans, expansions and origins are shared: a copy
        // stands at its template's text (4.9).
        return nullptr;
    }
}

template <typename Value>
void remap(Value& value, const CopyMap& map);

template <typename Tag>
void remap(Id<Tag>& id, const CopyMap& map)
{
    const auto* const ids = map_for<Tag>(map);
    if (ids == nullptr || !id.valid()) {
        return;
    }
    if (const auto found = ids->find(id.value()); found != ids->end()) {
        id = Id<Tag>::from_index(found->second);
        return;
    }
    // A member of a formal generic package (6.5.5), named through the formal
    // or made visible by a use clause of it, denotes the actual instance's
    // copy of that member in every slot (names, call results, procedures);
    // a type or value of the formal package's template is the actual
    // instance's copy of it (4.9), as for declarations.
    if constexpr (std::same_as<Tag, DeclarationTag> || std::same_as<Tag, TypeTag>
        || std::same_as<Tag, ValueTag>) {
        for (const auto& [formal, copy] : map.package_copies) {
            (void)formal;
            if (copy == nullptr) {
                continue;
            }
            const IdMap& copies = [&]() -> const IdMap& {
                if constexpr (std::same_as<Tag, DeclarationTag>) {
                    return copy->origin;
                } else if constexpr (std::same_as<Tag, TypeTag>) {
                    return copy->types;
                } else {
                    return copy->values;
                }
            }();
            if (const auto found = copies.find(id.value()); found != copies.end()) {
                id = Id<Tag>::from_index(found->second);
                return;
            }
        }
    }
}

template <typename Value>
void remap(Value& value, const CopyMap& map)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::same_as<Type, std::string>
        || std::same_as<Type, std::filesystem::path>) {
        return;
    } else if constexpr (IsVector<Type>::value) {
        for (auto& item : value) {
            remap(item, map);
        }
    } else if constexpr (IsOptional<Type>::value) {
        if (value) {
            remap(*value, map);
        }
    } else if constexpr (IsPair<Type>::value) {
        remap(value.first, map);
        remap(value.second, map);
    } else if constexpr (IsSharedPtr<Type>::value) {
        if (value) {
            auto copy = std::make_shared<
                std::remove_const_t<typename Type::element_type>>(*value);
            remap(*copy, map);
            value = std::move(copy);
        }
    } else if constexpr (std::same_as<Type, vhdl::TypeIdentity>) {
        // An expression of a formal generic type has the actual's type
        // (6.5.3: the formal denotes the actual's subtype).
        if (value.kind == vhdl::TypeIdentity::Kind::declared
            && value.declared.valid()) {
            if (const auto found
                = map.generic_type_identity.find(value.declared.value());
                found != map.generic_type_identity.end()) {
                value = found->second;
                return;
            }
        }
        remap(value.declared, map);
    } else if constexpr (std::same_as<Type, vhdl::SubtypeIndication>) {
        // A subtype indication whose mark denotes a formal generic type is
        // the actual's subtype (6.5.3), with any constraint written here.
        if (value.written_type_mark && value.written_type_mark->selected) {
            if (const auto found = map.generic_type_subtype.find(
                    value.written_type_mark->selected->value());
                found != map.generic_type_subtype.end()
                && found->second != nullptr) {
                if (value.predefined_attribute) {
                    // `T'INDEX`, `T'ELEMENT`, `T'BASE` (16.2.3): the
                    // attribute of the actual's type mark.
                    if (found->second->written_type_mark) {
                        value.written_type_mark = found->second->written_type_mark;
                        value.type_mark = found->second->type_mark;
                        if (value.predefined_attribute_dimension) {
                            remap(*value.predefined_attribute_dimension, map);
                        }
                        remap(value.constraints, map);
                        remap(value.resolution_function, map);
                        return;
                    }
                }
                auto constraints = std::move(value.constraints);
                auto element_constraints = std::move(value.element_constraints);
                // O'SUBTYPE of an object of the formal type (16.2.2): the
                // copy's O constrains the actual's subtype
                // (complete_vhdl_object_subtype_prefixes).
                auto object_prefix = std::move(value.object_subtype_prefix);
                value = *found->second;
                if (object_prefix) {
                    remap(*object_prefix, map);
                    value.object_subtype_prefix = std::move(object_prefix);
                }
                if (!constraints.empty()) {
                    remap(constraints, map);
                    value.constraints = std::move(constraints);
                    value.unconstrained = false;
                }
                if (!element_constraints.empty()) {
                    remap(element_constraints, map);
                    value.element_constraints = std::move(element_constraints);
                }
                return;
            }
        }
        boost::pfr::for_each_field(
            value, [&](auto& field) { remap(field, map); });
    } else if constexpr (std::same_as<Type, vhdl::Expression>) {
        // A call of a formal generic subprogram whose actual is a predefined
        // operation applies that operation (6.5.4): written as the operator
        // (`f(a, b)` -> `a op b`, operands in formal order).
        // An implicit "=" / "/=" of a formal generic type (5.8.2) is the
        // actual type's explicit homograph where it has one (6.5.3): found
        // by the template operand's type (the formal type).
        std::optional<DeclarationId> type_operation;
        if (value.interpretation == vhdl::Interpretation::operation
            && value.predefined_operation != vhdl::PredefinedOperation::none
            && !value.operands.empty() && map.hir != nullptr
            && !map.generic_type_operations.empty()) {
            const auto* const operand = map.hir->find_expression(value.operands.front());
            if (operand != nullptr && operand->type.kind == vhdl::TypeIdentity::Kind::declared) {
                if (const auto found = map.generic_type_operations.find(operand->type.declared.value());
                    found != map.generic_type_operations.end()) {
                    if (const auto chosen = found->second->find(
                            static_cast<std::uint8_t>(value.predefined_operation));
                        chosen != found->second->end()) {
                        type_operation = chosen->second;
                    }
                }
            }
        }
        const CopyMap::PredefinedSubprogram* predefined = nullptr;
        if (value.resolved_declaration && !map.predefined_subprograms.empty()) {
            if (const auto found = map.predefined_subprograms.find(
                    value.resolved_declaration->value());
                found != map.predefined_subprograms.end()) {
                predefined = &found->second;
            }
        }
        boost::pfr::for_each_field(
            value, [&](auto& field) { remap(field, map); });
        if (type_operation) {
            value.interpretation = vhdl::Interpretation::function_call;
            value.predefined_operation = vhdl::PredefinedOperation::none;
            value.resolved_declaration = *type_operation;
            value.resolved_formals.clear();
            for (std::uint32_t index { }; index < value.operands.size(); ++index) {
                value.resolved_formals.push_back(index);
            }
        }
        if (predefined != nullptr) {
            if (value.resolved_formals.size() == value.operands.size()) {
                std::vector<ExpressionId> ordered(value.operands.size());
                bool complete = true;
                for (std::size_t index { }; index < value.operands.size(); ++index) {
                    const auto formal = value.resolved_formals[index];
                    if (formal >= ordered.size() || ordered[formal].valid()) {
                        complete = false;
                        break;
                    }
                    ordered[formal] = value.operands[index];
                }
                if (complete) {
                    value.operands = std::move(ordered);
                }
            }
            if (predefined->designator.empty()) {
                // A predefined function (TO_STRING, MINIMUM, ...): the call
                // keeps its form and names the function (6.5.4).
                if (value.referenced_name) {
                    auto& name = *value.referenced_name;
                    name.canonical = predefined->identifier;
                    name.spelling = predefined->identifier;
                    name.symbol = support::vhdl_symbol(predefined->identifier);
                    name.selected.reset();
                    name.overloads.clear();
                    name.standard = predefined->standard;
                }
                value.resolved_declaration.reset();
                value.resolved_standard = predefined->standard;
                value.predefined_operation = predefined->operation;
                value.interpretation = predefined->standard != support::StandardDeclaration::none
                    ? vhdl::Interpretation::function_call
                    : vhdl::Interpretation::operation;
                return;
            }
            if (value.kind == vhdl::ExpressionKind::call) {
                value.kind = value.operands.size() == 2U ? vhdl::ExpressionKind::binary
                                                         : vhdl::ExpressionKind::unary;
            }
            value.text = predefined->designator;
            // The operator node the call becomes (9.2) carries the operator
            // its designator, an operator symbol (4.2), spells (gate BD2 E7.0).
            value.operator_symbol = support::vhdl_operator_of_symbol(predefined->designator);
            value.referenced_name.reset();
            value.operator_symbol_call = false;
            value.argument_names.clear();
            value.argument_symbols.clear();
            value.resolved_declaration.reset();
            value.resolved_standard = predefined->standard;
            value.predefined_operation = predefined->operation;
            value.interpretation = predefined->standard != support::StandardDeclaration::none
                ? vhdl::Interpretation::function_call
                : vhdl::Interpretation::operation;
            value.resolved_formals.clear();
            if (predefined->standard != support::StandardDeclaration::none) {
                for (std::uint32_t index { }; index < value.operands.size(); ++index) {
                    value.resolved_formals.push_back(index);
                }
            }
        }
    } else if constexpr (std::same_as<Type, vhdl::Name>) {
        // A member of a formal generic package (6.5.5) denotes the actual
        // instance's copy of it; a formal generic type is now a subtype.
        if (value.selected) {
            remap(*value.selected, map);
        }
        for (auto& id : value.overloads) {
            remap(id, map);
        }
        remap(value.construct, map);
    } else if constexpr (std::is_aggregate_v<Type>) {
        boost::pfr::for_each_field(
            value, [&](auto& field) { remap(field, map); });
    }
}

} // namespace

std::vector<VhdlGenericActual::Part> vhdl_generic_type_parts(const CompiledDesign& design,
    const vhdl_names::Types& types, const vhdl::Declaration& formal,
    const vhdl::TypeIdentity& actual)
{
    std::vector<VhdlGenericActual::Part> result;
    for (const auto& part : vhdl_names::interface_part_actuals(design, types, formal, actual)) {
        auto subtype = vhdl_names::subtype_of(design, types, part.type);
        if (!subtype) {
            continue;
        }
        result.push_back({ part.part, std::move(*subtype), part.type });
    }
    return result;
}

namespace {

[[nodiscard]] bool generic_form(const vhdl::DeclarationForm form) noexcept
{
    switch (form) {
    case vhdl::DeclarationForm::generic_constant:
    case vhdl::DeclarationForm::generic_type:
    case vhdl::DeclarationForm::generic_function:
    case vhdl::DeclarationForm::generic_procedure:
    case vhdl::DeclarationForm::generic_package:
        return true;
    default:
        return false;
    }
}

/// The formal generics of `actuals` in `map` (6.5.3-6.5.5, 6.5.7.2): a
/// generic type denotes its actual's subtype and type (and its implicit
/// operations the actual type's explicit homographs), a generic subprogram
/// its actual declaration or predefined operation, a generic package its
/// actual instance's copies. Shared by 4.9/4.4 copies and by the
/// substitution of an entity, component or block specialization (one
/// binder). False with `error` for a formal without an actual.
[[nodiscard]] bool bind_generic_actuals(const vhdl::Hir& hir,
    const std::span<const VhdlGenericActual> actuals, CopyMap& map, std::string& error)
{
    for (const auto& generic : actuals) {
        const auto* const declaration = hir.find_declaration(generic.formal);
        if (declaration == nullptr || !generic_form(declaration->form)
            || generic.keep_formal) {
            continue;
        }
        const auto* const actual = &generic;
        switch (declaration->form) {
        case vhdl::DeclarationForm::generic_type:
            if (actual == nullptr || !actual->type) {
                error = "formal generic type '" + declaration->name
                    + "' has no actual";
                return false;
            }
            map.generic_type_subtype.emplace(
                declaration->id.value(), &*actual->type);
            if (declaration->declared_type) {
                map.generic_type_identity.emplace(
                    declaration->declared_type->value(), actual->type_identity);
                // The model types based on the formal type (subtypes of it)
                // are based on the actual's type in the copy (6.5.3).
                if (actual->type->type_mark.target.valid()) {
                    map.type.emplace(declaration->declared_type->value(),
                        actual->type->type_mark.target.value());
                }
                if (!actual->type_operations.empty()) {
                    map.generic_type_operations.emplace(
                        declaration->declared_type->value(), &actual->type_operations);
                }
            }
            // Its anonymous parts denote the actual's parts (6.5.3).
            for (const auto& part : actual->parts) {
                const auto* const part_declaration = hir.find_declaration(part.declaration);
                if (part_declaration == nullptr) {
                    continue;
                }
                map.generic_type_subtype.emplace(part.declaration.value(), &part.type);
                if (part_declaration->declared_type) {
                    map.generic_type_identity.emplace(
                        part_declaration->declared_type->value(), part.identity);
                    if (part.type.type_mark.target.valid()) {
                        map.type.emplace(part_declaration->declared_type->value(),
                            part.type.type_mark.target.value());
                    }
                }
            }
            break;
        case vhdl::DeclarationForm::generic_function:
        case vhdl::DeclarationForm::generic_procedure:
            if (actual != nullptr && !actual->subprogram
                && (actual->subprogram_standard != support::StandardDeclaration::none
                    || actual->subprogram_operation != vhdl::PredefinedOperation::none)) {
                map.predefined_subprograms.emplace(declaration->id.value(),
                    CopyMap::PredefinedSubprogram { actual->subprogram_standard,
                        actual->subprogram_operation, actual->subprogram_designator,
                        actual->subprogram_identifier });
                break;
            }
            if (actual == nullptr || !actual->subprogram) {
                error = "formal generic subprogram '" + declaration->name
                    + "' has no actual";
                return false;
            }
            // A call of the formal calls the actual (6.5.4).
            map.declaration.emplace(
                declaration->id.value(), actual->subprogram->value());
            break;
        case vhdl::DeclarationForm::generic_package:
            if (actual == nullptr || actual->package_copy == nullptr) {
                error = "formal generic package '" + declaration->name
                    + "' has no actual instance";
                return false;
            }
            // The formal is copied as a declaration denoting the actual's
            // region (Declaration::nested_scope, 6.5.5); references to its
            // members map to the actual's copies.
            map.package_copies.emplace(
                declaration->id.value(), actual->package_copy);
            for (const auto& [formal, subtype] : actual->package_type_subtypes) {
                map.generic_type_subtype.emplace(formal, subtype);
            }
            for (const auto& [type, identity] : actual->package_type_identities) {
                map.generic_type_identity.emplace(type, identity);
            }
            break;
        default:
            break;
        }
    }
    return true;
}

} // namespace

std::optional<VhdlInstantiationResult> instantiate_vhdl_package(
    CompiledDesign& design, const VhdlPackageInstantiation& request,
    std::string& error)
{
    const auto* const items_view = design.vhdl_unit_items(request.template_unit);
    if (items_view == nullptr) {
        error = "the uninstantiated package has no analyzed declarations";
        return std::nullopt;
    }
    // Positions into the HIR tables, held before the tables grow.
    const CompiledVhdlUnitItems items = *items_view;
    const auto& model = design.semantics;

    // The template's scopes: its declarative region and those within it.
    // A formal generic subprogram is replaced by its actual (6.5.4), so its
    // own region (its formal parameters) is not part of the copy.
    std::unordered_set<std::uint32_t> replaced_scopes;
    for (const auto position : items.declarations) {
        const auto& declaration = design.vhdl_hir.declarations()[position];
        if (declaration.scope == request.template_scope && declaration.nested_scope
            && (declaration.form == vhdl::DeclarationForm::generic_function
                || declaration.form == vhdl::DeclarationForm::generic_procedure)) {
            replaced_scopes.insert(declaration.nested_scope->value());
        }
    }
    std::vector<ScopeId> template_scopes;
    {
        std::deque<ScopeId> pending { request.template_scope };
        while (!pending.empty()) {
            const auto scope = pending.front();
            pending.pop_front();
            if (replaced_scopes.contains(scope.value())) {
                continue;
            }
            template_scopes.push_back(scope);
            for (const auto child : design.scope_children(scope)) {
                pending.push_back(child);
            }
        }
    }
    std::unordered_set<std::uint32_t> in_template;
    for (const auto scope : template_scopes) {
        in_template.insert(scope.value());
    }
    // A package or subprogram region declares no process or instance (4.7,
    // 4.3); the template's unit may (an architecture's generic subprogram).
    for (const auto position : items.processes) {
        if (in_template.contains(design.vhdl_hir.processes()[position].scope.value())) {
            error = "the uninstantiated region holds a process";
            return std::nullopt;
        }
    }
    for (const auto position : items.instances) {
        if (in_template.contains(design.vhdl_hir.instances()[position].scope.value())) {
            error = "the uninstantiated region holds an instance";
            return std::nullopt;
        }
    }

    CopyMap map;
    map.hir = &design.vhdl_hir;
    // The formals and their actuals (6.5.7.2).
    std::unordered_map<std::uint32_t, const VhdlGenericActual*> actual_of;
    for (const auto& actual : request.actuals) {
        actual_of.emplace(actual.formal.value(), &actual);
    }
    // A body's references to the package declaration's entities denote
    // their copies (4.9).
    if (request.declaration_copies != nullptr) {
        map.declaration = *request.declaration_copies;
    }
    if (request.type_copies != nullptr) {
        map.type = *request.type_copies;
    }
    if (request.value_copies != nullptr) {
        map.value = *request.value_copies;
    }

    // Ids are positions in the model tables: the k-th record added to a
    // table gets id size + k.
    const auto next_id = [](const std::size_t size, std::uint32_t& count) {
        return static_cast<std::uint32_t>(size + count++);
    };
    std::uint32_t scopes_added { };
    std::uint32_t declarations_added { };
    std::uint32_t types_added { };
    std::uint32_t values_added { };
    std::uint32_t expressions_added { };
    std::uint32_t statements_added { };

    for (const auto scope : template_scopes) {
        if (scope == request.template_scope && request.target_scope) {
            map.scope.emplace(scope.value(), request.target_scope->value());
        } else {
            map.scope.emplace(scope.value(),
                next_id(model.scopes().size(), scopes_added));
        }
    }

    const auto& hir = design.vhdl_hir;
    std::vector<const vhdl::Declaration*> declarations;
    for (const auto position : items.declarations) {
        const auto& declaration = hir.declarations()[position];
        if (!in_template.contains(declaration.scope.value())) {
            continue; // a declaration of the template's unit outside its region
        }
        declarations.push_back(&declaration);
    }
    // Formal generics first: their actuals decide how the rest is copied.
    std::unordered_set<std::uint32_t> kept;
    for (const auto& generic : request.actuals) {
        if (generic.keep_formal) {
            kept.insert(generic.formal.value());
        }
    }
    if (!bind_generic_actuals(hir, request.actuals, map, error)) {
        return std::nullopt;
    }
    // Every other declaration (and a generic constant, which becomes a
    // constant of the generic-mapped package, 4.9) gets a copy.
    std::vector<const vhdl::Declaration*> copied;
    for (const auto* const declaration : declarations) {
        // A formal generic subprogram is replaced by its actual: a
        // declaration (mapped) or a predefined operation (calls rewritten).
        if (map.declaration.contains(declaration->id.value())
            || map.predefined_subprograms.contains(declaration->id.value())) {
            continue;
        }
        copied.push_back(declaration);
        map.declaration.emplace(declaration->id.value(),
            next_id(model.declarations().size(), declarations_added));
        if (declaration->declared_value) {
            map.value.emplace(declaration->declared_value->value(),
                next_id(model.values().size(), values_added));
        }
    }
    // The name of a formal generic subprogram denotes its actual where it is
    // visible through the instance (`use I.all`, `I.F`; 4.9, 6.5.6.1): the
    // copy declares it as an alias of the actual with the formal's profile
    // (6.6.3). References inside the template are mapped to the actual.
    std::vector<std::pair<const vhdl::Declaration*, std::uint32_t>> formal_aliases;
    for (const auto* const declaration : declarations) {
        if (declaration->scope == request.template_scope
            && (declaration->form == vhdl::DeclarationForm::generic_function
                || declaration->form == vhdl::DeclarationForm::generic_procedure)
            && (map.declaration.contains(declaration->id.value())
                || map.predefined_subprograms.contains(declaration->id.value()))) {
            formal_aliases.emplace_back(declaration,
                next_id(model.declarations().size(), declarations_added));
        }
    }
    std::vector<const vhdl::TypeDefinition*> types;
    for (const auto position : items.types) {
        const auto& type = hir.types()[position];
        const auto* const owner = type.declaration.valid()
            ? hir.find_declaration(type.declaration)
            : nullptr;
        // A formal generic type's own definition is replaced by its actual.
        if (owner != nullptr && owner->form == vhdl::DeclarationForm::generic_type
            && owner->scope == request.template_scope
            && !kept.contains(owner->id.value())) {
            continue;
        }
        const auto model_type = model.types().size() > type.id.value()
            ? &model.types()[type.id.value()]
            : nullptr;
        if (model_type == nullptr || !in_template.contains(model_type->scope.value())) {
            continue;
        }
        types.push_back(&type);
        map.type.emplace(type.id.value(), next_id(model.types().size(), types_added));
    }
    std::vector<const vhdl::Expression*> expressions;
    for (const auto position : items.expressions) {
        const auto& expression = hir.expressions()[position];
        const auto& identity = model.expression_identities()[expression.id.value()];
        if (!in_template.contains(identity.scope.value())) {
            continue;
        }
        expressions.push_back(&expression);
        map.expression.emplace(expression.id.value(),
            next_id(model.expression_identities().size(), expressions_added));
    }
    std::vector<const vhdl::Statement*> statements;
    for (const auto position : items.statements) {
        const auto& statement = hir.statements()[position];
        const auto& identity = model.statement_identities()[statement.id.value()];
        if (!in_template.contains(identity.scope.value())) {
            continue;
        }
        statements.push_back(&statement);
        map.statement.emplace(statement.id.value(),
            next_id(model.statement_identities().size(), statements_added));
    }

    // Build every copy (reading the template records) before any table
    // grows: the template's records live in those tables.
    std::vector<Scope> new_scopes;
    for (const auto scope : template_scopes) {
        if (scope == request.template_scope && request.target_scope) {
            continue;
        }
        auto record = model.scopes()[scope.value()];
        record.unit = request.target_unit;
        if (scope == request.template_scope) {
            record.parent = request.target_parent;
            record.name = request.name;
        } else {
            remap(record.parent, map);
        }
        record.id = ScopeId::from_index(map.scope.at(scope.value()));
        new_scopes.push_back(std::move(record));
    }
    std::vector<semantic::Declaration> new_model_declarations;
    std::vector<vhdl::Declaration> new_declarations;
    std::vector<Value> new_values;
    for (const auto* const declaration : copied) {
        auto record = model.declarations()[declaration->id.value()];
        record.id = DeclarationId::from_index(map.declaration.at(declaration->id.value()));
        remap(record.scope, map);
        auto copy = *declaration;
        copy.id = record.id;
        remap(copy, map);
        if (kept.contains(declaration->id.value())) {
            // A formal copy keeps the formal generic (6.5.5).
        } else if (declaration->form == vhdl::DeclarationForm::generic_package) {
            if (const auto found = actual_of.find(declaration->id.value());
                found != actual_of.end() && found->second->package_region) {
                copy.nested_scope = *found->second->package_region;
            }
        } else if (declaration->form == vhdl::DeclarationForm::generic_constant) {
            // A constant of the generic-mapped package with the actual's
            // value, or the formal's default (4.9, 6.5.6.2).
            copy.form = vhdl::DeclarationForm::constant;
            record.kind = DeclarationKind::constant;
            copy.object_class = vhdl::ObjectClass::constant;
            copy.direction = vhdl::Direction::unknown;
            if (const auto found = actual_of.find(declaration->id.value());
                found != actual_of.end() && found->second->value) {
                copy.initializer = *found->second->value;
            } else if (!copy.initializer) {
                error = "formal generic constant '" + declaration->name
                    + "' has no actual and no default";
                return std::nullopt;
            }
        } else if (declaration->form == vhdl::DeclarationForm::generic_type) {
            // `subtype T is <actual>` (6.5.3).
            copy.form = vhdl::DeclarationForm::subtype;
            record.kind = DeclarationKind::subtype;
            copy.subtype = *actual_of.at(declaration->id.value())->type;
            copy.default_type.reset();
            copy.declared_type.reset();
        } else if (declaration->form == vhdl::DeclarationForm::interface_type_part) {
            // An anonymous part of a formal generic type: an unnamed subtype
            // of the actual's corresponding part (6.5.3).
            if (const auto found = map.generic_type_subtype.find(declaration->id.value());
                found != map.generic_type_subtype.end() && found->second != nullptr) {
                copy.form = vhdl::DeclarationForm::subtype;
                record.kind = DeclarationKind::subtype;
                copy.subtype = *found->second;
                copy.declared_type.reset();
            }
        }
        // A deferred constant's or subprogram's completion in the template's
        // body is completed by the copy of the body (made where the body
        // is); one inside the copied region (a nested instance's copied
        // body) is that completion's copy, already mapped.
        if (!declaration->completion
            || !map.declaration.contains(declaration->completion->value())) {
            copy.completion.reset();
            copy.completion_source.reset();
        }
        if (declaration->declared_value) {
            auto value = model.values()[declaration->declared_value->value()];
            value.id = ValueId::from_index(map.value.at(declaration->declared_value->value()));
            remap(value.scope, map);
            remap(value.type, map);
            new_values.push_back(std::move(value));
        }
        // Its meaning is that of the template declaration (4.9); a copy of a
        // copy names the declaration it was copied from.
        copy.instance_origin = declaration->id;
        new_model_declarations.push_back(std::move(record));
        new_declarations.push_back(std::move(copy));
    }
    for (const auto& [formal, alias_id] : formal_aliases) {
        auto record = model.declarations()[formal->id.value()];
        record.id = DeclarationId::from_index(alias_id);
        remap(record.scope, map);
        record.kind = DeclarationKind::alias;
        vhdl::Declaration alias;
        alias.id = record.id;
        alias.scope = record.scope;
        alias.form = vhdl::DeclarationForm::alias;
        // The formal it stands for (an interface package's formal copy maps
        // its formal subprogram to this alias, 6.5.5); references inside the
        // template map to the actual itself.
        alias.instance_origin = formal->id;
        alias.name = formal->name;
        alias.source = formal->source;
        alias.origin = formal->origin;
        vhdl::Name target;
        target.source = formal->source;
        if (const auto predefined = map.predefined_subprograms.find(formal->id.value());
            predefined != map.predefined_subprograms.end()) {
            const auto& actual = predefined->second;
            target.spelling = !actual.designator.empty() ? actual.designator
                : !actual.identifier.empty()             ? actual.identifier
                                                         : formal->name;
            target.standard = actual.standard;
            // A predefined operation of the actual (a STANDARD row or an
            // implicit operation): the complete result names no declaration;
            // the implicit operation is stored (gate BD2 K4), its types are
            // the formal's profile (the alias signature below).
            target.predefined_operation = actual.operation;
            target.analyzed = true;
        } else {
            const auto actual_id = DeclarationId::from_index(map.declaration.at(formal->id.value()));
            const auto* const actual = hir.find_declaration(actual_id);
            target.spelling = actual != nullptr ? actual->name : formal->name;
            // The complete result (12.3): the one subprogram the actual
            // denotes, as typing stores an alias target.
            target.selected = actual_id;
            target.overloads = { actual_id };
            target.analyzed = true;
        }
        target.canonical = support::canonical_vhdl_spelling(target.spelling);
        target.symbol = support::vhdl_symbol(target.text());
        alias.alias_target = std::move(target);
        vhdl::AliasSignature signature;
        if (formal->callable) {
            for (const auto parameter : formal->callable->formals) {
                const auto* const record_of = hir.find_declaration(parameter);
                if (record_of == nullptr || !record_of->subtype) {
                    error = "formal generic subprogram '" + formal->name
                        + "' has a parameter without a subtype";
                    return std::nullopt;
                }
                auto subtype = *record_of->subtype;
                remap(subtype, map);
                signature.parameters.push_back(std::move(subtype));
            }
            if (formal->callable->return_type) {
                auto result = *formal->callable->return_type;
                remap(result, map);
                signature.result = std::move(result);
            }
        }
        alias.alias_signature = std::move(signature);
        new_model_declarations.push_back(std::move(record));
        new_declarations.push_back(std::move(alias));
    }
    std::vector<Type> new_model_types;
    std::vector<vhdl::TypeDefinition> new_types;
    for (const auto* const type : types) {
        auto record = model.types()[type->id.value()];
        record.id = TypeId::from_index(map.type.at(type->id.value()));
        remap(record.scope, map);
        remap(record.base, map);
        auto copy = *type;
        copy.id = record.id;
        remap(copy, map);
        new_model_types.push_back(std::move(record));
        new_types.push_back(std::move(copy));
    }
    std::vector<ExpressionIdentity> new_expression_identities;
    std::vector<vhdl::Expression> new_expressions;
    for (const auto* const expression : expressions) {
        auto identity = model.expression_identities()[expression->id.value()];
        identity.id = ExpressionId::from_index(map.expression.at(expression->id.value()));
        remap(identity.scope, map);
        auto copy = *expression;
        copy.id = identity.id;
        remap(copy, map);
        new_expression_identities.push_back(std::move(identity));
        new_expressions.push_back(std::move(copy));
    }
    std::vector<StatementIdentity> new_statement_identities;
    std::vector<vhdl::Statement> new_statements;
    for (const auto* const statement : statements) {
        auto identity = model.statement_identities()[statement->id.value()];
        identity.id = StatementId::from_index(map.statement.at(statement->id.value()));
        remap(identity.scope, map);
        auto copy = *statement;
        copy.id = identity.id;
        remap(copy, map);
        new_statement_identities.push_back(std::move(identity));
        new_statements.push_back(std::move(copy));
    }

    // Append, checking each id is the predicted position.
    auto& output_model = design.mutable_semantics();
    const auto check = [&](const auto got, const auto wanted, const char* what) {
        if (got.value() != wanted.value()) {
            error = std::string { "instantiation id mismatch: " } + what;
            return false;
        }
        return true;
    };
    VhdlInstantiationResult result;
    result.scope = ScopeId::from_index(map.scope.at(request.template_scope.value()));
    for (auto& scope : new_scopes) {
        const auto id = output_model.add_scope(scope.unit, scope.parent,
            scope.name, scope.source, scope.origin, scope.role);
        if (!check(id, scope.id, "scope")) {
            return std::nullopt;
        }
        result.scopes.push_back(id);
    }
    // Types first: a value's type may be one of the copies.
    for (auto& record : new_model_types) {
        const auto id = output_model.add_type(record.scope, record.kind,
            record.name, record.base, record.source, record.origin);
        if (!check(id, record.id, "type")) {
            return std::nullopt;
        }
    }
    for (auto& value : new_values) {
        const auto id = output_model.add_value(value.scope, value.kind,
            value.name, value.type, value.source, value.origin);
        if (!check(id, value.id, "value")) {
            return std::nullopt;
        }
    }
    for (auto& record : new_model_declarations) {
        const auto id = output_model.add_declaration(
            record.scope, record.kind, record.name, record.source, record.origin);
        if (!check(id, record.id, "declaration")) {
            return std::nullopt;
        }
    }
    for (auto& identity : new_expression_identities) {
        const auto id = output_model.add_expression_identity(
            identity.scope, identity.source, identity.origin);
        if (!check(id, identity.id, "expression")) {
            return std::nullopt;
        }
    }
    for (auto& identity : new_statement_identities) {
        const auto id = output_model.add_statement_identity(
            identity.scope, identity.source, identity.origin);
        if (!check(id, identity.id, "statement")) {
            return std::nullopt;
        }
    }
    auto& output = design.mutable_vhdl();
    // The copies are declarations of the instantiating unit (Unit::
    // declarations lists every declaration of a unit, nested ones too).
    const auto target = design.find_unit(request.target_unit);
    const auto* const target_unit = target ? target->vhdl : nullptr;
    // Everything read from the template's records is read before the HIR
    // tables grow (appending may move them).
    for (const auto* const declaration : copied) {
        result.origin.emplace(
            declaration->id.value(), map.declaration.at(declaration->id.value()));
        if (declaration->declared_value) {
            if (const auto found = map.value.find(declaration->declared_value->value());
                found != map.value.end()) {
                result.values.emplace(declaration->declared_value->value(), found->second);
            }
        }
    }
    for (const auto* const type : types) {
        result.types.emplace(type->id.value(), map.type.at(type->id.value()));
    }
    // The copies whose template declaration the template unit lists, in its
    // order (the declarative items; formals and locals of subprograms are
    // not listed), become declarations of the instantiating unit.
    std::vector<DeclarationId> listed;
    const auto source = design.find_unit(request.template_unit);
    if (source && source->vhdl != nullptr) {
        for (const auto id : source->vhdl->declarations) {
            if (const auto found = result.origin.find(id.value());
                found != result.origin.end()) {
                listed.push_back(DeclarationId::from_index(found->second));
            }
        }
    }
    // The formal subprograms' aliases (references to the formals map to the
    // actuals, not to them: they are not origins).
    for (const auto& [formal, alias_id] : formal_aliases) {
        listed.push_back(DeclarationId::from_index(alias_id));
    }
    // The design-wide tables grow by a quarter at a time, not by doubling:
    // an instance appends to vectors holding every record of the design and
    // its environment (6,700 declarations of 992 B for UVVM's), and doubling
    // left old and new storage alive at once, the compile's peak (massif:
    // 17.7 MB of a VIP compile's 58 MB), then the doubled capacity unused.
    const auto reserve_for = [](auto& table, const std::size_t added) {
        if (table.capacity() - table.size() < added) {
            table.reserve(std::max(table.size() + added, table.size() + table.size() / 4U));
        }
    };
    reserve_for(output.mutable_declarations(), new_declarations.size());
    reserve_for(output.mutable_types(), new_types.size());
    reserve_for(output.mutable_expressions(), new_expressions.size());
    reserve_for(output.mutable_statements(), new_statements.size());
    for (auto& declaration : new_declarations) {
        result.declarations.push_back(declaration.id);
        output.mutable_declarations().push_back(std::move(declaration));
    }
    // Only a design-unit instance (4.9, 13.1) declares the copies as its own
    // declarative items. A local instance's or a formal copy's region is a
    // nested declarative region (its members are named through the instance,
    // 12.3), and a body copy's declarations are not package members (4.8): they
    // are no declarations of the enclosing unit (its generics, ports, members).
    if (target_unit != nullptr && request.target_scope
        && request.declaration_copies == nullptr) {
        auto& units = output.mutable_units();
        auto& unit = units[static_cast<std::size_t>(target_unit - units.data())];
        unit.declarations.insert(unit.declarations.end(), listed.begin(), listed.end());
        output.note_structure_changed();
    }
    for (auto& type : new_types) {
        output.mutable_types().push_back(std::move(type));
    }
    for (auto& expression : new_expressions) {
        output.mutable_expressions().push_back(std::move(expression));
    }
    for (auto& statement : new_statements) {
        output.mutable_statements().push_back(std::move(statement));
    }
    return result;
}

namespace {

// Whether `value` holds an id or type identity the substitution maps.
template <typename Value>
bool mentions(const Value& value, const CopyMap& map);

template <typename Tag>
bool mentions(const Id<Tag>& id, const CopyMap& map)
{
    const auto* const ids = map_for<Tag>(map);
    return ids != nullptr && id.valid() && ids->contains(id.value());
}

template <typename Value>
bool mentions(const Value& value, const CopyMap& map)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::same_as<Type, std::string>
        || std::same_as<Type, std::filesystem::path>) {
        return false;
    } else if constexpr (IsVector<Type>::value) {
        return std::ranges::any_of(value, [&](const auto& item) { return mentions(item, map); });
    } else if constexpr (IsOptional<Type>::value) {
        return value && mentions(*value, map);
    } else if constexpr (IsPair<Type>::value) {
        return mentions(value.first, map) || mentions(value.second, map);
    } else if constexpr (IsSharedPtr<Type>::value) {
        return value && mentions(*value, map);
    } else if constexpr (std::same_as<Type, vhdl::TypeIdentity>) {
        return (value.kind == vhdl::TypeIdentity::Kind::declared && value.declared.valid()
                   && map.generic_type_identity.contains(value.declared.value()))
            || mentions(value.declared, map);
    } else if constexpr (std::same_as<Type, vhdl::SubtypeIndication>) {
        // remap() replaces an indication whose mark denotes a formal generic
        // type by the actual's subtype (6.5.3), whatever ids the actual has
        // (a STANDARD actual has no model type for map.type to name).
        if (value.written_type_mark && value.written_type_mark->selected
            && map.generic_type_subtype.contains(value.written_type_mark->selected->value())) {
            return true;
        }
        bool found = false;
        boost::pfr::for_each_field(value, [&](const auto& field) {
            found = found || mentions(field, map);
        });
        return found;
    } else if constexpr (std::same_as<Type, vhdl::Expression>) {
        // The rewrites remap() makes beyond its ids: an implicit operation
        // of a formal generic type that denotes the actual type's explicit
        // homograph, a call of a formal whose actual is predefined.
        if (value.interpretation == vhdl::Interpretation::operation
            && value.predefined_operation != vhdl::PredefinedOperation::none
            && !value.operands.empty() && map.hir != nullptr
            && !map.generic_type_operations.empty()) {
            const auto* const operand = map.hir->find_expression(value.operands.front());
            if (operand != nullptr && operand->type.kind == vhdl::TypeIdentity::Kind::declared) {
                if (const auto found = map.generic_type_operations.find(operand->type.declared.value());
                    found != map.generic_type_operations.end()
                    && found->second->contains(static_cast<std::uint8_t>(value.predefined_operation))) {
                    return true;
                }
            }
        }
        if (value.resolved_declaration
            && map.predefined_subprograms.contains(value.resolved_declaration->value())) {
            return true;
        }
        bool found = false;
        boost::pfr::for_each_field(value, [&](const auto& field) {
            found = found || mentions(field, map);
        });
        return found;
    } else if constexpr (std::is_aggregate_v<Type>) {
        bool found = false;
        boost::pfr::for_each_field(value, [&](const auto& field) {
            found = found || mentions(field, map);
        });
        return found;
    } else {
        return false;
    }
}

} // namespace

void substitute_vhdl_interface_actuals(SpecializedHirUnit& specialization,
    const std::span<const UnitId> units,
    const std::span<const SpecializedHirActualIdentity> bound)
{
    // An unconstrained formal takes its index ranges from an actual
    // evaluated at elaboration (IEEE 1076-2008 6.5.6.2, 5.3.2.2).
    for (const auto& actual : bound) {
        if (!actual.vhdl_elaborated_subtype) {
            continue;
        }
        const auto declaration = specialization.find_declaration(actual.declaration);
        if (!declaration || declaration->vhdl == nullptr) {
            continue;
        }
        auto replacement = *declaration->vhdl;
        replacement.subtype = *actual.vhdl_elaborated_subtype;
        static_cast<void>(specialization.replace(std::move(replacement)));
    }
    const auto& design = specialization.design();
    const VhdlInterfacePackageMap interface_packages { design };
    // The interface packages associated here and their actual instances.
    std::unordered_map<std::uint32_t, VhdlPackageInstanceActual> actuals;
    for (const auto& actual : bound) {
        const auto* const formal = design.vhdl_hir.find_declaration(actual.declaration);
        if (formal == nullptr || formal->form != vhdl::DeclarationForm::generic_package
            || !formal->nested_scope) {
            continue;
        }
        if (actual.actual_declaration) {
            actuals.emplace(actual.declaration.value(),
                VhdlPackageInstanceActual { *actual.actual_declaration, std::nullopt });
        } else if (actual.actual_expression) {
            // A library-level instance: the unit the name analysis stored.
            if (const auto instance
                = interface_packages.actual_of_expression(*actual.actual_expression, { })) {
                actuals.emplace(actual.declaration.value(), *instance);
            }
        }
    }
    const VhdlInterfaceActualOf actual_of = [&](const DeclarationId interface_declaration)
        -> std::optional<VhdlPackageInstanceActual> {
        const auto found = actuals.find(interface_declaration.value());
        return found == actuals.end() ? std::nullopt : std::optional { found->second };
    };
    CopyMap map;
    map.hir = &design.vhdl_hir;
    map.substitute = true;
    const auto& types = design.vhdl_hir.types();
    for (const auto& [interface, actual] : actuals) {
        const auto* const formal
            = design.vhdl_hir.find_declaration(DeclarationId::from_index(interface));
        for (const auto member : design.vhdl_copy_declarations(*formal->nested_scope)) {
            const auto mapped = interface_packages.counterpart(member, actual_of);
            const auto* const from = design.vhdl_hir.find_declaration(member);
            const auto* to = mapped ? design.vhdl_hir.find_declaration(*mapped) : nullptr;
            if (from == nullptr || to == nullptr) {
                continue;
            }
            // A formal generic subprogram's counterpart is the alias of the
            // actual the actual's copy declares (6.5.4): calls denote the
            // actual subprogram.
            auto target = *mapped;
            if (to->form == vhdl::DeclarationForm::alias && to->alias_target
                && to->alias_target->selected) {
                target = *to->alias_target->selected;
            }
            map.declaration.emplace(member.value(), target.value());
            // A formal generic type the formal copy keeps formal: the
            // actual's subtype (6.5.3); the copy in the actual instance is
            // `subtype T is <actual>`.
            if (vhdl::is_interface_type(from->form) && to->subtype) {
                map.generic_type_subtype.emplace(member.value(), &*to->subtype);
                if (from->declared_type) {
                    if (const auto type = interface_packages.counterpart_type(
                            *from->declared_type, actual_of)) {
                        vhdl::TypeIdentity identity;
                        identity.kind = vhdl::TypeIdentity::Kind::declared;
                        identity.declared = *type;
                        map.generic_type_identity.emplace(from->declared_type->value(), identity);
                    }
                }
            }
            const auto own = design.vhdl_types_declared_by(member);
            const auto other = design.vhdl_types_declared_by(*mapped);
            for (std::size_t index { }; index < std::min(own.size(), other.size()); ++index) {
                map.type.emplace(types[own[index]].id.value(), types[other[index]].id.value());
            }
            if (from->declared_value && to->declared_value) {
                map.value.emplace(from->declared_value->value(), to->declared_value->value());
            }
        }
    }
    // The generic types and subprograms of the entity (or component) the
    // specialization binds (6.5.6.1-6.5.6.2): a formal generic type denotes
    // its actual's subtype, its implicit operations the actual type's
    // explicit homographs, a formal generic subprogram its actual (6.5.3,
    // 6.5.4) -- the binder of 4.9/4.4 copies.
    const vhdl_names::Types typing_types { design };
    std::vector<VhdlGenericActual> generics;
    generics.reserve(bound.size());
    for (const auto& actual : bound) {
        const auto* const formal = design.vhdl_hir.find_declaration(actual.declaration);
        if (formal == nullptr || design.vhdl_copy_region(formal->scope)) {
            continue;
        }
        VhdlGenericActual generic;
        generic.formal = formal->id;
        if (formal->form == vhdl::DeclarationForm::generic_type && actual.vhdl_type) {
            generic.type = *actual.vhdl_type;
            generic.type_identity = typing_types.of_subtype(*actual.vhdl_type);
            if (generic.type_identity.kind == vhdl::TypeIdentity::Kind::none) {
                continue;
            }
            generic.type_operations = vhdl_names::type_operations(typing_types, generic.type_identity);
            generic.parts = vhdl_generic_type_parts(design, typing_types, *formal,
                generic.type_identity);
        } else if ((formal->form == vhdl::DeclarationForm::generic_function
                       || formal->form == vhdl::DeclarationForm::generic_procedure)
            && actual.actual_declaration) {
            generic.subprogram = *actual.actual_declaration;
        } else if (const auto* const predefined = formal->callable && actual.actual_expression
                       ? design.vhdl_hir.find_expression(*actual.actual_expression)
                       : nullptr;
            predefined != nullptr
            && (predefined->resolved_standard != support::StandardDeclaration::none
                || predefined->predefined_operation != vhdl::PredefinedOperation::none)) {
            // A predefined actual analysis decided at the instantiation (a
            // STANDARD function row or an implicit operation, 6.5.7.2, C4b):
            // calls of the formal become that operation, written with the
            // actual's operator symbol, or call it by its identifier.
            generic.subprogram_standard = predefined->resolved_standard;
            generic.subprogram_operation = predefined->predefined_operation;
            std::string_view text = predefined->referenced_name
                ? predefined->referenced_name->text()
                : std::string_view { predefined->text };
            if (text.size() >= 2U && text.front() == '"' && text.back() == '"') {
                text = text.substr(1U, text.size() - 2U);
            }
            std::string lowered;
            for (const char c : text) {
                lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
            if (predefined->kind == vhdl::ExpressionKind::string_literal
                || vhdl::operator_designator(lowered)) {
                generic.subprogram_designator = std::move(lowered);
            } else {
                generic.subprogram_identifier = std::move(lowered);
            }
        } else {
            continue;
        }
        generics.push_back(std::move(generic));
    }
    std::string error;
    if (!bind_generic_actuals(design.vhdl_hir, generics, map, error)) {
        throw std::logic_error { "VHDL specialization: " + error };
    }
    if (map.declaration.empty() && map.generic_type_subtype.empty()
        && map.generic_type_identity.empty() && map.type.empty() && map.value.empty()) {
        return;
    }
    // The records of the entity and architecture naming a formal copy
    // member are replaced by their substituted copies; the formal copies'
    // own records stay (they are the interface's declarations).
    const auto& hir = design.vhdl_hir;
    const auto in_formal_copy = [&](const ScopeId scope) {
        const auto region = design.vhdl_copy_region(scope);
        return region && region->formal;
    };
    // The formal generic declarations themselves stay (the interface).
    std::unordered_set<std::uint32_t> formals;
    for (const auto& generic : generics) {
        formals.insert(generic.formal.value());
    }
    const auto substitute = [&](const auto& positions, const auto& table, const auto& find) {
        for (const auto position : positions) {
            const auto& record = table[position];
            if (in_formal_copy(record.scope)) {
                continue;
            }
            if constexpr (std::same_as<std::decay_t<decltype(record)>, vhdl::Declaration>) {
                if (formals.contains(record.id.value())) {
                    continue;
                }
            }
            const auto view = find(record.id);
            if (!view || view->vhdl == nullptr || !mentions(*view->vhdl, map)) {
                continue;
            }
            auto replacement = *view->vhdl;
            remap(replacement, map);
            static_cast<void>(specialization.replace(std::move(replacement)));
        }
    };
    for (const auto unit : units) {
        const auto* const items = design.vhdl_unit_items(unit);
        if (items == nullptr) {
            continue;
        }
        substitute(items->declarations, hir.declarations(),
            [&](const DeclarationId id) { return specialization.find_declaration(id); });
        for (const auto position : items->types) {
            const auto& record = hir.types()[position];
            const auto* const owner = hir.find_declaration(record.declaration);
            if (owner != nullptr && in_formal_copy(owner->scope)) {
                continue;
            }
            const auto view = specialization.find_type(record.id);
            if (!view || view->vhdl == nullptr || !mentions(*view->vhdl, map)) {
                continue;
            }
            auto replacement = *view->vhdl;
            remap(replacement, map);
            static_cast<void>(specialization.replace(std::move(replacement)));
        }
        substitute(items->expressions, hir.expressions(),
            [&](const ExpressionId id) { return specialization.find_expression(id); });
        substitute(items->statements, hir.statements(),
            [&](const StatementId id) { return specialization.find_statement(id); });
        substitute(items->processes, hir.processes(),
            [&](const ProcessId id) { return specialization.find_process(id); });
        substitute(items->instances, hir.instances(),
            [&](const InstanceId id) { return specialization.find_instance(id); });
    }
}

const vhdl::Declaration* vhdl_instance_subprogram(
    const CompiledDesign& design, const vhdl::Declaration& instance)
{
    if ((instance.form != vhdl::DeclarationForm::generic_function_instance
            && instance.form != vhdl::DeclarationForm::generic_procedure_instance)
        || !instance.nested_scope) {
        return nullptr;
    }
    const auto root = *instance.nested_scope;
    const auto region = design.vhdl_copy_region(root);
    if (!region || region->root != root) {
        return nullptr;
    }
    for (const auto id : design.vhdl_copy_declarations(root)) {
        const auto* const member = design.vhdl_hir.find_declaration(id);
        if (member != nullptr && member->scope == root && member->callable) {
            return member;
        }
    }
    return nullptr;
}

} // namespace fsim::semantic
