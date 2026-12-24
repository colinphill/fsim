// SPDX-License-Identifier: Apache-2.0
#pragma once


#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/support/symbol.hpp"
#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <unordered_map>
#include <vector>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace fsim::app::application_detail::systemverilog_hir_detail {

namespace sv = semantic::sv;

// Copy effective type properties for a named typedef use while retaining the
// selected typedef identity in reference.target.
// The kind of the callee `name` of a source call or task call: a system
// task or function when it is a system_tf_identifier, which begins with `$`
// (IEEE 1800-2023 5.6.3). Read here once, where the HIR is built.
[[nodiscard]] inline sv::CallKind systemverilog_call_kind(
    const std::string_view name) noexcept
{
    return name.starts_with('$') ? sv::CallKind::system : sv::CallKind::user;
}

// The callee kind of `input`: `system` for an unmarked node whose name is a
// system_tf_identifier (a call, or a system function named without an
// argument list, 20.3), `user` otherwise.
[[nodiscard]] inline sv::CallKind systemverilog_call_kind(
    const frontend::Expression& input) noexcept
{
    // The generated assertion monitor calls are system functions of the
    // generated assertion processes.
    if (support::sva_monitor_call(input.marker)) {
        return sv::CallKind::system;
    }
    return input.marker == support::ExpressionMarker::none
        ? systemverilog_call_kind(input.text)
        : sv::CallKind::user;
}

// The system task or function a `system` node of `input` names (IEEE
// 1800-2023 20.1, 21.1); none for a user-defined one and any other node.
[[nodiscard]] inline support::SystemTf systemverilog_system_tf(
    const frontend::Expression& input) noexcept
{
    return input.marker == support::ExpressionMarker::none
            && systemverilog_call_kind(input) == sv::CallKind::system
        ? support::system_tf_named(input.text)
        : support::SystemTf::none;
}

// The result a system function call of `input` has as the parser typed it
// (frontend Expression::call_result_width and call_result_domain), on the
// HIR node `output`; nothing for any other node.
inline void set_systemverilog_call_result(
    sv::Expression& output, const frontend::Expression& input) noexcept
{
    if (output.system_tf == support::SystemTf::none) {
        return;
    }
    switch (input.call_result_domain) {
    case frontend::ValueDomain::Bit2:
    case frontend::ValueDomain::Boolean:
        output.call_result_values = sv::CallResultValues::two_state;
        break;
    case frontend::ValueDomain::Logic4:
    case frontend::ValueDomain::Integer:
        output.call_result_values = sv::CallResultValues::four_state;
        break;
    case frontend::ValueDomain::String:
        output.call_result_values = sv::CallResultValues::string;
        return;
    case frontend::ValueDomain::Logic9:
    case frontend::ValueDomain::Unknown:
        return;
    }
    output.call_result_width = static_cast<std::uint32_t>(input.call_result_width);
}

inline void inherit_named_systemverilog_type_shape(
    sv::TypeReference& reference, const sv::Hir& hir)
{
    if (!reference.target.target.valid())
        return;

    std::vector<semantic::TypeId> visited;
    auto target = reference.target.target;
    while (target.valid()
        && std::ranges::find(visited, target) == visited.end()) {
        visited.push_back(target);
        const auto* definition = hir.find_type(target);
        if (definition == nullptr)
            return;

        const auto& base = definition->base;
        const bool has_shape = base.value_form.has_value()
            || !base.class_identity.empty()
            || base.virtual_interface
            || !base.interface_type.empty()
            || !base.interface_modport.empty()
            || !base.systemverilog_net_type.empty()
            || !base.systemverilog_resolution_function.empty()
            || base.packed_range.has_value()
            || !base.packed_dimensions.empty()
            || base.signed_value
            || base.container_form.has_value()
            || !base.unpacked_dimensions.empty()
            || base.executable_width.has_value()
            || base.four_state;
        if (has_shape) {
            reference.value_form = base.value_form;
            if (!reference.value_form
                && definition->form != sv::TypeForm::unresolved) {
                reference.value_form = definition->form;
            }
            reference.class_identity = base.class_identity;
            reference.virtual_interface = base.virtual_interface;
            reference.interface_type = base.interface_type;
            reference.interface_modport = base.interface_modport;
            reference.systemverilog_net_type = base.systemverilog_net_type;
            reference.net_type_kind = base.net_type_kind;
            reference.systemverilog_resolution_function
                = base.systemverilog_resolution_function;
            reference.packed_range = base.packed_range;
            reference.packed_dimensions = base.packed_dimensions;
            reference.signed_value = base.signed_value;
            reference.container_form = base.container_form;
            reference.unpacked_dimensions = base.unpacked_dimensions;
            reference.executable_width = base.executable_width;
            reference.four_state = base.four_state;
            return;
        }
        if (!base.target.target.valid()) {
            if (definition->form != sv::TypeForm::unresolved)
                reference.value_form = definition->form;
            return;
        }
        target = base.target.target;
    }
}

// The HIR type form a frontend type spells.
[[nodiscard]] inline sv::TypeForm systemverilog_type_form(
    const frontend::Type& input) noexcept
{
    if (input.systemverilog_container) {
        switch (input.systemverilog_container->kind) {
        case frontend::SystemVerilogContainerKind::DynamicArray:
            return sv::TypeForm::dynamic_array;
        case frontend::SystemVerilogContainerKind::Queue:
            return sv::TypeForm::queue;
        case frontend::SystemVerilogContainerKind::AssociativeArray:
            return sv::TypeForm::associative_array;
        case frontend::SystemVerilogContainerKind::StaticArray:
            return sv::TypeForm::static_array;
        }
    }
    switch (input.packed_aggregate) {
    case frontend::PackedAggregateKind::Struct:
        return sv::TypeForm::packed_structure;
    case frontend::PackedAggregateKind::Union:
        return sv::TypeForm::packed_union;
    case frontend::PackedAggregateKind::TaggedUnion:
        return sv::TypeForm::tagged_union;
    case frontend::PackedAggregateKind::UnpackedStruct:
        return sv::TypeForm::unpacked_structure;
    case frontend::PackedAggregateKind::UnpackedUnion:
        return sv::TypeForm::unpacked_union;
    case frontend::PackedAggregateKind::None:
        break;
    }
    if (!input.enumeration_literals.empty()) {
        return sv::TypeForm::enumeration;
    }
    if (input.domain == frontend::ValueDomain::String) {
        return sv::TypeForm::string;
    }
    return sv::TypeForm::packed_integral;
}

/// The form of a scalar parameter declared in a task, function or block: a
/// constant of that scope (IEEE 1800-2023 6.20.1, 6.20.4), one declared with
/// `parameter` still redefinable by a defparam (23.10.1). Null for a
/// variable, and for an array parameter, which is a constant object.
[[nodiscard]] inline std::optional<semantic::sv::DeclarationForm>
local_scalar_parameter_form(const frontend::VariableDeclaration& input)
{
    if (!input.systemverilog_local_parameter || input.type.systemverilog_container
        || input.systemverilog_named_container || !input.initializer) {
        return std::nullopt;
    }
    return input.systemverilog_parameter
        ? semantic::sv::DeclarationForm::parameter
        : semantic::sv::DeclarationForm::local_parameter;
}

/// What an array parameter's object retains of its declaration (6.20.2).
inline void retain_array_parameter(
    semantic::sv::Declaration& output,
    const frontend::VariableDeclaration& input)
{
    output.array_parameter = input.systemverilog_parameter
        && !input.systemverilog_local_parameter;
    output.array_local_parameter = input.systemverilog_local_parameter;
}

// The fields of a parsed import its HIR import keeps besides its names, for
// every builder: the declaration's source order, and whether it is the
// compilation-unit package's import or one of the compilation-unit scope
// (IEEE 1800-2023 26.3).
inline void copy_import_fields(
    sv::Import& output, const frontend::SystemVerilogImport& input)
{
    output.source_order = input.systemverilog_source_order;
    output.compilation_unit_package = input.compilation_unit_package;
    output.compilation_unit_scope = input.compilation_unit_scope;
}

// Records the class member a class-operation call (sv_new_constructor,
// sv_method, ...) names, and the member's class when the expression has
// none.
inline void bind_systemverilog_class_operation(sv::Expression& output,
    const frontend::Expression& input)
{
    if (!support::sv_class_member_operation(input.marker)) {
        output.class_member_identity.clear();
        return;
    }
    output.class_member_identity = input.marker_argument;
    // The class the frontend bound the operation to (IEEE 1800-2023 8.5,
    // 8.7, 8.16), carried with the marker.
    if (output.class_identity.empty()) {
        output.class_identity = input.marker_owner;
    }
}

[[nodiscard]] inline std::optional<sv::DecimalLiteral>
systemverilog_decimal_literal(
    const std::optional<frontend::SystemVerilogDecimalLiteral>& literal)
{
    if (!literal) {
        return std::nullopt;
    }
    return sv::DecimalLiteral {
        literal->kind == frontend::SystemVerilogDecimalLiteralKind::Time
            ? sv::DecimalLiteralKind::time
            : sv::DecimalLiteralKind::real,
        literal->digits,
        literal->decimal_exponent,
        literal->time_unit,
    };
}

// The class and member symbols of `C::m` written with the unadorned name of
// class C (no parameter value assignment, IEEE 1800-2023 8.23, 8.25.1), as
// the parser recorded its components; none for any other name.
[[nodiscard]] inline std::optional<
    std::pair<support::SymbolId, support::SymbolId>>
systemverilog_unadorned_class_scoped_name(const frontend::Expression& input)
{
    const auto& components = input.name_components;
    if (input.systemverilog_class_selection != nullptr
        || components.size() != 2U || components[0].scoped
        || !components[1].scoped) {
        return std::nullopt;
    }
    // The parser's components, interned once (IEEE 1800-2023 5.6).
    return std::pair { support::systemverilog_symbol(components[0].name),
        support::systemverilog_symbol(components[1].name) };
}

// `C::T`, `C::N`: the unadorned name of parameterized class C and one of
// its parameters, written in C or in a class nested in it (its members and
// out-of-block declarations): the parameter itself, of the current
// specialization, as though named inside C (IEEE 1800-2023 8.23, 8.25.1).
// C is the nearest enclosing class body whose class's symbol is C's; the
// parameter is then looked up in that body's declarations
// (`named(scope, symbol)`) among its type and value parameters. None when
// no enclosing class C declares such a parameter. `class_symbol(scope)` is
// the symbol of the class whose body `scope` is (none for another scope).
template <typename ClassSymbol, typename Named>
[[nodiscard]] std::optional<semantic::DeclarationId>
systemverilog_enclosing_class_type_parameter(const support::SymbolId class_name,
    const support::SymbolId parameter_name, const semantic::ScopeId scope,
    const semantic::Model& model, const sv::Hir& hir,
    const ClassSymbol& class_symbol, Named&& named)
{
    if (!class_name.valid() || !parameter_name.valid()) {
        return std::nullopt;
    }
    for (auto visible = std::optional<semantic::ScopeId> { scope }; visible;
        visible = model.scopes()[visible->value()].parent) {
        if (class_symbol(*visible) != class_name) {
            continue;
        }
        for (const auto id : named(*visible, parameter_name)) {
            const auto* declaration = hir.find_declaration(id);
            if (declaration != nullptr
                && (declaration->form == sv::DeclarationForm::type_parameter
                    || declaration->form == sv::DeclarationForm::parameter
                    || declaration->form
                        == sv::DeclarationForm::local_parameter)) {
                return id;
            }
        }
        return std::nullopt;
    }
    return std::nullopt;
}

// The class parameter actuals of a type, projected with the builder's
// `source(span)`, `type(type, span)` and `expression(expression)`.
template <typename Source, typename Type, typename Expression>
[[nodiscard]] std::vector<sv::ActualAssociation>
systemverilog_class_parameter_actuals(const frontend::Type& input,
    const Source& source, const Type& type, const Expression& expression)
{
    std::vector<sv::ActualAssociation> result;
    for (const auto& input_actual :
        input.systemverilog_class_parameter_actuals) {
        sv::ActualAssociation actual;
        actual.formal = input_actual.name;
        actual.source = source(input_actual.span);
        if (input_actual.type_actual) {
            actual.kind = sv::ActualKind::type;
            actual.type = type(*input_actual.type_actual, input_actual.span);
        } else if (input_actual.value.kind
            == frontend::ExpressionKind::Invalid) {
            actual.kind = sv::ActualKind::default_value;
        } else {
            actual.expression = expression(input_actual.value);
        }
        result.push_back(std::move(actual));
    }
    return result;
}

[[nodiscard]] sv::UnitKind unit_kind(frontend::UnitKind kind) noexcept;
[[nodiscard]] sv::Direction direction(frontend::PortDirection value) noexcept;
[[nodiscard]] sv::EdgeKind edge_kind(frontend::EdgeKind value) noexcept;
[[nodiscard]] sv::ConcurrentAssertionKind concurrent_assertion_kind(
    frontend::SystemVerilogConcurrentAssertionKind kind) noexcept;
[[nodiscard]] sv::AssertionRegion assertion_region(
    frontend::SystemVerilogAssertionRegion region) noexcept;
[[nodiscard]] sv::Lifetime lifetime(
    bool automatic, bool explicit_lifetime) noexcept;
[[nodiscard]] frontend::FunctionDeclaration class_function(
    const frontend::SystemVerilogClassMethod& input);
[[nodiscard]] frontend::TaskDeclaration class_task(
    const frontend::SystemVerilogClassMethod& input);

/// An omitted call argument, positional `f(, 1)` or named `f(.s())`,
/// takes the formal's default (IEEE 1800-2017 13.5.3). The returned flags
/// mark the operands to drop; `names` is replaced by the names of the kept
/// operands, with positional actuals after an omitted one named by their
/// formals. Nothing changes when the callee's formals are unknown.
inline std::vector<bool> omit_systemverilog_call_arguments(
    const frontend::Expression& input,
    const std::optional<semantic::sv::Name>& referenced_name,
    const semantic::sv::Hir& hir,
    std::vector<std::string>& names)
{
    std::vector<bool> omitted(input.operands.size());
    if (input.kind != frontend::ExpressionKind::Call
        || systemverilog_call_kind(input) == sv::CallKind::system
        || !referenced_name
        || referenced_name->overloads.size() != 1U
        || std::ranges::none_of(input.operands,
            [](const frontend::Expression& operand) {
                return operand.kind == frontend::ExpressionKind::Invalid;
            })) {
        return omitted;
    }
    const auto* callable
        = hir.find_declaration(referenced_name->overloads.front());
    if (callable == nullptr || !callable->callable) {
        return omitted;
    }
    std::vector<std::string> formal_names;
    for (const auto formal : callable->callable->formals) {
        const auto* record = hir.find_declaration(formal);
        if (record == nullptr) {
            return omitted;
        }
        formal_names.push_back(record->name);
    }
    // More actuals than formals, even empty ones, stay an error (13.5).
    if (input.operands.size() > formal_names.size()) {
        return omitted;
    }
    std::vector<std::string> spelled(input.operands.size());
    for (std::size_t index = 0U;
        index < spelled.size() && index < input.call_argument_names.size();
        ++index) {
        spelled[index] = input.call_argument_names[index];
    }
    std::vector<std::string> kept;
    bool shifted = false;
    std::size_t position = 0U;
    for (std::size_t index = 0U; index < spelled.size(); ++index) {
        const bool empty = input.operands[index].kind
            == frontend::ExpressionKind::Invalid;
        if (spelled[index].empty()) {
            if (empty) {
                shifted = true;
            } else if (shifted && position < formal_names.size()) {
                spelled[index] = formal_names[position];
            }
            ++position;
        }
        omitted[index] = empty;
        if (!empty) {
            kept.push_back(spelled[index]);
        }
    }
    names = std::move(kept);
    return omitted;
}

// Declarations by scope and interned name (IEEE 1800-2023 3.13, 5.6), and
// by id, extended over the declarations appended since the last lookup, in
// HIR order. The builders only append declarations and never rescope or
// rename one. Indexing interns a declaration's name once (its symbol).
class SystemVerilogScopeSymbols final {
public:
    explicit SystemVerilogScopeSymbols(sv::Hir& hir) noexcept
        : hir_ { hir }
    {
    }

    [[nodiscard]] std::span<const semantic::DeclarationId> named(
        const semantic::ScopeId scope, const support::SymbolId symbol)
    {
        extend();
        const auto in_scope = scopes_.find(scope.value());
        if (in_scope == scopes_.end() || !symbol.valid()) {
            return { };
        }
        const auto found = in_scope->second.by_symbol.find(symbol.index());
        return found == in_scope->second.by_symbol.end()
            ? std::span<const semantic::DeclarationId> { }
            : std::span<const semantic::DeclarationId> { found->second };
    }

    [[nodiscard]] std::span<const semantic::DeclarationId> in_scope(
        const semantic::ScopeId scope)
    {
        extend();
        const auto found = scopes_.find(scope.value());
        return found == scopes_.end()
            ? std::span<const semantic::DeclarationId> { }
            : std::span<const semantic::DeclarationId> { found->second.all };
    }

    // The interned name of a design unit, once per unit.
    [[nodiscard]] support::SymbolId unit_symbol(const sv::Unit& unit) const
    {
        const auto [found, inserted] = unit_symbols_.try_emplace(unit.id.value());
        if (inserted) {
            found->second = support::systemverilog_symbol(unit.name);
        }
        return found->second;
    }

    [[nodiscard]] sv::Declaration* by_id(const semantic::DeclarationId id)
    {
        extend();
        const auto found = positions_.find(id.value());
        return found == positions_.end()
            ? nullptr
            : &hir_.mutable_declarations()[found->second];
    }

private:
    struct Scope {
        std::vector<semantic::DeclarationId> all;
        std::unordered_map<std::uint32_t, std::vector<semantic::DeclarationId>>
            by_symbol;
    };

    void extend()
    {
        const auto& declarations = hir_.declarations();
        if (declarations.size() < indexed_) {
            scopes_.clear();
            positions_.clear();
            indexed_ = 0U;
        }
        if (indexed_ == declarations.size()) {
            return;
        }
        auto& mutable_declarations = hir_.mutable_declarations();
        for (; indexed_ < mutable_declarations.size(); ++indexed_) {
            auto& declaration = mutable_declarations[indexed_];
            if (!declaration.symbol.valid() && !declaration.name.empty()) {
                declaration.symbol = support::systemverilog_symbol(declaration.name);
            }
            auto& scope = scopes_[declaration.scope.value()];
            scope.all.push_back(declaration.id);
            scope.by_symbol[declaration.symbol.index()].push_back(declaration.id);
            positions_.try_emplace(declaration.id.value(), indexed_);
        }
    }

    sv::Hir& hir_;
    std::unordered_map<std::uint32_t, Scope> scopes_;
    std::unordered_map<std::uint32_t, std::size_t> positions_;
    std::size_t indexed_ { };
    mutable std::unordered_map<std::uint32_t, support::SymbolId> unit_symbols_;
};

// A written type name `T`, `p::T`, or `lib::p::T` as linked HIR spells a
// package of another library (IEEE 1800-2023 26.3), split once at its last
// `::` and interned (5.6: exact text). `whole` is the full text.
struct SystemVerilogTypeName {
    support::SymbolId whole;
    support::SymbolId qualifier;
    support::SymbolId simple;
    // Whether the qualifier is one identifier, as a package's name is; the
    // qualifier of `p::C::t` is not the package `\p::C ` (5.6.1, 26.3).
    bool names_package { };
};

// The written type name `written` (`t`, `p::t`, `C::D::t`) interned: whole,
// the qualifier before the last `::` and the last identifier, from its
// identifiers (gate BE R5).
[[nodiscard]] inline SystemVerilogTypeName systemverilog_type_name(
    const support::ScopedName& written)
{
    SystemVerilogTypeName result;
    if (written.empty()) {
        return result;
    }
    result.whole = support::systemverilog_symbol(support::spelled(written));
    if (!written.scoped()) {
        result.simple = result.whole;
        return result;
    }
    result.qualifier
        = support::systemverilog_symbol(support::spelled(written.qualifier()));
    result.simple = support::systemverilog_symbol(written.last());
    result.names_package = written.size() == 2U;
    return result;
}

// The written name of a type reference: target_components when it was
// written with `::`, else its spelling as one identifier.
[[nodiscard]] inline support::ScopedName systemverilog_type_reference_name(
    const sv::TypeReference& type)
{
    if (!type.target_components.empty()) {
        return support::ScopedName { type.target_components };
    }
    return type.target.spelling.empty()
        ? support::ScopedName { }
        : support::scoped_name(type.target.spelling);
}

// Model types by scope and interned name, and by source and name; Model
// values and instances by scope, source and name; HIR packages by library
// and name. Extended over the records appended since the last lookup (the
// builders only append). Each name is interned once, when indexed.
class SystemVerilogModelSymbols final {
public:
    SystemVerilogModelSymbols(
        const semantic::Model& model, const sv::Hir& hir) noexcept
        : model_ { model }
        , hir_ { hir }
    {
    }

    // The types named `name` declared in `scope`, in model order.
    [[nodiscard]] std::span<const semantic::TypeId> named(
        const semantic::ScopeId scope, const support::SymbolId name)
    {
        extend_types();
        const auto found = by_scope_.find(key(scope.value(), name));
        return found == by_scope_.end()
            ? std::span<const semantic::TypeId> { }
            : std::span<const semantic::TypeId> { found->second };
    }

    // The types named `name` declared at `source`, in model order.
    [[nodiscard]] std::span<const semantic::TypeId> from_source(
        const semantic::SourceSpanId source, const support::SymbolId name)
    {
        extend_types();
        const auto found = by_source_.find(key(source.value(), name));
        return found == by_source_.end()
            ? std::span<const semantic::TypeId> { }
            : std::span<const semantic::TypeId> { found->second };
    }

    // The first package, in HIR order, that the identifier `reference`
    // names from a unit of `library`: a package of that library with that
    // name. An identifier is never split into a library and a package
    // (gate BE R5: an escaped `\lib::p ` names no package of lib).
    [[nodiscard]] const sv::Unit* package(
        const support::SymbolId library, const support::SymbolId reference)
    {
        extend_units();
        const auto local = local_packages_.find(key(library.index(), reference));
        return local == local_packages_.end() ? nullptr
                                              : &hir_.units()[local->second];
    }

    // The Model value or instance named `name` that the semantic pass
    // recorded in `scope` for the declaration at `source`.
    [[nodiscard]] semantic::ValueId value(const semantic::ScopeId scope,
        const semantic::SourceSpanId source, const support::SymbolId name)
    {
        const auto& values = model_.values();
        for (; values_indexed_ < values.size(); ++values_indexed_) {
            const auto& value = values[values_indexed_];
            values_.try_emplace(record_key(value.scope, value.source,
                                    support::systemverilog_symbol(value.name)),
                value.id);
        }
        const auto found = values_.find(record_key(scope, source, name));
        return found == values_.end() ? semantic::ValueId { } : found->second;
    }

    [[nodiscard]] semantic::InstanceId instance(const semantic::ScopeId scope,
        const semantic::SourceSpanId source, const support::SymbolId name)
    {
        const auto& instances = model_.instances();
        for (; instances_indexed_ < instances.size(); ++instances_indexed_) {
            const auto& instance = instances[instances_indexed_];
            instances_.try_emplace(record_key(instance.scope, instance.source,
                                       support::systemverilog_symbol(instance.name)),
                instance.id);
        }
        const auto found = instances_.find(record_key(scope, source, name));
        return found == instances_.end() ? semantic::InstanceId { } : found->second;
    }

    // BD2 E1 R2 (W5): HIR unit and class lookups, extended over the records
    // the builders appended since the last call (positions in table order;
    // the keyed fields -- unit id, library, name, scope, kind; class scope and
    // canonical identity -- are set before a record is appended and never
    // rewritten while building). npos = none.
    static constexpr std::size_t npos = ~std::size_t { };

    // The first HIR unit with this id.
    [[nodiscard]] std::size_t hir_unit_position(const semantic::UnitId id)
    {
        extend_hir_units();
        const auto found = hir_units_.by_id.find(id.value());
        return found == hir_units_.by_id.end() ? npos : found->second;
    }

    // Every HIR unit named exactly `name`, in table order.
    [[nodiscard]] std::span<const std::size_t> hir_units_named(
        const std::string_view name)
    {
        extend_hir_units();
        const auto found = hir_units_.by_name.find(std::string { name });
        return found == hir_units_.by_name.end()
            ? std::span<const std::size_t> { }
            : std::span<const std::size_t> { found->second };
    }

    // Every HIR package unit whose name interns to `name`, in table order.
    [[nodiscard]] std::span<const std::size_t> hir_packages_named(
        const support::SymbolId name)
    {
        extend_hir_units();
        const auto found = hir_units_.packages_by_symbol.find(name.index());
        return found == hir_units_.packages_by_symbol.end()
            ? std::span<const std::size_t> { }
            : std::span<const std::size_t> { found->second };
    }

    // Every HIR unit whose scope is `scope`, in table order.
    [[nodiscard]] std::span<const std::size_t> hir_units_of_scope(
        const semantic::ScopeId scope)
    {
        extend_hir_units();
        const auto found = hir_units_.by_scope.find(scope.value());
        return found == hir_units_.by_scope.end()
            ? std::span<const std::size_t> { }
            : std::span<const std::size_t> { found->second };
    }

    // The first HIR unit `name` of `library` (an empty library is "work").
    [[nodiscard]] std::size_t hir_unit_by_library_name(
        const std::string_view library, const std::string_view name)
    {
        extend_hir_units();
        const auto found = hir_units_.by_qualified.find(
            std::string { library } + '\0' + std::string { name });
        return found == hir_units_.by_qualified.end() ? npos : found->second;
    }

    // The first HIR unit whose `library.name` (coverage owner identity)
    // equals `dotted`.
    [[nodiscard]] std::size_t hir_unit_by_dotted_name(
        const std::string_view dotted)
    {
        extend_hir_units();
        const auto found = hir_units_.by_dotted.find(std::string { dotted });
        return found == hir_units_.by_dotted.end() ? npos : found->second;
    }

    // The first compilation-unit HIR unit of this library (an empty library
    // is "work") and name.
    [[nodiscard]] std::size_t hir_compilation_unit_position(
        const std::string_view library, const std::string_view name)
    {
        extend_hir_units();
        const auto found = hir_units_.compilation_units.find(
            std::string { library } + '\0' + std::string { name });
        return found == hir_units_.compilation_units.end() ? npos : found->second;
    }

    // The first HIR class declared in `scope`.
    [[nodiscard]] std::size_t hir_class_by_scope(const semantic::ScopeId scope)
    {
        extend_hir_classes();
        const auto found = hir_classes_.by_scope.find(scope.value());
        return found == hir_classes_.by_scope.end() ? npos : found->second;
    }

    // Every HIR class declared in `scope`, in table order.
    [[nodiscard]] std::span<const std::size_t> hir_classes_of_scope(
        const semantic::ScopeId scope)
    {
        extend_hir_classes();
        const auto found = hir_classes_.by_scope_all.find(scope.value());
        return found == hir_classes_.by_scope_all.end()
            ? std::span<const std::size_t> { }
            : std::span<const std::size_t> { found->second };
    }

    // Every HIR class whose interned name is `symbol`, in table order.
    [[nodiscard]] std::span<const std::size_t> hir_classes_with_symbol(
        const support::SymbolId symbol)
    {
        extend_hir_classes();
        const auto found = hir_classes_.by_symbol.find(symbol.index());
        return found == hir_classes_.by_symbol.end()
            ? std::span<const std::size_t> { }
            : std::span<const std::size_t> { found->second };
    }

    // The first HIR class with this canonical identity.
    [[nodiscard]] std::size_t hir_class_by_identity(
        const std::string_view identity)
    {
        extend_hir_classes();
        const auto found = hir_classes_.by_identity.find(std::string { identity });
        return found == hir_classes_.by_identity.end() ? npos : found->second;
    }

    // The interned library name of a Model unit, once per unit.
    [[nodiscard]] support::SymbolId library(const semantic::Unit& unit)
    {
        const auto [found, inserted] = model_libraries_.try_emplace(unit.id.value());
        if (inserted) {
            found->second = support::systemverilog_symbol(unit.library);
        }
        return found->second;
    }

private:
    [[nodiscard]] static std::uint64_t key(
        const std::uint32_t owner, const support::SymbolId name) noexcept
    {
        return (static_cast<std::uint64_t>(owner) << 32U) | name.index();
    }

    struct RecordKey {
        std::uint32_t scope;
        std::uint32_t source;
        std::uint32_t name;
        bool operator==(const RecordKey&) const = default;
    };
    struct RecordKeyHash {
        std::size_t operator()(const RecordKey& key) const noexcept
        {
            return std::hash<std::uint64_t> { }(
                       (static_cast<std::uint64_t>(key.scope) << 32U) | key.source)
                ^ (std::hash<std::uint32_t> { }(key.name) * 0x9e3779b97f4a7c15ULL);
        }
    };
    [[nodiscard]] static RecordKey record_key(const semantic::ScopeId scope,
        const semantic::SourceSpanId source, const support::SymbolId name) noexcept
    {
        return { scope.value(), source.value(), name.index() };
    }

    void extend_types()
    {
        const auto& types = model_.types();
        if (types.size() < types_indexed_) {
            by_scope_.clear();
            by_source_.clear();
            types_indexed_ = 0U;
        }
        for (; types_indexed_ < types.size(); ++types_indexed_) {
            const auto& type = types[types_indexed_];
            if (type.name.empty()) {
                continue;
            }
            const auto name = support::systemverilog_symbol(type.name);
            by_scope_[key(type.scope.value(), name)].push_back(type.id);
            by_source_[key(type.source.value(), name)].push_back(type.id);
        }
    }

    // The maps over the HIR units / classes; `add` is the one builder, so a
    // fresh build of the records indexed so far (verify mode) is the same code.
    struct HirUnitIndex {
        std::unordered_map<std::uint32_t, std::size_t> by_id;
        std::unordered_map<std::string, std::vector<std::size_t>> by_name;
        std::unordered_map<std::uint32_t, std::vector<std::size_t>>
            packages_by_symbol;
        std::unordered_map<std::uint32_t, std::vector<std::size_t>> by_scope;
        std::unordered_map<std::string, std::size_t> by_qualified;
        std::unordered_map<std::string, std::size_t> by_dotted;
        std::unordered_map<std::string, std::size_t> compilation_units;

        void add(const sv::Unit& unit, const std::size_t position)
        {
            const std::string library = unit.library.empty()
                ? std::string { "work" }
                : unit.library;
            by_id.try_emplace(unit.id.value(), position);
            by_name[unit.name].push_back(position);
            if (unit.kind == sv::UnitKind::package) {
                packages_by_symbol[support::systemverilog_symbol(unit.name)
                                       .index()]
                    .push_back(position);
            }
            by_scope[unit.scope.value()].push_back(position);
            by_qualified.try_emplace(library + '\0' + unit.name, position);
            by_dotted.try_emplace(library + "." + unit.name, position);
            if (unit.kind == sv::UnitKind::compilation_unit) {
                compilation_units.try_emplace(
                    library + '\0' + unit.name, position);
            }
        }
        bool operator==(const HirUnitIndex&) const = default;
    };
    struct HirClassIndex {
        std::unordered_map<std::uint32_t, std::size_t> by_scope;
        std::unordered_map<std::string, std::size_t> by_identity;
        std::unordered_map<std::uint32_t, std::vector<std::size_t>> by_scope_all;
        std::unordered_map<std::uint32_t, std::vector<std::size_t>> by_symbol;

        void add(const sv::ClassDeclaration& declaration,
            const std::size_t position)
        {
            by_scope.try_emplace(declaration.scope.value(), position);
            by_identity.try_emplace(declaration.canonical_identity, position);
            by_scope_all[declaration.scope.value()].push_back(position);
            by_symbol[declaration.symbol.index()].push_back(position);
        }
        bool operator==(const HirClassIndex&) const = default;
    };

    void extend_hir_units()
    {
        const auto& units = hir_.units();
        if (units.size() < hir_units_indexed_) {
            hir_units_ = { };
            hir_units_indexed_ = 0U;
        }
        const auto first = hir_units_indexed_;
        for (; hir_units_indexed_ < units.size(); ++hir_units_indexed_) {
            hir_units_.add(units[hir_units_indexed_], hir_units_indexed_);
        }
        if (hir_units_indexed_ != first) {
            // Verify mode: the extended maps equal a fresh build of the units.
            semantic::verify_index(
                "SystemVerilogModelSymbols: HIR unit maps", "sv-model-symbols",
                hir_units_,
                [&] {
                    HirUnitIndex fresh;
                    for (std::size_t position = 0; position < units.size();
                        ++position) {
                        fresh.add(units[position], position);
                    }
                    return fresh;
                },
                [](HirUnitIndex& index) { index.by_id.clear(); });
        }
    }

    void extend_hir_classes()
    {
        const auto& classes = hir_.classes();
        if (classes.size() < hir_classes_indexed_) {
            hir_classes_ = { };
            hir_classes_indexed_ = 0U;
        }
        const auto first = hir_classes_indexed_;
        for (; hir_classes_indexed_ < classes.size(); ++hir_classes_indexed_) {
            hir_classes_.add(classes[hir_classes_indexed_], hir_classes_indexed_);
        }
        if (hir_classes_indexed_ != first) {
            semantic::verify_index(
                "SystemVerilogModelSymbols: HIR class maps", "sv-model-symbols",
                hir_classes_,
                [&] {
                    HirClassIndex fresh;
                    for (std::size_t position = 0; position < classes.size();
                        ++position) {
                        fresh.add(classes[position], position);
                    }
                    return fresh;
                },
                [](HirClassIndex& index) { index.by_scope.clear(); });
        }
    }

    void extend_units()
    {
        const auto& units = hir_.units();
        if (units.size() < units_indexed_) {
            local_packages_.clear();
            units_indexed_ = 0U;
        }
        for (; units_indexed_ < units.size(); ++units_indexed_) {
            const auto& unit = units[units_indexed_];
            if (unit.kind != sv::UnitKind::package) {
                continue;
            }
            local_packages_.try_emplace(
                key(support::systemverilog_symbol(unit.library).index(),
                    support::systemverilog_symbol(unit.name)),
                units_indexed_);
        }
    }

    const semantic::Model& model_;
    const sv::Hir& hir_;
    std::unordered_map<std::uint64_t, std::vector<semantic::TypeId>> by_scope_;
    std::unordered_map<std::uint64_t, std::vector<semantic::TypeId>> by_source_;
    std::size_t types_indexed_ { };
    std::unordered_map<std::uint64_t, std::size_t> local_packages_;
    std::size_t units_indexed_ { };
    std::unordered_map<std::uint32_t, support::SymbolId> model_libraries_;
    std::unordered_map<RecordKey, semantic::ValueId, RecordKeyHash> values_;
    std::size_t values_indexed_ { };
    std::unordered_map<RecordKey, semantic::InstanceId, RecordKeyHash> instances_;
    std::size_t instances_indexed_ { };
    std::size_t hir_units_indexed_ { };
    HirUnitIndex hir_units_;
    std::size_t hir_classes_indexed_ { };
    HirClassIndex hir_classes_;
};

// A named type visible from `scope` (IEEE 1800-2023 6.18, 26.3): declared
// in the scope or an enclosing one; `p::T` from package p (also through
// its exports, 26.6); otherwise imported into the owning unit before
// `source_order` (explicit imports hide wildcard ones). None when no or
// more than one type is found.
[[nodiscard]] semantic::TypeId find_systemverilog_hir_type(
    const semantic::Model& model,
    const sv::Hir& hir,
    SystemVerilogModelSymbols& symbols,
    semantic::ScopeId scope,
    const SystemVerilogTypeName& name,
    std::uint64_t source_order = 0U) noexcept;

// `C::t` written with the unadorned name of a class C enclosing `scope`
// (no actuals): t of the current specialization, as though written inside C
// (IEEE 1800-2023 8.23, 8.25.1), a type parameter's type being its formal's
// declared type; none otherwise. `class_bodies` (the symbol of the class
// each body scope belongs to) serves while the class records are still
// being built; without it the HIR classes are searched.
[[nodiscard]] semantic::TypeId find_enclosing_systemverilog_class_type(
    const semantic::Model& model,
    const sv::Hir& hir,
    SystemVerilogModelSymbols& symbols,
    semantic::ScopeId scope,
    const support::ScopedName& written,
    const std::unordered_map<std::uint32_t, support::SymbolId>* class_bodies
    = nullptr) noexcept;

// The type `package::simple` of the package `package` names from `scope`'s
// unit (26.3), as find_systemverilog_hir_type finds a qualified name.
[[nodiscard]] semantic::TypeId find_systemverilog_package_type(
    const semantic::Model& model,
    const sv::Hir& hir,
    SystemVerilogModelSymbols& symbols,
    semantic::ScopeId scope,
    support::SymbolId package,
    support::SymbolId simple) noexcept;

// A Name of `spelling` with its interned symbol (IEEE 1800-2023 5.6).
[[nodiscard]] inline sv::Name systemverilog_name(
    std::string spelling, const semantic::SourceSpanId source)
{
    sv::Name result;
    result.symbol = support::systemverilog_symbol(spelling);
    result.spelling = std::move(spelling);
    result.source = source;
    return result;
}

// The identifiers of a name written with `::` (`p::q::x`, `pkg::obj` of
// `pkg::obj.m`; IEEE 1800-2023 8.23, 26.3) as the parser read them, up to
// the last one written after `::`: sv::Name::components (gate BE R5). Empty
// for a name written without `::`.
[[nodiscard]] inline std::vector<sv::ScopeComponent>
systemverilog_scope_components(const frontend::Expression& input)
{
    const auto& components = input.name_components;
    std::size_t end { };
    for (std::size_t position { }; position < components.size(); ++position) {
        if (components[position].scoped) {
            end = position + 1U;
        }
    }
    std::vector<sv::ScopeComponent> result;
    result.reserve(end);
    for (std::size_t position { }; position < end; ++position) {
        result.push_back({ components[position].name,
            support::systemverilog_symbol(components[position].name) });
    }
    return result;
}

// Whether members are selected after the `::`-written part of a name
// (`pkg::obj.m`): sv::Name::selects_member (gate BE R5).
template <typename Components>
[[nodiscard]] bool systemverilog_scope_selects_member(const Components& components)
{
    std::size_t end { };
    for (std::size_t position { }; position < components.size(); ++position) {
        if (components[position].scoped) {
            end = position + 1U;
        }
    }
    return end != 0U && end < components.size();
}

// The identifiers of a typed pattern's type or a named cast's target
// written with `::` (`p::t'{...}`, `p::t'(x)`; the parser's
// name_components): sv::Expression::nominal_components (gate BE R5).
[[nodiscard]] inline std::vector<std::string> systemverilog_nominal_components(
    const frontend::Expression& input)
{
    const bool typed_pattern = input.kind == frontend::ExpressionKind::Aggregate
        && !input.nominal_type.empty();
    const bool named_cast = input.marker == support::ExpressionMarker::sv_cast
        && input.systemverilog_cast_target == support::SystemVerilogCastTarget::named;
    std::vector<std::string> result;
    if ((typed_pattern || named_cast) && input.name_components.size() > 1U) {
        result.reserve(input.name_components.size());
        for (const auto& component : input.name_components) {
            result.push_back(component.name);
        }
    }
    return result;
}

// The same for a task call's name (`p::C::t;`).
[[nodiscard]] inline std::vector<sv::ScopeComponent>
systemverilog_task_scope_components(const frontend::Statement& input)
{
    const auto& components = input.task_name_components;
    std::size_t end { };
    for (std::size_t position { }; position < components.size(); ++position) {
        if (components[position].scoped) {
            end = position + 1U;
        }
    }
    std::vector<sv::ScopeComponent> result;
    result.reserve(end);
    for (std::size_t position { }; position < end; ++position) {
        result.push_back({ components[position].name,
            support::systemverilog_symbol(components[position].name) });
    }
    return result;
}

// The components of a dotted name as the parser read them (IEEE 1800-2023
// 23.6, gate BE H3); bind_hierarchical_names decides whether it is a
// hierarchical name. None unless the name has two or more components and
// none follows `::`.
[[nodiscard]] inline std::optional<sv::HierarchicalName>
systemverilog_dotted_name(
    const frontend::Expression& input, const semantic::SourceSpanId source)
{
    // An index's components are the members selected after it (the
    // parser's combined `index.m` form): the later components of the name
    // its operand begins.
    // A method call's one component is the method named on its receiver
    // (`u.f()`).
    const auto& components = input.name_components;
    const bool method_call = input.kind == frontend::ExpressionKind::Call
        && input.text.starts_with('.') && !input.operands.empty();
    if (input.kind == frontend::ExpressionKind::Index ? components.empty()
            : method_call ? components.size() != 1U
                          : input.kind != frontend::ExpressionKind::Identifier
                || components.size() < 2U) {
        return std::nullopt;
    }
    sv::HierarchicalName result;
    for (const auto& component : components) {
        if (component.scoped) {
            return std::nullopt;
        }
        result.components.push_back(
            { systemverilog_name(component.name, source), { } });
    }
    return result;
}

// The members a name selects of an item a scoped name denotes (`pkg::obj.m`,
// `C::s.m`; IEEE 1800-2023 7.2, 8.23, 26.3): a component written after `.`
// follows one written after `::`. The components from the item on (the item
// first); the item is the name's own selection (Expression::referenced_name),
// so `declaration` is none. Not a hierarchical name (23.7): elaboration
// reads Expression::member_select and item_member, never the text (gate BE
// H6).
[[nodiscard]] inline std::optional<sv::HierarchicalName>
systemverilog_scoped_item_member(
    const frontend::Expression& input, const semantic::SourceSpanId source)
{
    if (input.kind != frontend::ExpressionKind::Identifier) {
        return std::nullopt;
    }
    const auto& components = input.name_components;
    std::optional<std::size_t> item;
    bool selects { };
    for (std::size_t position { }; position < components.size(); ++position) {
        if (components[position].scoped) {
            item = position;
            selects = false;
        } else if (item) {
            selects = true;
        }
    }
    if (!item || !selects) {
        return std::nullopt;
    }
    sv::HierarchicalName result;
    for (auto position = *item; position < components.size(); ++position) {
        result.components.push_back(
            { systemverilog_name(components[position].name, source), { } });
    }
    return result;
}

// A method call on a receiver: the frontend writes `obj.m()` and a method of
// the calling object as a call whose text is `.m` with the receiver as its
// first operand (class_expression_resolution_calls). The method's name, so
// elaboration never reads that text (Expression::member_call, gate BE H6).
[[nodiscard]] inline std::optional<sv::Name> systemverilog_member_call(
    const frontend::Expression& input, const semantic::SourceSpanId source)
{
    if (input.kind != frontend::ExpressionKind::Call
        || input.text.size() < 2U || input.text.front() != '.') {
        return std::nullopt;
    }
    return systemverilog_name(input.text.substr(1U), source);
}

// The scoped name of the item systemverilog_scoped_item_member selects from
// (`pkg::obj` of `pkg::obj.m`), spelled from the parser's components, so the
// builder selects it as it selects any scoped name (26.3, gate BE H6).
[[nodiscard]] inline std::optional<std::string>
systemverilog_scoped_item_spelling(const frontend::Expression& input)
{
    if (input.kind != frontend::ExpressionKind::Identifier) {
        return std::nullopt;
    }
    const auto& components = input.name_components;
    std::optional<std::size_t> item;
    bool selects { };
    for (std::size_t position { }; position < components.size(); ++position) {
        if (components[position].scoped) {
            item = position;
            selects = false;
        } else if (item) {
            selects = true;
        }
    }
    if (!item || !selects) {
        return std::nullopt;
    }
    std::string spelling;
    for (std::size_t position { }; position <= *item; ++position) {
        if (position == 0U) {
            spelling += components[position].name;
        } else {
            support::append_selected(spelling, components[position].name,
                components[position].scoped);
        }
    }
    return spelling;
}

// The symbol a scope lookup of `name` compares (IEEE 1800-2023 5.6, 5.6.1,
// 23.6): only a name written as one identifier is looked up by symbol. An
// escaped identifier `\bot.r ` is the identifier "bot.r", which the
// hierarchical reference bot.r (a dotted path into instance bot) must not
// match; a dotted path is resolved by its parts, never as one identifier.
[[nodiscard]] inline support::SymbolId systemverilog_lookup_symbol(
    const sv::Name& name) noexcept
{
    // A name written with `::` is qualified: no scope declares its joined
    // spelling (an escaped `\p::x ` is another identifier; gate BE R5).
    if (!name.components.empty()) {
        return { };
    }
    const std::string_view spelling { name.spelling };
    if (spelling.starts_with('\\')) {
        const auto end = spelling.find_first_of(" \t\n\r\f\v");
        if (end != std::string_view::npos
            && spelling.find_first_not_of(" \t\n\r\f\v", end)
                != std::string_view::npos) {
            return { };
        }
        return name.symbol;
    }
    return spelling.find('.') == std::string_view::npos ? name.symbol
                                                         : support::SymbolId { };
}

/// What a builder of the SystemVerilog HIR gives the projection of a type:
/// its records, its lookup of a type name and its projection of expressions.
struct SystemVerilogTypeProjectionContext {
    semantic::Model& model;
    sv::Hir& hir;
    SystemVerilogModelSymbols& symbols;
    /// The class whose body each scope is, while the classes are built.
    const std::unordered_map<std::uint32_t, support::SymbolId>* class_bodies;
    std::function<semantic::TypeId(
        semantic::ScopeId, const support::ScopedName&, std::uint64_t order)>
        find_type;
    std::function<semantic::SourceSpanId(const frontend::SourceSpan&)> source;
    std::function<semantic::OriginId(
        semantic::SourceSpanId, semantic::OriginId, std::string_view)>
        origin;
    std::function<std::optional<semantic::ExpressionId>(
        const frontend::Expression&, semantic::ScopeId, semantic::OriginId)>
        expression;
    /// The type `type(this)` denotes in a class (IEEE 1800-2023 6.23, 8.11);
    /// may be empty.
    std::function<std::optional<sv::TypeReference>(
        const frontend::Expression&, semantic::ScopeId, semantic::OriginId)>
        enclosing_class_type;
};

struct SystemVerilogTypeProjectionOptions {
    /// What a reference that names a declared type keeps besides the name.
    enum class ResolvedName : std::uint8_t {
        with_shape, ///< The shape the frontend knew.
        of_object, ///< Its value states only.
        of_typedef, ///< Nothing: a typedef's own base.
    };
    ResolvedName name { ResolvedName::with_shape };
    /// An anonymous enumeration refers to its hidden typedef.
    bool hidden_enumeration { true };
};

/// The one projection of a parsed data type into the HIR (IEEE 1800-2023
/// 6.18, 7.4, 8.25), for declarations, statements and expressions.
class SystemVerilogTypeProjection final {
public:
    explicit SystemVerilogTypeProjection(
        SystemVerilogTypeProjectionContext context);

    [[nodiscard]] sv::TypeReference type_reference(const frontend::Type& input,
        const frontend::SourceSpan& fallback, semantic::ScopeId scope,
        semantic::OriginId parent, SystemVerilogTypeProjectionOptions options);
    [[nodiscard]] sv::PackedRange packed_range(
        const frontend::PackedRangeExpression& range, semantic::ScopeId scope,
        semantic::OriginId parent);
    void add_packed_members(const frontend::Type& input,
        sv::TypeDefinition& output, semantic::ScopeId scope,
        semantic::OriginId parent, SystemVerilogTypeProjectionOptions options);

private:
    using ResolvedName = SystemVerilogTypeProjectionOptions::ResolvedName;

    void apply_named_type_dimensions(sv::TypeReference& output,
        const frontend::Type& input, const frontend::SourceSpan& fallback,
        semantic::ScopeId scope, semantic::OriginId parent);

    SystemVerilogTypeProjectionContext context_;
    std::unordered_map<std::string, semantic::TypeId> anonymous_types_;
};

class SystemVerilogHirBuilder final {
public:
    SystemVerilogHirBuilder(semantic::Model& model, sv::Hir& hir);

    void add_design(const frontend::ParsedDesign& parsed);
    [[nodiscard]] std::vector<semantic::DeclarationId>
    add_statement_type_aliases(
        std::span<const frontend::TypeAliasDeclaration> aliases,
        std::span<const std::pair<semantic::ScopeId, sv::Import>> imports,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    // A type a base class of the class whose body is `scope` declares (a
    // type parameter or typedef), which the class inherits (8.13, 8.25).
    [[nodiscard]] semantic::TypeId find_inherited_class_type(
        semantic::ScopeId scope, support::SymbolId name) const;
    // The parameter or local parameter of a base class of the class whose
    // body is `scope` that `name` denotes there (8.13, 8.15), unless a
    // member of another kind of that name hides it.
    [[nodiscard]] std::optional<semantic::DeclarationId>
    find_inherited_class_constant(
        semantic::ScopeId scope, support::SymbolId name) const;

private:
    // How the type being projected is used (a typedef base, a parameter).
    SystemVerilogTypeProjectionOptions type_options_;
    struct Pending {
        std::string_view physical_source;
        std::size_t offset { };
        std::size_t category { };
        std::size_t index { };
        std::function<semantic::DeclarationId()> build;
    };

    [[nodiscard]] semantic::SourceSpanId source(
        const frontend::SourceSpan& span);
    [[nodiscard]] semantic::OriginId origin(
        semantic::SourceSpanId span,
        semantic::OriginId parent,
        std::string_view detail);
    [[nodiscard]] semantic::UnitId scope_unit(
        semantic::ScopeId scope) const;
    [[nodiscard]] semantic::ScopeId nested_scope(
        semantic::ScopeId parent_scope,
        std::string_view name,
        semantic::SourceSpanId span,
        semantic::OriginId scope_origin,
        semantic::ScopeRole role = semantic::ScopeRole::named);
    // `components`: the identifiers of a name written with `::` (gate BE
    // R5), which no scope declares by its joined spelling.
    [[nodiscard]] sv::Name name(
        std::string_view spelling,
        const frontend::SourceSpan& span,
        semantic::ScopeId scope,
        std::uint64_t source_order = 0U,
        std::vector<sv::ScopeComponent> components = { });
    [[nodiscard]] std::optional<semantic::ExpressionId> expression(
        const frontend::Expression& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] semantic::ScopeId relation_name_scope(
        const frontend::Expression& input, semantic::ScopeId scope) const;
    [[nodiscard]] static sv::ExpressionKind expression_kind(
        const frontend::Expression& expression) noexcept;
    [[nodiscard]] semantic::TypeId find_type(
        semantic::ScopeId scope,
        const support::ScopedName& type_name,
        std::optional<semantic::SourceSpanId> exact_source = std::nullopt,
        std::uint64_t source_order = 0U)
        const noexcept;
    [[nodiscard]] semantic::ValueId find_value(
        semantic::ScopeId scope,
        std::string_view value_name,
        semantic::SourceSpanId exact_source) const noexcept;
    [[nodiscard]] sv::PackedRange packed_range(
        const frontend::PackedRange& range,
        semantic::SourceSpanId span) const;
    [[nodiscard]] static sv::ClassVisibility class_visibility(
        frontend::SystemVerilogClassVisibility visibility) noexcept;
    [[nodiscard]] static sv::ConstraintExpressionKind constraint_kind(
        const frontend::Expression& input) noexcept;
    [[nodiscard]] sv::ConstraintExpression constraint_expression(
        const frontend::Expression& input);
    // A cast `T'(x)` of a constraint to a typedef of a packed integral type
    // takes its width and signedness (IEEE 1800-2023 6.24.1). The names are
    // bound by the semantic class specializations (bind_constraints).
    void resolve_constraint_casts(
        sv::ConstraintExpression& expression,
        const frontend::SystemVerilogClassDeclaration& declaration);
    [[nodiscard]] semantic::ScopeId ensure_compilation_unit(
        const frontend::SourceSpan& span,
        std::string_view source_library,
        std::string_view compilation_unit_identity,
        frontend::StandardRevision standard_revision,
        std::string_view compatibility_profile,
        const support::ScopedName& canonical_parent);
    [[nodiscard]] semantic::ScopeId class_parent_scope(
        const frontend::SystemVerilogClassDeclaration& input);
    // The identifiers of the class's canonical identity (gate BE R5).
    [[nodiscard]] support::ScopedName class_identity_path(
        const frontend::SystemVerilogClassDeclaration& input,
        semantic::ScopeId parent_scope) const;
    [[nodiscard]] sv::ClassRelation class_relation(
        const frontend::SystemVerilogClassBase& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    void add_class(
        const frontend::SystemVerilogClassDeclaration& input,
        std::optional<semantic::ScopeId> parent_scope = std::nullopt,
        std::optional<semantic::DeclarationId> generate_owner = std::nullopt,
        std::string_view alternative_discriminator = {});
    void add_classes(
        const std::vector<frontend::SystemVerilogClassDeclaration>& inputs,
        std::optional<semantic::ScopeId> parent_scope = std::nullopt,
        std::optional<semantic::DeclarationId> generate_owner = std::nullopt,
        std::string_view alternative_discriminator = {});
    void synchronize_generate_class_ownership();
    void compose_constraints();

    [[nodiscard]] sv::PackedRange packed_range(
        const frontend::PackedRangeExpression& range,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] sv::TypeReference type_reference(
        const frontend::Type& input,
        const frontend::SourceSpan& fallback,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] semantic::DeclarationId add_declaration_record(
        semantic::ScopeId scope,
        sv::DeclarationForm form,
        semantic::DeclarationKind kind,
        std::string_view declaration_name,
        const frontend::SourceSpan& frontend_span,
        semantic::OriginId parent);
    [[nodiscard]] sv::Declaration& declaration(
        semantic::DeclarationId id);
    [[nodiscard]] semantic::TypeId ensure_type(
        std::string_view type_name,
        semantic::ScopeId scope,
        semantic::TypeKind kind,
        const sv::TypeReference& base,
        semantic::SourceSpanId span,
        semantic::OriginId declaration_origin);
    [[nodiscard]] semantic::ValueId ensure_value(
        std::string_view value_name,
        semantic::ScopeId scope,
        semantic::ValueKind kind,
        const sv::TypeReference& type,
        semantic::SourceSpanId span,
        semantic::OriginId declaration_origin);
    [[nodiscard]] semantic::DeclarationId add_type_declaration(
        const frontend::TypeAliasDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    void add_type_payload(
        const frontend::TypeAliasDeclaration& input,
        sv::TypeDefinition& output,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    template <typename Input>
    [[nodiscard]] semantic::DeclarationId add_object(
        const Input& input,
        semantic::ScopeId scope,
        semantic::OriginId parent,
        sv::DeclarationForm form,
        semantic::DeclarationKind declaration_kind,
        semantic::ValueKind value_kind,
        sv::Direction object_direction,
        const std::optional<frontend::Expression>& initializer);
    [[nodiscard]] semantic::DeclarationId add_parameter(
        const frontend::ParameterDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] semantic::DeclarationId add_signal(
        const frontend::SignalDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] semantic::DeclarationId add_variable(
        const frontend::VariableDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] semantic::DeclarationId add_function_argument(
        const frontend::FunctionArgument& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] semantic::DeclarationId add_task_argument(
        const frontend::TaskArgument& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    template <typename Range, typename Builder>
    void add_children(
        const Range& inputs,
        semantic::ScopeId scope,
        semantic::OriginId parent,
        std::vector<semantic::DeclarationId>& children,
        Builder builder)
    {
        for (const auto& input : inputs) {
            children.push_back((this->*builder)(input, scope, parent));
        }
    }
    [[nodiscard]] semantic::DeclarationId add_function(
        const frontend::FunctionDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] semantic::DeclarationId add_task(
        const frontend::TaskDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] semantic::DeclarationId add_modport(
        const frontend::SystemVerilogModport& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] sv::Delay instance_delay(
        const frontend::Delay& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] sv::TimingRecord timing_record(
        const frontend::VerilogSpecifyBlock& input,
        semantic::ScopeId scope,
        semantic::OriginId parent,
        std::size_t index);
    [[nodiscard]] sv::SourceToken source_token(
        const frontend::Token& input);
  [[nodiscard]] std::vector<sv::SourceToken> source_tokens(
      const std::vector<frontend::Token>& input);
  [[nodiscard]] sv::CovergroupFormal covergroup_formal(
      const frontend::SystemVerilogCovergroupFormal& input);
  [[nodiscard]] sv::CovergroupOptionAssignment covergroup_option(
      const frontend::SystemVerilogCovergroupOptionAssignment& input);
  [[nodiscard]] sv::CoverageBinValue coverage_bin_value(
      const frontend::SystemVerilogCoverageBinValue& input);
  [[nodiscard]] sv::CoverageTransitionSequence coverage_transition(
      const frontend::SystemVerilogCoverageTransitionSequence& input);
  [[nodiscard]] sv::CoverageBin coverage_bin(
      const frontend::SystemVerilogCoverageBin& input,
      semantic::OriginId parent);
  [[nodiscard]] sv::CoverageItem coverage_item(
      const frontend::SystemVerilogCoverageDeclaration& input,
      semantic::ScopeId scope,
      semantic::OriginId parent);
  [[nodiscard]] sv::CovergroupDeclaration covergroup_declaration(
      const frontend::SystemVerilogCovergroupDeclaration& input,
      semantic::ScopeId scope,
      std::optional<semantic::OriginId> parent);
  [[nodiscard]] semantic::ScopeId coverage_scope(
      std::string_view owner_identity) const;
  [[nodiscard]] sv::CovergroupInstance covergroup_instance(
      const frontend::SystemVerilogCovergroupInstance& input,
      const frontend::SystemVerilogCovergroupInstanceSyntax& syntax);
  [[nodiscard]] sv::DpiDeclaration dpi_declaration(
        const frontend::SystemVerilogDpiDeclaration& input,
        semantic::ScopeId scope,
        std::optional<semantic::OriginId> parent);
    [[nodiscard]] sv::ClockingSkew clocking_skew(
        const frontend::SystemVerilogClockingSkew& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] sv::ClockingBlock clocking_block(
        const frontend::SystemVerilogClockingBlock& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] sv::SequenceRange sequence_range(
        const frontend::SystemVerilogSequenceRange& input);
    [[nodiscard]] sv::SequenceExpression sequence_expression(
        const frontend::SystemVerilogSequenceExpression& input);
    [[nodiscard]] sv::PropertyExpression property_expression(
        const frontend::SystemVerilogPropertyExpression& input);
    [[nodiscard]] sv::ConcurrentAssertion concurrent_assertion(
        const frontend::SystemVerilogConcurrentAssertion& input,
        std::size_t index,
        semantic::OriginId parent);
    [[nodiscard]] sv::AssertionDeclaration assertion_declaration(
        const frontend::SystemVerilogAssertionDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);

    [[nodiscard]] semantic::InstanceId ensure_instance(
        const frontend::Instance& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] semantic::ProcessId add_process_skeleton(
        const frontend::Process& input,
        semantic::ScopeId parent_scope,
        semantic::OriginId parent_origin);
    [[nodiscard]] sv::Alias add_alias(
        const frontend::SystemVerilogAliasDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent,
        std::size_t index);
    [[nodiscard]] sv::LetDeclaration add_let(
        const frontend::SystemVerilogLetDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    [[nodiscard]] std::optional<sv::Defparam> add_defparam(
        const frontend::VerilogDefparamDeclaration& input,
        semantic::ScopeId scope,
        semantic::OriginId parent);
    void add_generate_body(
        const frontend::GenerateBody& input,
        sv::GenerateRegion& output);
    [[nodiscard]] sv::GenerateRegion add_generate(
        const frontend::GenerateRegion& input,
        semantic::ScopeId parent_scope,
        semantic::OriginId parent_origin,
        std::string alternative_discriminator = {});
    template <typename Input, typename Builder>
    void queue(
        const std::vector<Input>& inputs,
        std::size_t category,
        semantic::ScopeId scope,
        semantic::OriginId parent,
        std::vector<Pending>& pending,
        Builder builder);
    void queue_declarations(
        const frontend::GenerateBody& input,
        semantic::ScopeId scope,
        semantic::OriginId parent,
        std::vector<Pending>& pending);
    [[nodiscard]] static bool pending_less(
        const Pending& left, const Pending& right) noexcept;
    void add_unit(
        const frontend::DesignUnit& input, semantic::UnitId unit_id);

    semantic::Model& model_;
    sv::Hir& hir_;
    mutable SystemVerilogScopeSymbols scope_symbols_ { hir_ };
    mutable SystemVerilogModelSymbols model_symbols_ { model_, hir_ };
    // The genvar of each loop-generate block scope, which hides outer
    // declarations of its name inside the block (IEEE 1800-2017 27.4).
    std::map<semantic::ScopeId, support::SymbolId> genvar_scopes_;
    std::span<const frontend::SystemVerilogImport> current_imports_;
    // Block imports are supplied nearest-scope first during local typedef
    // projection; each import retains its owning scope for lexical lookup.
    std::span<const std::pair<semantic::ScopeId, sv::Import>> statement_imports_;
    std::multimap<std::string, semantic::ScopeId, std::less<>> class_scopes_;
    // The symbol of the class whose body each scope is, recorded when the
    // body opens (before its members are built).
    std::unordered_map<std::uint32_t, support::SymbolId> class_body_symbols_;
    std::unordered_map<const frontend::Expression*, semantic::ExpressionId>
        expressions_;
    SystemVerilogTypeProjection types_;
    // The scope of a class body -> the smallest canonical identity of the
    // class_scopes_ entries with that scope (the first of them in
    // class_scopes_ order).
    std::unordered_map<std::uint32_t, std::string> class_identity_by_scope_;
    // A class's canonical identity -> its identifiers (gate BE R5).
    std::unordered_map<std::string, support::ScopedName> class_identity_paths_;
    // The scope of a class body -> the canonical identity of the class it
    // extends, when the parser resolved it (IEEE 1800-2023 8.13).
    std::unordered_map<std::uint32_t, std::string> class_base_identity_by_scope_;
    // While the actuals of an extends or implements clause are projected:
    // the class's scope and the one it is declared in. A name there is a
    // parameter of the class or declared outside it, never a member of the
    // body that follows (IEEE 1800-2023 6.21, 8.13; relation_name_scope).
    std::optional<std::pair<semantic::ScopeId, semantic::ScopeId>>
        relation_scope_;
    // The canonical identity of a class -> the scope of its one body (not a
    // forward declaration); nullopt when generate scopes repeat it.
    std::unordered_map<std::string, std::optional<semantic::ScopeId>>
        class_body_scope_by_identity_;
};

// The structural identity of an anonymous aggregate type in `scope`, or
// nothing when its shape is not fixed by literals.
[[nodiscard]] std::optional<std::string> anonymous_aggregate_signature(
    const frontend::Type& type, semantic::ScopeId scope);

} // namespace fsim::app::application_detail::systemverilog_hir_detail
