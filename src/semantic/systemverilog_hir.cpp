// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/index_distance.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/systemverilog_literal.hpp"

#include <cstdlib>
#include <cstdio>
#include <boost/pfr/core.hpp>

#include <algorithm>
#include <functional>
#include <limits>
#include <concepts>
#include <ranges>
#include <type_traits>
#include <array>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>
#include <tuple>
#include <unordered_set>

namespace fsim::semantic::sv {
namespace {

// Sets the symbol of every Name and Declaration reachable from `value`.
template <typename Value>
void intern_names_in(Value& value)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::same_as<Type, Name>) {
        if (!value.symbol.valid() && !value.spelling.empty()) {
            value.symbol = support::systemverilog_symbol(value.spelling);
        }
    } else if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::same_as<Type, std::string>
        || std::same_as<Type, support::SymbolId>) {
        return;
    } else if constexpr (requires {
        typename Type::element_type;
        value.get();
    }) {
        // A shared pointee may be const and shared with other holders:
        // intern a private copy.
        if (value) {
            auto copy = std::make_shared<
                std::remove_const_t<typename Type::element_type>>(*value);
            intern_names_in(*copy);
            value = std::move(copy);
        }
    } else if constexpr (std::ranges::range<Type>) {
        for (auto& item : value) {
            intern_names_in(item);
        }
    } else if constexpr (requires {
        value.has_value();
        *value;
    }) {
        if (value.has_value()) {
            intern_names_in(*value);
        }
    } else if constexpr (std::is_aggregate_v<Type>) {
        // Declaration, ClassDeclaration, ClassParameter, ClassProperty and
        // ClassMethod: the symbol of `name`.
        if constexpr (requires {
            { value.name } -> std::convertible_to<std::string_view>;
            { value.symbol } -> std::convertible_to<support::SymbolId>;
        }) {
            if (!value.symbol.valid() && !value.name.empty()) {
                value.symbol = support::systemverilog_symbol(value.name);
            }
        }
        boost::pfr::for_each_field(
            value, [](auto& field) { intern_names_in(field); });
    }
}

bool udp_language_revision_matches(
    const Language language, const std::string_view standard) noexcept
{
    if (language == Language::verilog) {
        return standard == "1995" || standard == "verilog-1995"
            || standard == "2001" || standard == "verilog-2001"
            || standard == "2001-noconfig"
            || standard == "verilog-2001-noconfig"
            || standard == "2005" || standard == "verilog-2005";
    }
    return language == Language::system_verilog
        && (standard == "2005" || standard == "systemverilog-2005"
            || standard == "2009" || standard == "systemverilog-2009"
            || standard == "2012" || standard == "systemverilog-2012"
            || standard == "2017" || standard == "systemverilog-2017"
            || standard == "2023" || standard == "systemverilog-2023");
}

bool valid_udp_level(const UdpLevel value) noexcept
{
    switch (value) {
    case UdpLevel::zero:
    case UdpLevel::one:
    case UdpLevel::unknown:
    case UdpLevel::dont_care:
    case UdpLevel::binary:
        return true;
    }
    return false;
}

bool valid_udp_edge(const UdpEdge value) noexcept
{
    switch (value) {
    case UdpEdge::none:
    case UdpEdge::rising:
    case UdpEdge::falling:
    case UdpEdge::positive:
    case UdpEdge::negative:
    case UdpEdge::any:
    case UdpEdge::explicit_edge:
        return true;
    }
    return false;
}

bool valid_udp_output(const UdpOutput value) noexcept
{
    switch (value) {
    case UdpOutput::zero:
    case UdpOutput::one:
    case UdpOutput::unknown:
    case UdpOutput::no_change:
        return true;
    }
    return false;
}

} // namespace

bool udp_table_within_resource_budget(
    const std::size_t input_count, const std::size_t row_count) noexcept
{
    if (input_count
        > (maximum_udp_table_storage_bytes - sizeof(UdpTableRow))
            / sizeof(UdpInputPattern)) {
        return false;
    }
    const auto row_bytes
        = sizeof(UdpTableRow) + input_count * sizeof(UdpInputPattern);
    return row_bytes != 0
        && row_count <= maximum_udp_table_storage_bytes / row_bytes;
}

bool udp_declaration_well_formed(
    const UdpDeclaration& declaration) noexcept
{
    if (!udp_language_revision_matches(
            declaration.language, declaration.standard)
        || declaration.compatibility_profile.empty()
        || declaration.name.empty() || declaration.output.empty()
        || declaration.inputs.empty() || declaration.rows.empty()
        || !declaration.source.valid() || !declaration.origin.valid()
        || declaration.sequential != declaration.output_register
        || !udp_table_within_resource_budget(
            declaration.inputs.size(), declaration.rows.size())) {
        return false;
    }
    if (declaration.initial_output
        && (!declaration.sequential
            || !valid_udp_output(*declaration.initial_output)
            || *declaration.initial_output == UdpOutput::no_change)) {
        return false;
    }
    std::unordered_set<std::string> terminals;
    terminals.insert(declaration.output);
    for (const auto& input : declaration.inputs) {
        if (input.empty() || !terminals.insert(input).second) {
            return false;
        }
    }
    const auto same_pattern = [](const UdpInputPattern& left,
                                  const UdpInputPattern& right) {
        return left.level == right.level && left.edge == right.edge
            && left.previous == right.previous
            && left.current == right.current;
    };
    for (std::size_t index = 0; index < declaration.rows.size(); ++index) {
        const auto& row = declaration.rows[index];
        if (row.inputs.size() != declaration.inputs.size()
            || !row.source.valid()
            || row.current_state.has_value() != declaration.sequential
            || (row.current_state && !valid_udp_level(*row.current_state))
            || !valid_udp_output(row.output)
            || (!declaration.sequential
                && row.output == UdpOutput::no_change)) {
            return false;
        }
        const auto edge_count = std::ranges::count_if(
            row.inputs, [](const UdpInputPattern& input) {
                return input.edge != UdpEdge::none;
            });
        if (std::ranges::any_of(
                row.inputs, [](const UdpInputPattern& input) {
                    return !input.source.valid()
                        || !valid_udp_level(input.level)
                        || !valid_udp_edge(input.edge)
                        || !valid_udp_level(input.previous)
                        || !valid_udp_level(input.current);
                })) {
            return false;
        }
        if ((!declaration.sequential && edge_count != 0)
            || (declaration.sequential && edge_count > 1)) {
            return false;
        }
        for (std::size_t prior = 0; prior < index; ++prior) {
            const auto& earlier = declaration.rows[prior];
            if (row.current_state == earlier.current_state
                && row.inputs.size() == earlier.inputs.size()
                && std::ranges::equal(
                    row.inputs, earlier.inputs, same_pattern)) {
                return false;
            }
        }
    }
    return true;
}

namespace {

bool valid_record_origin(const Model& semantics,
    const SourceSpanId source, const OriginId origin)
{
    return source.valid() && source.value() < semantics.source_spans().size()
        && origin.valid() && origin.value() < semantics.origins().size()
        && semantics.origins()[origin.value()].source == source;
}

bool valid_source(const Model& semantics, const SourceSpanId source)
{
    return source.valid() && source.value() < semantics.source_spans().size();
}

bool valid_instance_ids(
    const Model& semantics, const std::span<const Instance> instances)
{
    std::set<std::uint32_t> identities;
    return std::ranges::all_of(instances, [&](const Instance& instance) {
        return instance.id.valid()
            && instance.id.value() < semantics.instances().size()
            && identities.insert(instance.id.value()).second;
    });
}

bool valid_dpi_enums(const DpiDeclaration& declaration)
{
    const auto valid_direction = [&] {
        switch (declaration.direction) {
        case DpiDirection::import:
        case DpiDirection::export_declaration:
            return true;
        }
        return false;
    }();
    const auto valid_owner = [&] {
        switch (declaration.owner_kind) {
        case DpiOwnerKind::compilation_unit:
        case DpiOwnerKind::design_unit:
            return true;
        }
        return false;
    }();
    const auto valid_qualifier = [&] {
        switch (declaration.qualifier) {
        case DpiQualifier::none:
        case DpiQualifier::pure:
        case DpiQualifier::context:
            return true;
        }
        return false;
    }();
    const auto valid_callable = [&] {
        switch (declaration.callable_kind) {
        case DpiCallableKind::function:
        case DpiCallableKind::task:
            return true;
        }
        return false;
    }();
    return valid_direction && valid_owner && valid_qualifier
        && valid_callable;
}

const fsim::semantic::Unit* systemverilog_owner(
    const Model& semantics, const ScopeId scope)
{
    if (!scope.valid() || scope.value() >= semantics.scopes().size()) {
        return nullptr;
    }
    const auto unit = semantics.scopes()[scope.value()].unit;
    if (!unit.valid() || unit.value() >= semantics.units().size()) {
        return nullptr;
    }
    const auto& owner = semantics.units()[unit.value()];
    return owner.language == Language::system_verilog ? &owner : nullptr;
}

bool dpi_owner_kind_matches(
    const fsim::semantic::Unit& owner, const DpiOwnerKind owner_kind)
{
    const auto compilation_unit
        = owner.kind
        == fsim::semantic::UnitKind::systemverilog_compilation_unit;
    return owner_kind == DpiOwnerKind::compilation_unit
        ? compilation_unit
        : !compilation_unit;
}

} // namespace

bool top_level_hir_collections_well_formed(
    const Model& semantics, const TopLevelHirView view)
{
    if (!valid_instance_ids(semantics, view.instances)) {
        return false;
    }

    std::set<std::pair<std::string, std::string>> udp_identities;
    for (const auto& declaration : view.udps) {
        const auto library = declaration.library.empty()
            ? std::string { "work" }
            : declaration.library;
        if (!udp_declaration_well_formed(declaration)
            || !valid_record_origin(
                semantics, declaration.source, declaration.origin)
            || !udp_identities.emplace(library, declaration.name).second) {
            return false;
        }
    }

    using DpiIdentity = std::tuple<DpiOwnerKind, ScopeId, std::string>;
    std::set<DpiIdentity> dpi_identities;
    std::set<std::string> export_linkages;
    std::set<std::uint32_t> dpi_origins;
    // One source position may declare an import in several compilation
    // units (a shared file or header); within one scope it is one profile.
    std::set<std::pair<ScopeId, std::uint32_t>> dpi_profile_sources;
    for (const auto& declaration : view.dpi_declarations) {
        const auto* owner = systemverilog_owner(
            semantics, declaration.owner_scope);
        if (!owner || !valid_dpi_enums(declaration)
            || !dpi_owner_kind_matches(*owner, declaration.owner_kind)
            || declaration.standard.empty()
            || declaration.owner_identity.empty()
            || declaration.link_name.empty()
            || declaration.systemverilog_name.empty()
            || declaration.linkage_name.empty()
            || (declaration.c_identifier
                && declaration.c_identifier->empty())
            || !valid_record_origin(
                semantics, declaration.source, declaration.origin)
            || !valid_source(semantics, declaration.profile_source)
            || !dpi_profile_sources.emplace(declaration.owner_scope,
                declaration.profile_source.value()).second
            || !dpi_origins.insert(declaration.origin.value()).second
            || !dpi_identities.emplace(declaration.owner_kind,
                    declaration.owner_scope,
                    declaration.systemverilog_name).second
            || (declaration.direction == DpiDirection::export_declaration
                && !export_linkages.insert(
                    declaration.linkage_name).second)) {
            return false;
        }
    }

    std::set<std::pair<ScopeId, std::string>>
        covergroup_runtime_identities;
    for (const auto& instance : view.covergroup_instances) {
        if (!systemverilog_owner(semantics, instance.owner_scope)
            || instance.name.empty() || instance.owner_identity.empty()
            || instance.declaration_identity.empty()
            || instance.runtime_identity.empty()
            || !valid_record_origin(
                semantics, instance.source, instance.origin)
            || !covergroup_runtime_identities.emplace(
                instance.owner_scope, instance.runtime_identity).second) {
            return false;
        }
    }
    return true;
}

std::string class_declaration_identity(
    const std::string_view canonical_identity,
    const std::string_view alternative_discriminator)
{
    if (alternative_discriminator.empty())
        return std::string { canonical_identity };
    return std::string { canonical_identity } + "@alternative["
        + std::string { alternative_discriminator } + "]";
}

std::string class_declaration_identity(
    const ClassDeclaration& declaration)
{
    return class_declaration_identity(declaration.canonical_identity,
        declaration.alternative_discriminator);
}

support::ScopedName class_identity_path(const ClassDeclaration& declaration)
{
    return declaration.identity_components.empty()
        ? support::scoped_name(declaration.canonical_identity)
        : support::ScopedName { declaration.identity_components };
}

support::ScopedName class_declaration_path(const ClassDeclaration& declaration)
{
    auto path = class_identity_path(declaration);
    if (!declaration.alternative_discriminator.empty() && !path.empty()) {
        path.components.back() += "@alternative["
            + declaration.alternative_discriminator + "]";
    }
    return path;
}

support::ScopedName relation_name_path(const ClassRelation& relation)
{
    if (!relation.name_components.empty()) {
        return support::ScopedName { relation.name_components };
    }
    return relation.name.empty() ? support::ScopedName { }
                                 : support::scoped_name(relation.name);
}

support::ScopedName constraint_name_path(const ConstraintExpression& expression)
{
    if (!expression.name_components.empty() && !expression.selects_member) {
        return support::ScopedName { expression.name_components };
    }
    return expression.text.empty() ? support::ScopedName { }
                                   : support::scoped_name(expression.text);
}

bool class_parameter_has_default(const ClassParameter& parameter) noexcept
{
    return parameter.type_parameter ? parameter.default_type.has_value()
                                    : parameter.default_value.has_value();
}

bool class_has_default_specialization(
    const std::function<const ClassDeclaration*(std::string_view)>& class_for,
    const ClassDeclaration& declaration)
{
    const auto defaulted = [](const ClassDeclaration& owner) {
        return std::ranges::all_of(owner.parameters,
            [](const ClassParameter& parameter) {
                return class_parameter_has_default(parameter);
            });
    };
    if (!defaulted(declaration)) {
        return false;
    }
    // A nested class takes the parameters of its enclosing classes (8.23).
    // BD2 E1 R2: `class_for` answers the first class (table order) whose
    // class_declaration_identity is the enclosing identity.
    const auto* current = &declaration;
    for (std::size_t depth = 0U;
        !current->enclosing_identity.empty() && depth < 32U; ++depth) {
        const auto* const enclosing = class_for(current->enclosing_identity);
        if (enclosing == nullptr) {
            break;
        }
        if (!defaulted(*enclosing)) {
            return false;
        }
        current = enclosing;
    }
    return true;
}

namespace {

// The record with an id in a span of records (gate BD2 E1 R1): the dense
// position is checked first, any other layout answers from a map of the
// first position of each id, built once per validation call on the first
// lookup that is not dense (verify mode checks the map once, when built).
// Same answers as find_by_id's search.
template <typename Record>
class SpanIdIndex {
public:
    explicit SpanIdIndex(const std::span<const Record> records) noexcept
        : records_(records)
    {
    }

    template <typename Tag>
    [[nodiscard]] const Record* find(const Id<Tag> id) const
    {
        if (!id.valid()) {
            return nullptr;
        }
        if (id.value() < records_.size()
            && records_[id.value()].id == id) {
            return &records_[id.value()];
        }
        if (!built_) {
            positions_.reserve(records_.size());
            for (std::size_t position = 0U; position < records_.size();
                ++position) {
                positions_.emplace(
                    records_[position].id.value(), position);
            }
            built_ = true;
            verify_first_match_index("systemverilog_hir.cpp:SpanIdIndex",
                records_, positions_.size(), [](const Record&) { return true; },
                [](const Record& record) { return record.id.value(); },
                [&](const std::uint32_t key) -> const Record* {
                    const auto found = positions_.find(key);
                    return found == positions_.end() ? nullptr
                                                     : &records_[found->second];
                });
        }
        const auto found = positions_.find(id.value());
        return found == positions_.end() ? nullptr : &records_[found->second];
    }

private:
    std::span<const Record> records_;
    mutable bool built_ { };
    mutable std::unordered_map<std::uint32_t, std::size_t> positions_;
};

const Declaration* declaration_for(
    const SpanIdIndex<Declaration>& declarations, const DeclarationId id)
{
    return declarations.find(id);
}

const Statement* statement_for(
    const SpanIdIndex<Statement>& statements, const StatementId id)
{
    return statements.find(id);
}

// The first class of a span with each identity / enclosing scope (gate BD2
// E1 R1), built once per validation call (verify mode checks both maps
// then).
struct ClassIndex {
    explicit ClassIndex(const std::span<const ClassDeclaration> classes)
    {
        by_identity.reserve(classes.size());
        by_scope.reserve(classes.size());
        for (const auto& declaration : classes) {
            by_identity.emplace(
                class_declaration_identity(declaration), &declaration);
            by_scope.emplace(declaration.scope.value(), &declaration);
        }
        const auto all = [](const ClassDeclaration&) { return true; };
        verify_first_match_index("systemverilog_hir.cpp:ClassIndex identity",
            classes, by_identity.size(), all,
            [](const ClassDeclaration& declaration) {
                return class_declaration_identity(declaration);
            },
            [&](const std::string& identity) { return find(identity); });
        verify_first_match_index("systemverilog_hir.cpp:ClassIndex scope",
            classes, by_scope.size(), all,
            [](const ClassDeclaration& declaration) {
                return declaration.scope;
            },
            [&](const ScopeId scope) { return find_by_scope(scope); });
    }

    [[nodiscard]] const ClassDeclaration* find(
        const std::string_view identity) const
    {
        const auto found = by_identity.find(std::string { identity });
        return found == by_identity.end() ? nullptr : found->second;
    }

    [[nodiscard]] const ClassDeclaration* find_by_scope(
        const ScopeId scope) const
    {
        const auto found = by_scope.find(scope.value());
        return found == by_scope.end() ? nullptr : found->second;
    }

    std::unordered_map<std::string, const ClassDeclaration*> by_identity;
    std::unordered_map<std::uint32_t, const ClassDeclaration*> by_scope;
};

bool valid_source_origin(const Model& semantics, const SourceSpanId source,
    const OriginId origin)
{
    return source.valid() && source.value() < semantics.source_spans().size()
        && origin.valid() && origin.value() < semantics.origins().size()
        && semantics.origins()[origin.value()].source == source;
}

bool valid_actual_association(
    const Model& semantics, const ActualAssociation& actual)
{
    if (!actual.source.valid()
        || actual.source.value() >= semantics.source_spans().size()) {
        return false;
    }
    switch (actual.kind) {
    case ActualKind::expression:
        return actual.expression.has_value() && !actual.type;
    case ActualKind::type:
        return actual.type.has_value() && !actual.expression;
    case ActualKind::default_value:
    case ActualKind::open:
        return !actual.expression && !actual.type;
    }
    return false;
}

struct ClassClosure {
    const Model& semantics;
    SpanIdIndex<Declaration> declarations;
    SpanIdIndex<Statement> statements;
    std::set<DeclarationId> active_declarations;
    std::set<DeclarationId> claimed_declarations;
    std::set<StatementId> active_statements;
    std::set<StatementId> claimed_statements;
    std::set<ScopeId> class_scopes;
    std::set<ScopeId> callable_scopes;
};

bool valid_declaration_closure(ClassClosure& closure,
    DeclarationId id, ScopeId expected_scope,
    OriginId expected_parent);

bool valid_statement_closure(ClassClosure& closure,
    const StatementId id, const ScopeId expected_scope,
    const OriginId expected_parent)
{
    if (!fsim::support::stack_growth_detail::has_room()) {
        return fsim::support::with_stack(
            [&] { return valid_statement_closure(closure, id, expected_scope, expected_parent); });
    }
    if (closure.claimed_statements.contains(id))
        return false;
    if (!closure.active_statements.insert(id).second)
        return false;
    const auto* statement = statement_for(closure.statements, id);
    if (statement == nullptr || statement->scope != expected_scope
        || !valid_source_origin(
            closure.semantics, statement->source, statement->origin)
        || closure.semantics.origins()[statement->origin.value()].parent
            != std::optional<OriginId> { expected_parent }
        || id.value()
            >= closure.semantics.statement_identities().size()) {
        return false;
    }
    const auto& identity
        = closure.semantics.statement_identities()[id.value()];
    if (identity.id != id || identity.scope != statement->scope
        || identity.source != statement->source
        || identity.origin != statement->origin) {
        return false;
    }
    if (!statement->imports.empty()
        && (statement->kind != StatementKind::block
            || !statement->nested_scope
            || std::ranges::any_of(statement->imports,
                [](const Import& import) {
                    return import.package.spelling.empty()
                        || import.wildcard == import.member.has_value()
                        || (import.member
                            && import.member->spelling.empty());
                }))) {
        return false;
    }
    auto child_scope = statement->scope;
    if (statement->nested_scope
        && (!statement->nested_scope->valid()
            || statement->nested_scope->value()
                >= closure.semantics.scopes().size())) {
        return false;
    }
    if (statement->nested_scope) {
        const auto& nested
            = closure.semantics.scopes()[statement->nested_scope->value()];
        if (nested.id != *statement->nested_scope
            || nested.parent
                != std::optional<ScopeId> { statement->scope }
            || nested.source != statement->source
            || nested.origin != statement->origin
            || closure.semantics.scopes()[statement->scope.value()].unit
                != nested.unit) {
            return false;
        }
        child_scope = *statement->nested_scope;
    } else if (!statement->declarations.empty()) {
        return false;
    }
    std::set<DeclarationId> local_declarations;
    for (const auto declaration : statement->declarations) {
        if (!local_declarations.insert(declaration).second
            || !valid_declaration_closure(closure, declaration,
                child_scope, statement->origin)) {
            return false;
        }
    }
    const auto validate = [&](const StatementId child) {
        return valid_statement_closure(
            closure, child, child_scope, statement->origin);
    };
    if (!std::ranges::all_of(statement->statements, validate)
        || !std::ranges::all_of(statement->else_statements, validate)
        || !std::ranges::all_of(statement->loop_updates, validate)
        || !std::ranges::all_of(statement->loop_initializations, validate)) {
        return false;
    }
    for (const auto& alternative : statement->case_alternatives) {
        if (!std::ranges::all_of(alternative.statements, validate))
            return false;
    }
    closure.active_statements.erase(id);
    closure.claimed_statements.insert(id);
    return true;
}

bool valid_declaration_closure(ClassClosure& closure,
    const DeclarationId id, const ScopeId expected_scope,
    const OriginId expected_parent)
{
    if (closure.claimed_declarations.contains(id)) {
        const auto* declaration = declaration_for(
            closure.declarations, id);
        return declaration != nullptr
            && declaration->scope == expected_scope
            && declaration->origin.valid()
            && declaration->origin.value()
                < closure.semantics.origins().size()
            && closure.semantics.origins()[declaration->origin.value()].parent
                == std::optional<OriginId> { expected_parent };
    }
    if (!closure.active_declarations.insert(id).second)
        return false;
    const auto* declaration = declaration_for(closure.declarations, id);
    if (declaration == nullptr || declaration->scope != expected_scope
        || !valid_source_origin(closure.semantics,
            declaration->source, declaration->origin)
        || closure.semantics.origins()[declaration->origin.value()].parent
            != std::optional<OriginId> { expected_parent }
        || id.value() >= closure.semantics.declarations().size()) {
        return false;
    }
    const auto& identity = closure.semantics.declarations()[id.value()];
    if (identity.id != id || identity.scope != declaration->scope
        || identity.source != declaration->source
        || identity.origin != declaration->origin) {
        return false;
    }

    auto child_scope = declaration->scope;
    if (declaration->callable) {
        if (!declaration->nested_scope
            || !declaration->nested_scope->valid()
            || declaration->nested_scope->value()
                >= closure.semantics.scopes().size()) {
            return false;
        }
        const auto& nested
            = closure.semantics.scopes()[declaration->nested_scope->value()];
        if (nested.id != *declaration->nested_scope
            || nested.parent
                != std::optional<ScopeId> { declaration->scope }
            || nested.source != declaration->source
            || nested.origin != declaration->origin
            || closure.semantics.scopes()[declaration->scope.value()].unit
                != nested.unit) {
            return false;
        }
        child_scope = *declaration->nested_scope;
        closure.callable_scopes.insert(child_scope);
    } else if (declaration->nested_scope
        || !declaration->statements.empty()) {
        return false;
    }

    if (declaration->callable) {
        std::set<DeclarationId> formals;
        for (const auto formal : declaration->callable->formals) {
            if (!formals.insert(formal).second
                || std::ranges::find(declaration->children, formal)
                    == declaration->children.end()
                || !valid_declaration_closure(closure, formal,
                    child_scope, declaration->origin)) {
                return false;
            }
        }
    }
    std::set<DeclarationId> children;
    for (const auto child : declaration->children) {
        if (!children.insert(child).second
            || !valid_declaration_closure(closure, child,
                child_scope, declaration->origin)) {
            return false;
        }
    }
    std::set<StatementId> statements;
    for (const auto statement : declaration->statements) {
        if (!statements.insert(statement).second
            || !valid_statement_closure(closure, statement,
                child_scope, declaration->origin)) {
            return false;
        }
    }
    closure.active_declarations.erase(id);
    closure.claimed_declarations.insert(id);
    return true;
}

std::string generate_class_ownership_error(const Model& semantics,
    const std::span<const Unit> units,
    const SpanIdIndex<Declaration>& declarations,
    const ClassIndex& class_index,
    const std::span<const ClassDeclaration> classes)
{
    std::set<std::string> owned;
    std::set<std::string> alternative_discriminators;
    const auto class_for = [&](const std::string_view identity) {
        return class_index.find(identity);
    };
    const auto validate = [&](const auto& self,
                              const GenerateRegion& region) -> std::string {
        const auto* owner = declaration_for(
            declarations, region.declaration);
        if (owner == nullptr || owner->form != DeclarationForm::generated) {
            return "generate region has no generated declaration owner";
        }
        if (!region.scope.valid()
            || region.scope.value() >= semantics.scopes().size()) {
            return "generate region has an invalid semantic scope";
        }
        if (!region.alternative_discriminator.empty()) {
            alternative_discriminators.insert(
                region.alternative_discriminator);
        }
        std::set<std::string> local;
        for (const auto& identity : region.class_declarations) {
            const auto* declaration = class_for(identity);
            if (declaration == nullptr)
                return "generate region names an unknown class '"
                    + identity + "'";
            if (declaration->generate_owner != region.declaration)
                return "generated class '" + identity
                    + "' names a different generate owner";
            if (declaration->alternative_discriminator
                != region.alternative_discriminator) {
                return "generated class '" + identity
                    + "' has a mismatched alternative discriminator";
            }
            if (!scope_within(
                    semantics, declaration->scope, region.scope)) {
                return "generated class '" + identity
                    + "' is outside its generate scope";
            }
            if (!local.insert(identity).second)
                return "generate region repeats class '" + identity + "'";
            if (!owned.insert(identity).second)
                return "generated class '" + identity
                    + "' is owned by multiple generate regions";
        }
        std::set<std::string> alternatives;
        for (const auto& alternative : region.alternatives) {
            if (alternative.alternative_discriminator.empty())
                return "generate alternative has no discriminator";
            if (!alternatives.insert(
                    alternative.alternative_discriminator).second) {
                return "generate region repeats alternative discriminator '"
                    + alternative.alternative_discriminator + "'";
            }
            if (!alternative.scope.valid()
                || alternative.scope.value() >= semantics.scopes().size()) {
                return "generate alternative has an invalid semantic scope";
            }
            const auto matching_nested = std::ranges::count_if(
                region.nested, [&](const GenerateRegion& nested) {
                    return nested.scope == alternative.scope
                        && nested.alternative_discriminator
                            == alternative.alternative_discriminator
                        && nested.class_declarations
                            == alternative.class_declarations;
                });
            if (region.kind != GenerateKind::selection
                || matching_nested != 1) {
                return "generate alternative does not have one matching "
                    "nested selection region";
            }
            alternative_discriminators.insert(
                alternative.alternative_discriminator);
            std::set<std::string> alternative_classes;
            for (const auto& identity : alternative.class_declarations) {
                const auto* declaration = class_for(identity);
                if (declaration == nullptr)
                    return "generate alternative names an unknown class '"
                        + identity + "'";
                if (declaration->alternative_discriminator
                    != alternative.alternative_discriminator) {
                    return "generate alternative class '" + identity
                        + "' has a mismatched discriminator";
                }
                if (!scope_within(
                        semantics, declaration->scope, alternative.scope)) {
                    return "generate alternative class '" + identity
                        + "' is outside its alternative scope";
                }
                if (!alternative_classes.insert(identity).second) {
                    return "generate alternative repeats class '"
                        + identity + "'";
                }
            }
        }
        for (const auto& child : region.nested) {
            if (auto error = self(self, child); !error.empty())
                return error;
        }
        return { };
    };
    for (const auto& unit : units) {
        for (const auto& region : unit.generates) {
            if (auto error = validate(validate, region); !error.empty()) {
                return error;
            }
        }
    }
    for (const auto& declaration : classes) {
        const auto identity = class_declaration_identity(declaration);
        if (!declaration.generate_owner) {
            if (!declaration.alternative_discriminator.empty()) {
                return "ordinary class '" + identity
                    + "' has a generate alternative discriminator";
            }
            continue;
        }
        if (!owned.contains(identity))
            return "generated class '" + identity
                + "' is not owned by a retained generate region";
        if (!declaration.alternative_discriminator.empty()
            && !alternative_discriminators.contains(
                declaration.alternative_discriminator)) {
            return "generated class '" + identity
                + "' names an unknown alternative discriminator";
        }
    }
    return { };
}

} // namespace

std::string class_hir_error(const Model& semantics,
    const std::span<const Unit> units,
    const std::span<const Declaration> declarations,
    const std::span<const Statement> statements,
    const std::span<const ClassDeclaration> classes)
{
    for (const auto& declaration : declarations) {
        if ((declaration.const_reference || declaration.static_reference)
            && (declaration.form != DeclarationForm::port
                || declaration.direction != Direction::ref)) {
            return "SystemVerilog reference qualifier is attached to a "
                   "non-reference formal";
        }
    }
    std::set<std::string> class_identities;
    std::set<std::string> constraint_identities;
    std::set<ScopeId> class_scopes;
    ClassClosure closure { semantics, SpanIdIndex<Declaration> { declarations },
        SpanIdIndex<Statement> { statements }, { }, { }, { }, { }, { }, { } };
    const ClassIndex class_index { classes };
    const auto class_for = [&](const std::string_view identity) {
        return class_index.find(identity);
    };
    // The identities each class lists as nested, built on first use.
    std::unordered_map<const ClassDeclaration*,
        std::unordered_set<std::string_view>>
        nested_identity_sets;
    for (const auto& declaration : classes) {
        const auto identity = class_declaration_identity(declaration);
        if (declaration.name.empty() || declaration.canonical_identity.empty()
            || !class_identities.insert(identity).second
            || !declaration.scope.valid()
            || declaration.scope.value() >= semantics.scopes().size()
            || !valid_source_origin(
                semantics, declaration.source, declaration.origin)) {
            return "SystemVerilog class identity/source/origin is invalid";
        }
        const auto& scope = semantics.scopes()[declaration.scope.value()];
        if (scope.id != declaration.scope || scope.name != declaration.name
            || scope.source != declaration.source
            || scope.origin != declaration.origin || !scope.parent
            || !scope.parent->valid()
            || scope.parent->value() >= semantics.scopes().size()
            || !scope.unit.valid()
            || scope.unit.value() >= semantics.units().size()) {
            return "SystemVerilog class scope does not match its semantic owner";
        }
        const auto& origin = semantics.origins()[declaration.origin.value()];
        const auto& parent_scope
            = semantics.scopes()[scope.parent->value()];
        if (origin.parent
                != std::optional<OriginId> { parent_scope.origin }
            || parent_scope.unit != scope.unit
            || origin.detail != identity
            || !class_scopes.insert(declaration.scope).second) {
            return "SystemVerilog class origin/parent is inconsistent";
        }
        const auto& owner = semantics.units()[scope.unit.value()];
        if (owner.language != Language::system_verilog
            && owner.language != Language::verilog) {
            return "SystemVerilog class belongs to a foreign-language unit";
        }
        closure.class_scopes.insert(declaration.scope);

        std::set<DeclarationId> members;
        for (const auto member : declaration.member_declarations) {
            const auto* record = declaration_for(closure.declarations, member);
            if (record == nullptr || record->scope != declaration.scope
                || !valid_source_origin(
                    semantics, record->source, record->origin)
                || semantics.origins()[record->origin.value()].parent
                    != std::optional<OriginId> { declaration.origin }
                || semantics.origins()[record->origin.value()].detail
                    != record->name
                || !members.insert(member).second) {
                return "SystemVerilog class member ownership is invalid";
            }
        }
        const auto member_matches = [&](const DeclarationId id,
                                        const SourceSpanId source,
                                        const OriginId member_origin) {
            const auto* record = declaration_for(closure.declarations, id);
            return record != nullptr && members.contains(id)
                && record->scope == declaration.scope
                && record->source == source
                && record->origin == member_origin
                && valid_source_origin(semantics, source, member_origin)
                && semantics.origins()[member_origin.value()].parent
                    == std::optional<OriginId> { declaration.origin };
        };
        for (const auto& parameter : declaration.parameters) {
            const auto* member = declaration_for(closure.declarations, parameter.declaration);
            const auto expected = parameter.type_parameter
                ? DeclarationForm::type_parameter
                : DeclarationForm::parameter;
            if (member == nullptr || parameter.name.empty()
                || member->name != parameter.name
                || (member->form != expected
                    && member->form != DeclarationForm::local_parameter)
                || !member_matches(parameter.declaration,
                    parameter.source, parameter.origin)) {
                return "SystemVerilog class parameter ownership is invalid";
            }
        }
        for (const auto alias : declaration.type_aliases) {
            const auto* member = declaration_for(closure.declarations, alias);
            if (member == nullptr
                || member->form != DeclarationForm::typedef_declaration
                || !members.contains(alias)) {
                return "SystemVerilog class type-alias ownership is invalid";
            }
        }
        std::set<std::string> property_identities;
        for (const auto& property : declaration.properties) {
            const auto* member = declaration_for(closure.declarations, property.declaration);
            if (member == nullptr || member->form != DeclarationForm::variable
                || property.name.empty() || member->name != property.name
                || property.owner_identity != identity
                || !property_identities.insert(
                    property.canonical_identity).second
                || !member_matches(property.declaration,
                    property.source, property.origin)) {
                return "SystemVerilog class property ownership is invalid";
            }
        }
        std::set<DeclarationId> method_declarations;
        std::set<std::pair<std::string, std::string>> method_profiles;
        for (const auto& method : declaration.methods) {
            const auto* member = declaration_for(closure.declarations, method.declaration);
            const bool function = method.kind != ClassMethodKind::task;
            if (member == nullptr || method.name.empty()
                || member->name != method.name
                || method.owner_identity != identity
                || method.canonical_identity.empty()
                || method.profile_identity.empty()
                || member->form
                    != (function ? DeclarationForm::function
                                 : DeclarationForm::task)
                || !member->callable
                || member->callable->function != function
                || !member->nested_scope
                || !method_declarations.insert(method.declaration).second
                || !method_profiles.insert(
                    { method.owner_identity, method.profile_identity }).second
                || !member_matches(method.declaration,
                    method.source, method.origin)) {
                return "SystemVerilog class method ownership/profile is invalid";
            }
            const auto callable_scope = *member->nested_scope;
            if (!callable_scope.valid()
                || callable_scope.value() >= semantics.scopes().size()
                || semantics.scopes()[callable_scope.value()].parent
                    != std::optional<ScopeId> { declaration.scope }
                || semantics.scopes()[callable_scope.value()].unit
                    != scope.unit
                || semantics.scopes()[callable_scope.value()].source
                    != method.source
                || semantics.scopes()[callable_scope.value()].origin
                    != method.origin) {
                return "SystemVerilog class method callable scope is invalid";
            }
        }
        const auto valid_relation = [&](const ClassRelation& relation) {
            return !relation.name.empty()
                && valid_source_origin(
                    semantics, relation.source, relation.origin)
                && semantics.origins()[relation.origin.value()].parent
                    == std::optional<OriginId> { declaration.origin }
                && std::ranges::all_of(
                    relation.actuals, [&](const ActualAssociation& actual) {
                        return valid_actual_association(semantics, actual);
                    });
        };
        for (const auto& relation : declaration.extended_interfaces) {
            if (!valid_relation(relation)) {
                return "SystemVerilog class interface relation is invalid";
            }
        }
        for (const auto& relation : declaration.implemented_interfaces) {
            if (!valid_relation(relation)) {
                return "SystemVerilog class interface relation is invalid";
            }
        }
        if (declaration.base
            && (!valid_relation(*declaration.base)
                || declaration.base->declaration_identity
                    != declaration.base_declaration_identity)) {
            return "SystemVerilog class base relation is invalid";
        }
        for (const auto& constraint : declaration.constraints) {
            if (constraint.owner_identity != identity
                || constraint.canonical_identity.empty()
                || !valid_source_origin(
                    semantics, constraint.source, constraint.origin)
                || semantics.origins()[constraint.origin.value()].parent
                    != std::optional<OriginId> { declaration.origin }
                || !constraint_identities.insert(
                    constraint.canonical_identity).second) {
                return "SystemVerilog class constraint ownership is invalid";
            }
        }
        for (const auto member : declaration.member_declarations) {
            if (!valid_declaration_closure(closure, member,
                    declaration.scope, declaration.origin)) {
                return "SystemVerilog class declaration/body closure is invalid";
            }
        }
    }

    for (const auto& declaration : classes) {
        const auto identity = class_declaration_identity(declaration);
        const auto& scope = semantics.scopes()[declaration.scope.value()];
        const auto* enclosing = class_index.find_by_scope(*scope.parent);
        if (enclosing != nullptr) {
            auto nested_set = nested_identity_sets.find(enclosing);
            if (nested_set == nested_identity_sets.end()) {
                nested_set = nested_identity_sets.emplace(enclosing,
                    std::unordered_set<std::string_view> { }).first;
                nested_set->second.insert(
                    enclosing->nested_class_identities.begin(),
                    enclosing->nested_class_identities.end());
            }
            if (declaration.enclosing_identity
                    != class_declaration_identity(*enclosing)
                || !nested_set->second.contains(identity)) {
                return "SystemVerilog nested class parent is inconsistent";
            }
        } else {
            const auto& owner = semantics.units()[scope.unit.value()];
            const auto expected = support::spelled(support::ScopedName { {
                owner.library.empty() ? std::string { "work" } : owner.library,
                owner.name } });
            if (declaration.enclosing_identity != expected) {
                return "SystemVerilog class enclosing unit is inconsistent";
            }
        }
        std::set<std::string> nested;
        for (const auto& nested_identity
            : declaration.nested_class_identities) {
            const auto* child = class_for(nested_identity);
            if (child == nullptr || !nested.insert(nested_identity).second
                || semantics.scopes()[child->scope.value()].parent
                    != std::optional<ScopeId> { declaration.scope }) {
                return "SystemVerilog nested class ownership is invalid";
            }
        }
    }
    // A composed constraint may select one declared by a base class that
    // comes later in the class list, so these are checked once every
    // class's own constraints are known.
    for (const auto& declaration : classes) {
        // A constraint inherited from a class outside this HIR (a catalog
        // projection of one class) is checked where that class is.
        // `owner`: the class declaring the constraint (gate BE R5: never
        // split from its identity).
        const auto known = [&](const std::string& constraint_identity,
                               const std::string& owner) {
            if (constraint_identities.contains(constraint_identity)) {
                return true;
            }
            return !owner.empty() && !class_identities.contains(owner);
        };
        std::set<std::string> composed;
        for (const auto& constraint : declaration.composed_constraints) {
            if (constraint.name.empty()
                || !known(constraint.selected_identity,
                    constraint.selected_owner)
                || !composed.insert(constraint.name).second
                || (!constraint.overridden_identity.empty()
                    && !known(constraint.overridden_identity,
                        constraint.overridden_owner))) {
                return "SystemVerilog composed class constraint is invalid";
            }
        }
    }
    if (auto error = generate_class_ownership_error(
            semantics, units, closure.declarations, class_index, classes);
        !error.empty()) {
        return "SystemVerilog generated-class ownership is invalid: "
            + error;
    }
    // Whether a scope lies inside a class callable, by one walk up its
    // ancestors, memoized per scope.
    std::unordered_map<std::uint32_t, bool> within_callable_cache;
    const auto within_callable = [&](const ScopeId start) {
        if (!start.valid()) {
            return false;
        }
        if (const auto cached = within_callable_cache.find(start.value());
            cached != within_callable_cache.end()) {
            return cached->second;
        }
        bool result = false;
        auto scope = start;
        std::size_t steps { };
        while (scope.valid() && scope.value() < semantics.scopes().size()
            && steps++ <= semantics.scopes().size()) {
            if (closure.callable_scopes.contains(scope)) {
                result = true;
                break;
            }
            const auto parent = semantics.scopes()[scope.value()].parent;
            if (!parent) {
                break;
            }
            scope = *parent;
        }
        within_callable_cache.emplace(start.value(), result);
        return result;
    };
    const auto class_owned_scope = [&](const ScopeId scope) {
        return closure.class_scopes.contains(scope) || within_callable(scope);
    };
    // The typedefs by (scope, origin), in table order.
    std::unordered_map<std::uint64_t, std::vector<const Declaration*>>
        typedefs_by_scope_origin;
    const auto typedef_key = [](const ScopeId scope, const OriginId origin) {
        return (static_cast<std::uint64_t>(scope.value()) << 32U)
            | origin.value();
    };
    for (const auto& candidate : declarations) {
        if (candidate.form == DeclarationForm::typedef_declaration) {
            typedefs_by_scope_origin[typedef_key(
                candidate.scope, candidate.origin)].push_back(&candidate);
        }
    }
    for (const auto& declaration : declarations) {
        if (declaration.form != DeclarationForm::enumeration_literal
            || !class_owned_scope(declaration.scope)
            || !declaration.origin.valid()
            || declaration.origin.value() >= semantics.origins().size()) {
            continue;
        }
        const auto parent = semantics.origins()[declaration.origin.value()]
                                .parent;
        // The first claimed typedef of this scope and origin, in table
        // order (claims grow while the loop runs).
        const auto* const owner = checked_find(
            "systemverilog_hir.cpp:class_hir_error: claimed typedef owner of "
            "an enumeration literal",
            [&]() -> const Declaration* {
                if (!parent) {
                    return nullptr;
                }
                const auto candidates = typedefs_by_scope_origin.find(
                    typedef_key(declaration.scope, *parent));
                if (candidates == typedefs_by_scope_origin.end()) {
                    return nullptr;
                }
                for (const auto* candidate : candidates->second) {
                    if (closure.claimed_declarations.contains(candidate->id)) {
                        return candidate;
                    }
                }
                return nullptr;
            },
            [&]() -> const Declaration* {
                const auto old_owner = std::ranges::find_if(
                    declarations, [&](const Declaration& candidate) {
                        return parent && candidate.scope == declaration.scope
                            && candidate.form
                                == DeclarationForm::typedef_declaration
                            && candidate.origin == *parent
                            && closure.claimed_declarations.contains(
                                candidate.id);
                    });
                return old_owner == declarations.end() ? nullptr : &*old_owner;
            });
        if (owner == nullptr
            || !valid_declaration_closure(closure, declaration.id,
                declaration.scope, owner->origin)) {
            return "SystemVerilog class enumeration closure is invalid";
        }
    }
    for (const auto& declaration : semantics.declarations()) {
        if (class_owned_scope(declaration.scope)
            && !closure.claimed_declarations.contains(declaration.id)) {
            return "SystemVerilog class declaration is orphaned";
        }
    }
    for (const auto& declaration : declarations) {
        if (class_owned_scope(declaration.scope)
            && !closure.claimed_declarations.contains(declaration.id)) {
            return "SystemVerilog class declaration record is orphaned";
        }
    }
    for (const auto& statement : semantics.statement_identities()) {
        if (within_callable(statement.scope)
            && !closure.claimed_statements.contains(statement.id)) {
            return "SystemVerilog class statement is orphaned";
        }
    }
    for (const auto& statement : statements) {
        if (within_callable(statement.scope)
            && !closure.claimed_statements.contains(statement.id)) {
            return "SystemVerilog class statement record is orphaned";
        }
    }
    return { };
}

void Hir::note_mutation() noexcept { ++revision_; }


const Declaration* Hir::find_declaration(const DeclarationId id) const noexcept
{
    return declaration_ids_.find(declarations_, id, structure_generation_);
}

const Unit* Hir::find_unit(const UnitId id) const noexcept
{
    return unit_ids_.find(units_, id, structure_generation_);
}

const TypeDefinition* Hir::find_type(const TypeId id) const noexcept
{
    return type_ids_.find(types_, id, structure_generation_);
}

const TypeDefinition* Hir::unique_type_named(const std::string_view name) const noexcept
{
    return type_names_.unique(types_, name, structure_generation_);
}

void TypeNameIndex::reset() noexcept
{
    std::unique_lock lock { mutex_ };
    names_.clear();
    data_ = nullptr;
    size_ = 0U;
    generation_ = 0U;
    built_ = false;
}

const TypeDefinition* TypeNameIndex::unique(
    const std::vector<TypeDefinition>& types, const std::string_view name,
    const std::uint64_t structure_generation) const noexcept
{
    const auto answer = [&]() -> const TypeDefinition* {
        const auto found = names_.find(std::string { name });
        if (found == names_.end() || found->second.second != 1U) {
            return nullptr;
        }
        return &types[found->second.first];
    };
    const auto current = [&] {
        return built_ && data_ == types.data() && size_ == types.size()
            && generation_ == structure_generation;
    };
    const TypeDefinition* result = nullptr;
    bool decided = false;
    try {
        {
            std::shared_lock lock { mutex_ };
            if (current()) {
                result = answer();
                decided = true;
            }
        }
        if (!decided) {
            std::unique_lock lock { mutex_ };
            if (!current()) {
                names_.clear();
                for (std::uint32_t position { }; position < types.size(); ++position) {
                    auto& entry = names_.try_emplace(types[position].name,
                        position, 0U).first->second;
                    ++entry.second;
                }
                data_ = types.data();
                size_ = types.size();
                generation_ = structure_generation;
                built_ = true;
            }
            result = answer();
        }
    } catch (...) {
        std::fprintf(stderr, "TypeNameIndex: out of memory building the index\n");
        std::abort();
    }
    // A type renamed in place without a structure-generation change leaves
    // the names stale; verify mode finds that writer.
    return checked_find("TypeNameIndex::unique: type by name",
        [&] { return result; },
        [&]() -> const TypeDefinition* {
            const TypeDefinition* searched = nullptr;
            for (const auto& candidate : types) {
                if (candidate.name == name) {
                    if (searched != nullptr) {
                        return nullptr;
                    }
                    searched = &candidate;
                }
            }
            return searched;
        });
}

Hir::DeferredExpressions::DeferredExpressions(ExpressionLoader loader)
    : state_ { std::make_shared<State>() }
{
    state_->loader = std::move(loader);
}

Hir::DeferredExpressions::DeferredExpressions(const DeferredExpressions& other)
{
    // A copy of a HIR whose table is not filled copies the empty table: it
    // defers to the same loader, with a state of its own.
    if (const auto loader = other.pending()) {
        state_ = std::make_shared<State>();
        state_->loader = *loader;
    }
}

Hir::DeferredExpressions& Hir::DeferredExpressions::operator=(
    const DeferredExpressions& other)
{
    if (this != &other) {
        DeferredExpressions copy { other };
        *this = std::move(copy);
    }
    return *this;
}

std::shared_ptr<const Hir::ExpressionLoader> Hir::DeferredExpressions::pending() const
{
    if (!state_) {
        return nullptr;
    }
    const std::lock_guard lock { state_->mutex };
    return state_->done ? nullptr
                        : std::make_shared<const ExpressionLoader>(state_->loader);
}

template <typename Fill>
void Hir::DeferredExpressions::load(const Fill& fill) const
{
    if (ready()) {
        return;
    }
    const std::lock_guard lock { state_->mutex };
    if (!state_->done.load(std::memory_order_relaxed)) {
        fill(state_->loader);
        state_->done.store(true, std::memory_order_release);
    }
}

void Hir::defer_expressions(ExpressionLoader loader)
{
    // (A fresh vector: `= { }` would keep the capacity.)
    std::vector<Expression> { }.swap(expressions_);
    note_mutation();
    deferred_expressions_ = DeferredExpressions { std::move(loader) };
}

void Hir::load_expressions() const
{
    deferred_expressions_.load([this](const ExpressionLoader& loader) {
        // Logically const: the table the HIR stands for is read in.
        auto& self = const_cast<Hir&>(*this);
        self.expressions_ = loader();
        self.note_mutation();
        self.note_structure_changed();
    });
}

const Expression* Hir::find_expression(const ExpressionId id) const
{
    if (!deferred_expressions_.ready()) {
        load_expressions();
    }
    if (const auto* record = expression_ids_.find(expressions_, id, structure_generation_)) {
        return record;
    }
    return find_interned_constant(id);
}

const Statement* Hir::find_statement(const StatementId id) const noexcept
{
    return statement_ids_.find(statements_, id, structure_generation_);
}

const Process* Hir::find_process(const ProcessId id) const noexcept
{
    return process_ids_.find(processes_, id, structure_generation_);
}

const Instance* Hir::find_instance(const InstanceId id) const noexcept
{
    return instance_ids_.find(instances_, id, structure_generation_);
}

struct Hir::InternedConstants {
    std::mutex lock;
    std::deque<Expression> records;
    std::map<std::pair<ExpressionKind, std::string>, std::size_t> index;
};

namespace {
std::mutex interned_creation_lock;
}

ExpressionId Hir::intern_constant(
    const ExpressionKind kind, std::string text) const
{
    {
        const std::lock_guard guard { interned_creation_lock };
        if (!interned_) {
            interned_ = std::make_shared<InternedConstants>();
        }
    }
    const std::lock_guard guard { interned_->lock };
    auto key = std::pair { kind, std::move(text) };
    if (const auto found = interned_->index.find(key);
        found != interned_->index.end()) {
        return interned_->records[found->second].id;
    }
    Expression record;
    record.id = ExpressionId::from_index(static_cast<std::uint32_t>(
        interned_constant_base + interned_->records.size()));
    record.kind = kind;
    record.text = key.second;
    if (kind == ExpressionKind::string_literal) {
        record.decoded_string = key.second;
    }
    // A real value (IEEE 1800-2023 6.12): a decimal with a point or an
    // exponent, kept with its exact decimal digits as a source literal is.
    if (kind == ExpressionKind::integer_literal
        && key.second.find_first_of(".eE") != std::string::npos) {
        std::string digits;
        std::int64_t exponent { };
        bool fraction { };
        bool in_exponent { };
        std::string exponent_text;
        for (const char character : key.second) {
            if (in_exponent) {
                exponent_text += character;
            } else if (character == '.') {
                fraction = true;
            } else if (character == 'e' || character == 'E') {
                in_exponent = true;
            } else if (character != '+') {
                // A folded value keeps its sign: "-2.5" is -25e-1.
                digits += character;
                exponent -= fraction && character != '-' ? 1 : 0;
            }
        }
        if (!exponent_text.empty()) {
            exponent += std::stoll(exponent_text);
        }
        record.decimal_literal = DecimalLiteral {
            DecimalLiteralKind::real, digits, exponent, { } };
        record.scalar_kind = ScalarKind::real;
        record.signed_value = true;
    }
    record.signed_value |= kind == ExpressionKind::logic_literal
        && support::systemverilog_based_literal_signed(record.text);
    record.folded = true;
    interned_->index.emplace(std::move(key), interned_->records.size());
    interned_->records.push_back(std::move(record));
    return interned_->records.back().id;
}

const Expression* Hir::find_interned_constant(
    const ExpressionId id) const noexcept
{
    if (!id.valid() || id.value() < interned_constant_base || !interned_) {
        return nullptr;
    }
    const std::lock_guard guard { interned_->lock };
    const auto position = id.value() - interned_constant_base;
    return position < interned_->records.size()
        ? &interned_->records[position]
        : nullptr;
}
std::vector<Unit>& Hir::mutable_units() noexcept {
    note_mutation();
    return units_;
}
std::vector<Declaration>& Hir::mutable_declarations() noexcept {
    note_mutation();
    return declarations_;
}
std::vector<TypeDefinition>& Hir::mutable_types() noexcept {
    note_mutation();
    return types_;
}
std::vector<Expression>& Hir::mutable_expressions() {
    load_expressions();
    note_mutation();
    return expressions_;
}
std::vector<Statement>& Hir::mutable_statements() noexcept {
    note_mutation();
    return statements_;
}
std::vector<Process>& Hir::mutable_processes() noexcept {
    note_mutation();
    return processes_;
}
std::vector<ClassDeclaration>& Hir::mutable_classes() noexcept {
    note_mutation();
    return classes_;
}
std::vector<Instance>& Hir::mutable_instances() noexcept {
    note_mutation();
    return instances_;
}
std::vector<UdpDeclaration>& Hir::mutable_udps() noexcept {
    note_mutation();
    return udps_;
}
std::vector<DpiDeclaration>& Hir::mutable_dpi_declarations() noexcept {
    note_mutation();
    return dpi_declarations_;
}
std::vector<CovergroupInstance>& Hir::mutable_covergroup_instances() noexcept {
    note_mutation();
    return covergroup_instances_;
}

namespace {

// An integer type of predefined width is not a packed array, and a
// non-integral type is no packed element (IEEE 1800-2023 7.4.1).
bool packed_element_builtin(
    const support::SystemVerilogBuiltinType builtin) noexcept
{
    using Kind = support::SystemVerilogBuiltinType;
    return !(support::systemverilog_integer_atom(builtin)
        || support::systemverilog_real_family(builtin)
        || builtin == Kind::string || builtin == Kind::chandle
        || builtin == Kind::event);
}

} // namespace

std::optional<std::uint64_t> packed_dimensions_width(
    const std::vector<PackedRange>& dimensions)
{
    constexpr auto most = static_cast<std::uint64_t>(
                              std::numeric_limits<std::int64_t>::max())
        + 1U;
    std::uint64_t width { 1U };
    for (const auto& range : dimensions) {
        if (!range.left || !range.right) {
            return std::nullopt;
        }
        const auto distance = support::index_distance(*range.left, *range.right);
        if (distance >= most || width > most / (distance + 1U)) {
            return std::nullopt;
        }
        width *= distance + 1U;
    }
    return width;
}

bool names_type_only(const TypeReference& type)
{
    return !(type.value_form || type.packed_range
        || !type.packed_dimensions.empty() || type.executable_width
        || type.container_form || !type.class_identity.empty()
        || !type.target.target.valid());
}

namespace {

NamedPackedDimensions compose_over_named_shape(TypeReference& reference,
    const TypeReference* shape, TypeForm form);

// The shape `target` selects through typedef aliases, and its form.
std::pair<const TypeReference*, TypeForm> named_packed_shape(
    TypeId target, const std::function<const TypeDefinition*(TypeId)>& types)
{
    std::vector<TypeId> visited;
    while (target.valid()
        && std::ranges::find(visited, target) == visited.end()) {
        visited.push_back(target);
        const auto* definition = types(target);
        if (definition == nullptr
            || definition->form == TypeForm::type_parameter) {
            return { nullptr, TypeForm::type_parameter };
        }
        const auto& base = definition->base;
        if (!names_type_only(base)) {
            return { &base, base.value_form.value_or(definition->form) };
        }
        target = base.target.target;
    }
    return { nullptr, TypeForm::unresolved };
}

} // namespace

namespace {

// compose_over_named_shape over `shape`, itself composed first when it is
// packed dimensions over a named type not composed yet (`typedef e_t [1:0]
// pair_t; pair_t [2:0] x;` with pair_t's definition reached first through
// x): its elements are the composed shape's (IEEE 1800-2023 7.4.1,
// F-K-SV80).
NamedPackedDimensions compose_over_composed_shape(TypeReference& reference,
    const TypeReference* shape, TypeForm form,
    const std::function<const TypeDefinition*(TypeId)>& types,
    const std::size_t depth = 0U)
{
    TypeReference composed_shape;
    if (shape != nullptr && shape->packed_over_named_type) {
        if (depth >= 64U) {
            return NamedPackedDimensions::deferred;
        }
        composed_shape = *shape;
        const auto [inner, inner_form]
            = named_packed_shape(shape->target.target, types);
        const auto inner_result = compose_over_composed_shape(
            composed_shape, inner, inner_form, types, depth + 1U);
        if (inner_result != NamedPackedDimensions::composed) {
            return inner_result;
        }
        shape = &composed_shape;
        form = composed_shape.value_form.value_or(TypeForm::packed_integral);
    }
    return compose_over_named_shape(reference, shape, form);
}

} // namespace

NamedPackedDimensions compose_named_packed_dimensions(
    TypeReference& reference, const Hir& hir)
{
    const auto types = [&](const TypeId id) { return hir.find_type(id); };
    const auto [shape, form] = named_packed_shape(reference.target.target,
        types);
    return compose_over_composed_shape(reference, shape, form, types);
}

NamedPackedDimensions compose_packed_dimensions_over(
    TypeReference& reference, const TypeReference& bound,
    const std::function<const TypeDefinition*(TypeId)>& types)
{
    if (!names_type_only(bound)) {
        return compose_over_composed_shape(reference, &bound,
            bound.value_form.value_or(TypeForm::packed_integral), types);
    }
    const auto [shape, form] = named_packed_shape(bound.target.target, types);
    return compose_over_composed_shape(reference, shape, form, types);
}

namespace {

NamedPackedDimensions compose_over_named_shape(TypeReference& reference,
    const TypeReference* const shape, const TypeForm form)
{
    if (shape == nullptr || form == TypeForm::type_parameter
        || (form == TypeForm::unresolved && !shape->executable_width)) {
        return NamedPackedDimensions::deferred;
    }
    auto element = shape->packed_dimensions.empty() && shape->packed_range
        ? std::vector<PackedRange> { *shape->packed_range }
        : shape->packed_dimensions;
    const auto source = reference.packed_range
        ? reference.packed_range->source
        : reference.target.source;
    // An enumeration of an integer atom base has no declared range.
    if (element.empty() && form == TypeForm::enumeration
        && shape->executable_width && *shape->executable_width > 1U) {
        element.push_back({ static_cast<std::int64_t>(
                                *shape->executable_width - 1U),
            0, std::nullopt, std::nullopt, true, source });
    }
    const bool packed_element = !shape->container_form
        && shape->unpacked_dimensions.empty() && shape->class_identity.empty()
        && !shape->virtual_interface
        && (form == TypeForm::enumeration || form == TypeForm::packed_structure
            || form == TypeForm::packed_union
            || (form == TypeForm::packed_integral
                && packed_element_builtin(shape->builtin)
                && (!element.empty()
                    || shape->executable_width.value_or(1U) == 1U)));
    if (!packed_element || reference.packed_dimensions.empty()) {
        return NamedPackedDimensions::not_packed;
    }
    auto composed = reference.packed_dimensions;
    // Selecting an element keeps the element type's signedness, although the
    // array as a whole is unsigned.
    composed.back().element_signed = shape->signed_value;
    composed.insert(composed.end(), element.begin(), element.end());
    const auto width = packed_dimensions_width(composed);
    if (composed.size() == 1U) {
        reference.packed_range = composed.front();
        reference.packed_dimensions.clear();
    } else {
        // Otherwise packed_range keeps its expression over the named type.
        if (width) {
            reference.packed_range = PackedRange {
                static_cast<std::int64_t>(*width) - 1, 0, std::nullopt,
                std::nullopt, true, source };
        }
        reference.packed_dimensions = std::move(composed);
    }
    // An aggregate element keeps its members' type; any other element is
    // its bits (IEEE 1800-2023 7.4.1).
    const bool aggregate = form == TypeForm::packed_structure
        || form == TypeForm::packed_union;
    reference.value_form = aggregate ? form : TypeForm::packed_integral;
    reference.signed_value = false;
    reference.four_state = shape->four_state;
    // A composed array of bits names no type, so no later lookup of the
    // spelling composes it again.
    reference.composed_over = reference.target;
    reference.composed_over_components = reference.target_components;
    if (!aggregate) {
        reference.target.target = { };
        sv::set_builtin_type(reference,
            shape->four_state ? support::SystemVerilogBuiltinType::logic : support::SystemVerilogBuiltinType::bit);
        reference.named = false;
    } else if (shape->target.target.valid()) {
        reference.target.target = shape->target.target;
    }
    reference.executable_width = width;
    reference.packed_over_named_type = false;
    return NamedPackedDimensions::composed;
}

} // namespace

namespace {

// The record of a select or index chain over a name (`g[1].e`, `u[0].v`):
// the base name's components, each index on the component it follows,
// each selected member as a component. None for any other expression.
std::optional<HierarchicalName> hierarchical_chain(const Hir& hir,
    const std::unordered_map<std::uint32_t, std::size_t>& positions,
    const ExpressionId id)
{
    const auto found = positions.find(id.value());
    if (found == positions.end()) {
        return std::nullopt;
    }
    const auto& expression = hir.expressions()[found->second];
    if (expression.kind == ExpressionKind::name) {
        if (expression.hierarchical) {
            return expression.hierarchical;
        }
        if (!expression.referenced_name
            || !expression.referenced_name->symbol.valid()) {
            return std::nullopt;
        }
        HierarchicalName base;
        base.components.push_back({ *expression.referenced_name, { } });
        return base;
    }
    const auto member = [&](HierarchicalName& chain, std::string spelling) {
        Name name;
        name.symbol = support::systemverilog_symbol(spelling);
        name.spelling = std::move(spelling);
        name.source = expression.source;
        chain.components.push_back({ std::move(name), { } });
    };
    if (expression.kind == ExpressionKind::call
        && expression.marker == support::ExpressionMarker::sv_select
        && expression.operands.size() == 1U) {
        auto chain = hierarchical_chain(hir, positions, expression.operands[0]);
        if (chain) {
            member(*chain, expression.marker_argument);
        }
        return chain;
    }
    // A method call `r.f(...)`: the method's name after its receiver's.
    if (expression.kind == ExpressionKind::call && expression.text.starts_with('.')
        && !expression.operands.empty()) {
        if (!expression.hierarchical) {
            return std::nullopt;
        }
        auto chain = hierarchical_chain(hir, positions, expression.operands[0]);
        if (!chain) {
            return std::nullopt;
        }
        for (const auto& component : expression.hierarchical->components) {
            chain->components.push_back(component);
        }
        return chain;
    }
    // An index; `index.m` also selects member m of the element (the
    // parser's combined form).
    constexpr std::string_view indexed_member { "index." };
    if (expression.kind == ExpressionKind::index
        && expression.operands.size() == 2U
        && (expression.text.empty() || expression.text == "index"
            || expression.text.starts_with(indexed_member))) {
        auto chain = hierarchical_chain(hir, positions, expression.operands[0]);
        if (!chain) {
            return std::nullopt;
        }
        chain->components.back().indices.push_back(expression.operands[1]);
        if (expression.text.starts_with(indexed_member)) {
            // The members the parser recorded after the index; a member
            // path without them is no hierarchical name analysis records.
            if (!expression.hierarchical) {
                return std::nullopt;
            }
            for (const auto& component : expression.hierarchical->components) {
                chain->components.push_back(component);
            }
        }
        return chain;
    }
    return std::nullopt;
}

std::uint64_t scope_symbol_key(
    const ScopeId scope, const support::SymbolId symbol) noexcept
{
    return (static_cast<std::uint64_t>(scope.value()) << 32U) | symbol.index();
}

void index_generate_regions(const std::vector<GenerateRegion>& regions,
    std::unordered_map<std::uint32_t, ScopeId>& region_scopes)
{
    for (const auto& region : regions) {
        region_scopes.try_emplace(region.declaration.value(), region.scope);
        index_generate_regions(region.nested, region_scopes);
    }
}

} // namespace

bool index_selects_members(const Expression& expression)
{
    verify_index_members(expression, "index_selects_members");
    return expression.kind == ExpressionKind::index
        && !expression.index_members.empty();
}

std::string index_member_path(const Expression& expression)
{
    verify_index_members(expression, "index_member_path");
    std::string path;
    for (const auto& member : expression.index_members) {
        if (!path.empty()) {
            path += '.';
        }
        path += member.name.spelling;
    }
    return path;
}

void verify_index_members(const Expression& expression, const char* const site)
{
    if (!lookup_verify_enabled() || expression.kind != ExpressionKind::index) {
        return;
    }
    constexpr std::string_view prefix { "index." };
    std::vector<std::string_view> spelled;
    if (expression.text.starts_with(prefix)) {
        for (std::string_view rest = std::string_view { expression.text }
                 .substr(prefix.size());
             ;) {
            const auto separator = rest.find('.');
            spelled.push_back(rest.substr(0U, separator));
            if (separator == std::string_view::npos) {
                break;
            }
            rest.remove_prefix(separator + 1U);
        }
    }
    const bool same = std::ranges::equal(spelled, expression.index_members,
        std::ranges::equal_to { }, { },
        [](const HierarchicalComponent& member) {
            return std::string_view { member.name.spelling };
        });
    if (!same) {
        std::fprintf(stderr, "%s: index '%s' has %zu recorded members\n",
            site, expression.text.c_str(), expression.index_members.size());
        lookup_mismatch(site);
    }
}

void bind_hierarchical_names(Hir& hir, const Model& model)
{
    std::unordered_map<std::uint32_t, std::size_t> positions;
    positions.reserve(hir.expressions().size());
    for (std::size_t index { }; index < hir.expressions().size(); ++index) {
        positions.emplace(hir.expressions()[index].id.value(), index);
    }
    // The chains of selects over names, recorded on the select that ends
    // with a member.
    std::vector<std::pair<std::size_t, HierarchicalName>> chains;
    for (std::size_t index { }; index < hir.expressions().size(); ++index) {
        const auto& expression = hir.expressions()[index];
        const bool selects_member
            = (expression.kind == ExpressionKind::call
                  && expression.marker == support::ExpressionMarker::sv_select)
            || (expression.kind == ExpressionKind::index
                && expression.text.starts_with("index."))
            || (expression.kind == ExpressionKind::call
                && expression.text.starts_with('.')
                && expression.hierarchical);
        if (!selects_member) {
            continue;
        }
        if (auto chain = hierarchical_chain(hir, positions, expression.id);
            chain && chain->components.size() >= 2U) {
            chains.emplace_back(index, std::move(*chain));
        }
    }
    // An index's member list (from the parser) is no name on its own: only
    // the chain it ends stays, and the index keeps its members.
    for (auto& expression : hir.mutable_expressions()) {
        if (expression.kind == ExpressionKind::index
            && expression.text.starts_with("index.")
            && expression.hierarchical) {
            expression.index_members
                = std::move(expression.hierarchical->components);
        }
        if (expression.kind == ExpressionKind::index
            || (expression.kind == ExpressionKind::call
                && expression.text.starts_with('.'))) {
            expression.hierarchical.reset();
        }
    }
    for (auto& [index, chain] : chains) {
        hir.mutable_expressions()[index].hierarchical = std::move(chain);
    }
    // A simple name, or indices over one (`bus`, `bus[1][2]`), that may
    // name an instance or an interface port as a whole (23.6, 25.5): bound
    // below as the first component of a dotted name is, and kept only when
    // it names one (gate BE H3). A name analysis bound to another
    // declaration names no instance.
    std::vector<std::size_t> single;
    std::vector<std::pair<std::size_t, HierarchicalName>> singles;
    const auto names_instance_candidate = [&](const Expression& name) {
        if (name.kind != ExpressionKind::name || name.hierarchical
            || !name.referenced_name || !name.referenced_name->symbol.valid()
            || name.referenced_name->class_scoped) {
            return false;
        }
        if (!name.referenced_name->selected) {
            return true;
        }
        const auto* const declaration
            = hir.find_declaration(*name.referenced_name->selected);
        return declaration != nullptr
            && declaration->form == DeclarationForm::port
            && !declaration->interface_type.empty();
    };
    for (std::size_t index { }; index < hir.expressions().size(); ++index) {
        const auto& expression = hir.expressions()[index];
        if (expression.hierarchical) {
            continue;
        }
        const auto* base = &expression;
        while (base->kind == ExpressionKind::index && base->operands.size() == 2U
            && (base->text.empty() || base->text == "index")) {
            const auto found = positions.find(base->operands[0].value());
            if (found == positions.end()) {
                base = nullptr;
                break;
            }
            base = &hir.expressions()[found->second];
        }
        if (base == nullptr || !names_instance_candidate(*base)) {
            continue;
        }
        if (auto chain = hierarchical_chain(hir, positions, expression.id);
            chain && chain->components.size() == 1U) {
            singles.emplace_back(index, std::move(*chain));
        }
    }
    // Assigned after the scan: a name's own record must not hide it as the
    // base of an index over it (`link` in `link[0]`), whichever comes first.
    for (auto& [index, chain] : singles) {
        hir.mutable_expressions()[index].hierarchical = std::move(chain);
        single.push_back(index);
    }
    bool any { };
    for (const auto& expression : hir.expressions()) {
        any = any || expression.hierarchical.has_value();
    }
    if (!any) {
        return;
    }
    // The names each scope declares (13.3, 23.6, 27.6).
    std::unordered_map<std::uint64_t, std::vector<std::size_t>> declarations;
    for (std::size_t index { }; index < hir.declarations().size(); ++index) {
        const auto& declaration = hir.declarations()[index];
        if (declaration.symbol.valid()) {
            declarations[scope_symbol_key(declaration.scope, declaration.symbol)]
                .push_back(index);
        }
    }
    std::unordered_map<std::uint64_t, InstanceId> instances;
    for (const auto& instance : hir.instances()) {
        if (!instance.anonymous && !instance.name.empty()) {
            instances.try_emplace(scope_symbol_key(instance.scope,
                                      support::systemverilog_symbol(instance.name)),
                instance.id);
        }
    }
    // Each named scope by its nearest named enclosing scope: unnamed
    // blocks and processes add no level to a hierarchical name (9.3.5).
    std::unordered_map<std::uint32_t, const Scope*> scopes_by_id;
    for (const auto& scope : model.scopes()) {
        scopes_by_id.emplace(scope.id.value(), &scope);
    }
    // An unnamed scope that declares items hides the named blocks within
    // it (9.3.5).
    std::unordered_set<std::uint32_t> declaring;
    for (const auto& declaration : model.declarations()) {
        declaring.insert(declaration.scope.value());
    }
    std::unordered_map<std::uint64_t, ScopeId> child_scopes;
    for (const auto& scope : model.scopes()) {
        if (scope.role != ScopeRole::named || scope.name.empty()) {
            continue;
        }
        auto parent = scope.parent;
        while (parent) {
            const auto found = scopes_by_id.find(parent->value());
            if (found == scopes_by_id.end()
                || (found->second->role != ScopeRole::named
                    && declaring.contains(parent->value()))) {
                parent.reset();
            } else if (found->second->role != ScopeRole::named) {
                parent = found->second->parent;
                continue;
            }
            break;
        }
        if (parent) {
            child_scopes.try_emplace(scope_symbol_key(*parent,
                                         support::systemverilog_symbol(scope.name)),
                scope.id);
        }
    }
    std::unordered_map<std::uint32_t, ScopeId> region_scopes;
    for (const auto& unit : hir.units()) {
        index_generate_regions(unit.generates, region_scopes);
    }
    // The clocking blocks each unit and generate block declares (14.3).
    std::unordered_set<std::uint64_t> clocking_blocks;
    const auto add_clocking = [&](const ScopeId scope,
                                  const std::vector<ClockingBlock>& blocks) {
        for (const auto& block : blocks) {
            if (!block.name.empty()) {
                clocking_blocks.insert(scope_symbol_key(
                    scope, support::systemverilog_symbol(block.name)));
            }
        }
    };
    const auto add_region_clocking
        = [&](const auto& self, const std::vector<GenerateRegion>& regions)
        -> void {
        for (const auto& region : regions) {
            add_clocking(region.scope, region.clocking_blocks);
            self(self, region.nested);
        }
    };
    for (const auto& unit : hir.units()) {
        add_clocking(unit.scope, unit.clocking_blocks);
        add_region_clocking(add_region_clocking, unit.generates);
    }
    constexpr std::string_view root { "$root" };
    for (auto& expression : hir.mutable_expressions()) {
        if (!expression.hierarchical) {
            continue;
        }
        auto& name = *expression.hierarchical;
        name.start = HierarchicalStart::upward;
        if (name.components.front().name.spelling == root) {
            name.components.erase(name.components.begin());
            name.start = HierarchicalStart::root;
            if (name.components.empty()) {
                expression.hierarchical.reset();
            }
            continue;
        }
        // `this.m` and `super.m` select class members (8.11, 8.15).
        if (const auto& first = name.components.front().name.spelling;
            support::systemverilog_running_object(first)) {
            expression.item_member = std::move(*expression.hierarchical);
            expression.item_member->declaration = DeclarationId { };
            expression.hierarchical.reset();
            expression.member_select = true;
            continue;
        }
        const auto symbol = name.components.front().name.symbol;
        bool member_select { };
        // The item a member select selects from (gate BE H6).
        DeclarationId item;
        // The first component from the reference's scope outward (23.8):
        // a declaration, an instance, a named scope of an enclosing scope.
        for (std::optional<ScopeId> scope = expression.scope;
             scope && scope->value() < model.scopes().size()
             && name.start == HierarchicalStart::upward && !member_select;
             scope = model.scopes()[scope->value()].parent) {
            const auto key = scope_symbol_key(*scope, symbol);
            if (const auto found = declarations.find(key);
                found != declarations.end()) {
                const auto& declaration = hir.declarations()[found->second.front()];
                if (declaration.form == DeclarationForm::generated) {
                    name.start = HierarchicalStart::generate_block;
                    name.declaration = declaration.id;
                    if (const auto region
                        = region_scopes.find(declaration.id.value());
                        region != region_scopes.end()) {
                        name.scope = region->second;
                    }
                } else if ((declaration.form == DeclarationForm::task
                               || declaration.form == DeclarationForm::function)
                    && declaration.nested_scope) {
                    name.start = HierarchicalStart::scope;
                    name.declaration = declaration.id;
                    name.scope = *declaration.nested_scope;
                } else if (declaration.form == DeclarationForm::port
                    && !declaration.interface_type.empty()) {
                    name.start = HierarchicalStart::interface_port;
                    name.declaration = declaration.id;
                } else if (declaration.type
                    && declaration.type->virtual_interface
                    && name.components.front().indices.empty()) {
                    name.start = HierarchicalStart::virtual_interface;
                    name.declaration = declaration.id;
                } else if (declaration.form == DeclarationForm::variable
                    || declaration.form == DeclarationForm::net
                    || declaration.form == DeclarationForm::port) {
                    // A data object of the scope: `s.f` selects its member
                    // (7.2, 8.4), not a hierarchical name; the record names
                    // the object so elaboration reads its storage, not the
                    // name's text.
                    name.start = HierarchicalStart::data_object;
                    name.declaration = declaration.id;
                } else {
                    // A type, parameter or other item of the scope.
                    member_select = true;
                    item = declaration.id;
                }
                continue;
            }
            if (const auto found = instances.find(key); found != instances.end()) {
                name.start = HierarchicalStart::instance;
                name.instance = found->second;
                continue;
            }
            if (const auto found = child_scopes.find(key);
                found != child_scopes.end()) {
                name.start = HierarchicalStart::scope;
                name.scope = found->second;
                continue;
            }
            if (clocking_blocks.contains(key)) {
                name.start = HierarchicalStart::clocking_block;
                name.scope = *scope;
            }
        }
        if (member_select) {
            expression.item_member = std::move(*expression.hierarchical);
            expression.item_member->declaration = item;
            expression.hierarchical.reset();
            expression.member_select = true;
        }
    }
    for (const auto index : single) {
        auto& expression = hir.mutable_expressions()[index];
        if (expression.hierarchical
            && expression.hierarchical->start != HierarchicalStart::instance
            && expression.hierarchical->start
                != HierarchicalStart::interface_port) {
            expression.hierarchical.reset();
        }
    }
}

const TypeReference& named_class_type(const Hir& hir, const TypeReference& reference)
{
    if (reference.class_identity.empty() || !reference.class_owner.empty()
        || !reference.class_specialization.empty() || !reference.target.target.valid()) {
        return reference;
    }
    const auto* definition = hir.find_type(reference.target.target);
    const auto* declaration = definition != nullptr
        ? hir.find_declaration(definition->declaration) : nullptr;
    if (declaration == nullptr || declaration->form != DeclarationForm::typedef_declaration
        || !definition->members.empty()
        || definition->base.value_form != TypeForm::class_handle
        || definition->base.class_identity != reference.class_identity
        || &definition->base == &reference) {
        return reference;
    }
    return named_class_type(hir, definition->base);
}

const std::vector<ActualAssociation>& relation_class_actuals(
    const Hir& hir, const ClassRelation& relation)
{
    if (relation.named_type) {
        const auto& named = named_class_type(hir, *relation.named_type);
        if (&named != &*relation.named_type) {
            return named.interface_parameter_actuals;
        }
    }
    return relation.actuals;
}

TypeReference relation_class_type(const Hir& hir, const ClassRelation& relation)
{
    TypeReference named;
    named.class_identity = relation.declaration_identity;
    named.interface_parameter_actuals = relation_class_actuals(hir, relation);
    return named;
}

const TypeReference& owner_class_type(const Hir& hir, const TypeReference& owner)
{
    // Only an owner the selection wrote through a typedef names one.
    return owner.through_typedef ? named_class_type(hir, owner) : owner;
}

bool selected_from_class(const TypeReference& owner)
{
    return owner.class_identity.empty() && owner.target.target.valid();
}

bool bare_class_name(const TypeReference& qualifier)
{
    return !qualifier.class_identity.empty() && !qualifier.target.target.valid()
        && qualifier.interface_parameter_actuals.empty()
        && qualifier.class_specialization.empty() && !qualifier.default_specialization;
}

const TypeReference* class_owner_type(const Hir& hir, const Expression& expression)
{
    return expression.class_owner.empty()
        ? nullptr : &owner_class_type(hir, expression.class_owner.front());
}

void intern_names(Hir& hir)
{
    intern_names_in(hir.mutable_units());
    intern_names_in(hir.mutable_declarations());
    intern_names_in(hir.mutable_types());
    intern_names_in(hir.mutable_expressions());
    intern_names_in(hir.mutable_statements());
    intern_names_in(hir.mutable_processes());
    intern_names_in(hir.mutable_classes());
    intern_names_in(hir.mutable_instances());
    intern_names_in(hir.mutable_udps());
    intern_names_in(hir.mutable_dpi_declarations());
    intern_names_in(hir.mutable_covergroup_instances());
}

std::int64_t fit_integral_to_type(
    const std::int64_t value, const TypeReference& type) noexcept
{
    if (!type.executable_width || *type.executable_width == 0U
        || *type.executable_width >= 64U
        || support::systemverilog_real_family(type.builtin)) {
        return value;
    }
    const auto width = static_cast<unsigned>(*type.executable_width);
    const auto mask = (std::uint64_t { 1 } << width) - 1U;
    auto bits = static_cast<std::uint64_t>(value) & mask;
    if (type.signed_value && ((bits >> (width - 1U)) & 1U) != 0U) {
        bits |= ~mask;
    }
    return static_cast<std::int64_t>(bits);
}

} // namespace fsim::semantic::sv
