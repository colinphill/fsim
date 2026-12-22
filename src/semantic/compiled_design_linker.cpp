// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis_stamp.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "compiled_design_linker_append.hpp"

#include "fsim/semantic/compiled_design_normalization.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/ctype_whitespace.hpp"
#include "fsim/support/sort_unique.hpp"
#include "fsim/support/trace.hpp"
#include "fsim/support/design_library.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include "compiled_design_linker_classes.hpp"

#include <boost/pfr/core.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::semantic {
namespace {

using support::same_vhdl_identifier;

using support::normalized_library;

struct Relocation {
    std::uint32_t source_file { };
    std::uint32_t expansion { };
    std::uint32_t source_span { };
    std::uint32_t origin { };
    std::uint32_t unit { };
    std::uint32_t scope { };
    std::uint32_t declaration { };
    std::uint32_t type { };
    std::uint32_t value { };
    std::uint32_t expression { };
    std::uint32_t statement { };
    std::uint32_t instance { };
    std::uint32_t process { };
};

inline constexpr auto kRemovedId
    = std::numeric_limits<std::uint32_t>::max();

struct Projection {
    std::vector<std::uint32_t> source_file;
    std::vector<std::uint32_t> expansion;
    std::vector<std::uint32_t> source_span;
    std::vector<std::uint32_t> origin;
    std::vector<std::uint32_t> unit;
    std::vector<std::uint32_t> scope;
    std::vector<std::uint32_t> declaration;
    std::vector<std::uint32_t> type;
    std::vector<std::uint32_t> value;
    std::vector<std::uint32_t> expression;
    std::vector<std::uint32_t> statement;
    std::vector<std::uint32_t> instance;
    std::vector<std::uint32_t> process;
};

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

template <typename T>
struct IsId : std::false_type { };

template <typename Tag>
struct IsId<Id<Tag>> : std::true_type {
    using tag_type = Tag;
};

template <typename Tag>
const std::vector<std::uint32_t>& mapping_for(
    const Projection& projection)
{
    if constexpr (std::same_as<Tag, SourceFileTag>) {
        return projection.source_file;
    } else if constexpr (std::same_as<Tag, ExpansionTag>) {
        return projection.expansion;
    } else if constexpr (std::same_as<Tag, SourceSpanTag>) {
        return projection.source_span;
    } else if constexpr (std::same_as<Tag, OriginTag>) {
        return projection.origin;
    } else if constexpr (std::same_as<Tag, UnitTag>) {
        return projection.unit;
    } else if constexpr (std::same_as<Tag, ScopeTag>) {
        return projection.scope;
    } else if constexpr (std::same_as<Tag, DeclarationTag>) {
        return projection.declaration;
    } else if constexpr (std::same_as<Tag, TypeTag>) {
        return projection.type;
    } else if constexpr (std::same_as<Tag, ValueTag>) {
        return projection.value;
    } else if constexpr (std::same_as<Tag, ExpressionTag>) {
        return projection.expression;
    } else if constexpr (std::same_as<Tag, StatementTag>) {
        return projection.statement;
    } else if constexpr (std::same_as<Tag, InstanceTag>) {
        return projection.instance;
    } else {
        static_assert(std::same_as<Tag, ProcessTag>);
        return projection.process;
    }
}

template <typename Tag>
bool retained(const Id<Tag> id, const Projection& projection)
{
    if (!id.valid()) {
        return false;
    }
    const auto& mapping = mapping_for<Tag>(projection);
    return id.value() < mapping.size()
        && mapping[id.value()] != kRemovedId;
}

template <typename Value>
void project(Value& value, const Projection& projection);

template <typename Tag>
void project(Id<Tag>& id, const Projection& projection)
{
    if (!retained(id, projection)) {
        id = { };
        return;
    }
    id = Id<Tag>::from_index(mapping_for<Tag>(projection)[id.value()]);
}

template <typename Value>
void project(Value& value, const Projection& projection)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::same_as<Type, std::string>
        || std::same_as<Type, std::filesystem::path>) {
        return;
    } else if constexpr (IsVector<Type>::value) {
        for (auto& item : value) {
            project(item, projection);
        }
        if constexpr (IsId<typename Type::value_type>::value) {
            std::erase_if(value,
                [](const auto id) { return !id.valid(); });
        }
    } else if constexpr (IsOptional<Type>::value) {
        if (value) {
            project(*value, projection);
            if constexpr (IsId<typename Type::value_type>::value) {
                if (!value->valid()) {
                    value.reset();
                }
            }
        }
    } else if constexpr (IsPair<Type>::value) {
        project(value.first, projection);
        project(value.second, projection);
    } else if constexpr (IsSharedPtr<Type>::value) {
        // The pointee may be shared: project a copy of it.
        if (value) {
            auto copy = std::make_shared<
                std::remove_const_t<typename Type::element_type>>(*value);
            project(*copy, projection);
            value = std::move(copy);
        }
    } else if constexpr (std::same_as<Type, vhdl::Name>) {
        // A selection into a unit the projection leaves out is dropped; the
        // name's stored result is then no longer complete (gate BD D6').
        const bool had_selected = value.selected.has_value();
        const auto overloads = value.overloads.size();
        boost::pfr::for_each_field(
            value, [&](auto& field) { project(field, projection); });
        if (value.selected.has_value() != had_selected
            || value.overloads.size() != overloads) {
            value.analyzed = false;
        }
    } else if constexpr (std::is_aggregate_v<Type>) {
        boost::pfr::for_each_field(
            value, [&](auto& field) { project(field, projection); });
    }
}

// Calls `visit(slot)` for each type slot of a SystemVerilog HIR record, in
// one fixed order: each TypeId field and each optional TypeId field (engaged
// or not), reached through the same members `project` walks. An element of
// a TypeId vector is no slot (a projection erases the dropped ones, so its
// position does not survive). The order is that of the record's fields, so
// the n-th slot of a record before its projection is the n-th slot of the
// record after it, after relocation and after an artifact round trip
// (gate BD2 K3: cross-object type targets are restored by this position).
template <typename Value, typename Visit>
void visit_type_slots(Value& value, Visit& visit)
{
    using Type = std::remove_cvref_t<Value>;
    constexpr bool constant = std::is_const_v<std::remove_reference_t<Value>>;
    if constexpr (std::same_as<Type, TypeId>) {
        visit(value);
    } else if constexpr (IsId<Type>::value || std::is_arithmetic_v<Type>
        || std::is_enum_v<Type> || std::same_as<Type, std::string>
        || std::same_as<Type, std::filesystem::path>) {
        return;
    } else if constexpr (IsVector<Type>::value) {
        if constexpr (!IsId<typename Type::value_type>::value) {
            for (auto& item : value) {
                visit_type_slots(item, visit);
            }
        }
    } else if constexpr (IsOptional<Type>::value) {
        using Element = typename Type::value_type;
        if constexpr (std::same_as<Element, TypeId>) {
            visit(value);
        } else if constexpr (!IsId<Element>::value) {
            if (value) {
                visit_type_slots(*value, visit);
            }
        }
    } else if constexpr (IsPair<Type>::value) {
        visit_type_slots(value.first, visit);
        visit_type_slots(value.second, visit);
    } else if constexpr (IsSharedPtr<Type>::value) {
        if (value) {
            if constexpr (constant) {
                const auto& pointee = *value;
                visit_type_slots(pointee, visit);
            } else {
                // The pointee may be shared: visit a copy of it.
                auto copy = std::make_shared<
                    std::remove_const_t<typename Type::element_type>>(*value);
                visit_type_slots(*copy, visit);
                value = std::move(copy);
            }
        }
    } else if constexpr (std::is_aggregate_v<Type>) {
        boost::pfr::for_each_field(
            value, [&](auto& field) { visit_type_slots(field, visit); });
    }
}

template <typename Tag>
std::uint32_t offset_for(const Relocation& relocation)
{
    if constexpr (std::same_as<Tag, SourceFileTag>) {
        return relocation.source_file;
    } else if constexpr (std::same_as<Tag, ExpansionTag>) {
        return relocation.expansion;
    } else if constexpr (std::same_as<Tag, SourceSpanTag>) {
        return relocation.source_span;
    } else if constexpr (std::same_as<Tag, OriginTag>) {
        return relocation.origin;
    } else if constexpr (std::same_as<Tag, UnitTag>) {
        return relocation.unit;
    } else if constexpr (std::same_as<Tag, ScopeTag>) {
        return relocation.scope;
    } else if constexpr (std::same_as<Tag, DeclarationTag>) {
        return relocation.declaration;
    } else if constexpr (std::same_as<Tag, TypeTag>) {
        return relocation.type;
    } else if constexpr (std::same_as<Tag, ValueTag>) {
        return relocation.value;
    } else if constexpr (std::same_as<Tag, ExpressionTag>) {
        return relocation.expression;
    } else if constexpr (std::same_as<Tag, StatementTag>) {
        return relocation.statement;
    } else if constexpr (std::same_as<Tag, InstanceTag>) {
        return relocation.instance;
    } else if constexpr (std::same_as<Tag, ProcessTag>) {
        return relocation.process;
    } else {
        return 0;
    }
}

template <typename Value>
void relocate(Value& value, const Relocation& relocation);

template <typename Tag>
void relocate(Id<Tag>& id, const Relocation& relocation)
{
    if (!id.valid()) {
        return;
    }
    id = Id<Tag>::from_index(id.value() + offset_for<Tag>(relocation));
}

template <typename Value>
void relocate(Value& value, const Relocation& relocation)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::same_as<Type, std::string>
        || std::same_as<Type, std::filesystem::path>) {
        return;
    } else if constexpr (IsVector<Type>::value) {
        for (auto& item : value) {
            relocate(item, relocation);
        }
    } else if constexpr (IsOptional<Type>::value) {
        if (value) {
            relocate(*value, relocation);
        }
    } else if constexpr (IsPair<Type>::value) {
        relocate(value.first, relocation);
        relocate(value.second, relocation);
    } else if constexpr (IsSharedPtr<Type>::value) {
        // The pointee may be shared: relocate a copy of it.
        if (value) {
            auto copy = std::make_shared<
                std::remove_const_t<typename Type::element_type>>(*value);
            relocate(*copy, relocation);
            value = std::move(copy);
        }
    } else if constexpr (std::is_aggregate_v<Type>) {
        boost::pfr::for_each_field(
            value, [&](auto& field) { relocate(field, relocation); });
    }
}

struct IdLimits {
    std::size_t source_file { };
    std::size_t expansion { };
    std::size_t source_span { };
    std::size_t origin { };
    std::size_t unit { };
    std::size_t scope { };
    std::size_t declaration { };
    std::size_t type { };
    std::size_t value { };
    std::size_t expression { };
    std::size_t statement { };
    std::size_t instance { };
    std::size_t process { };
};

IdLimits id_limits(const Model& model)
{
    return {
        model.source_files().size(),
        model.expansions().size(),
        model.source_spans().size(),
        model.origins().size(),
        model.units().size(),
        model.scopes().size(),
        model.declarations().size(),
        model.types().size(),
        model.values().size(),
        model.expression_identities().size(),
        model.statement_identities().size(),
        model.instances().size(),
        model.process_identities().size(),
    };
}

template <typename Tag>
std::size_t limit_for(const IdLimits& limits)
{
    if constexpr (std::same_as<Tag, SourceFileTag>) {
        return limits.source_file;
    } else if constexpr (std::same_as<Tag, ExpansionTag>) {
        return limits.expansion;
    } else if constexpr (std::same_as<Tag, SourceSpanTag>) {
        return limits.source_span;
    } else if constexpr (std::same_as<Tag, OriginTag>) {
        return limits.origin;
    } else if constexpr (std::same_as<Tag, UnitTag>) {
        return limits.unit;
    } else if constexpr (std::same_as<Tag, ScopeTag>) {
        return limits.scope;
    } else if constexpr (std::same_as<Tag, DeclarationTag>) {
        return limits.declaration;
    } else if constexpr (std::same_as<Tag, TypeTag>) {
        return limits.type;
    } else if constexpr (std::same_as<Tag, ValueTag>) {
        return limits.value;
    } else if constexpr (std::same_as<Tag, ExpressionTag>) {
        return limits.expression;
    } else if constexpr (std::same_as<Tag, StatementTag>) {
        return limits.statement;
    } else if constexpr (std::same_as<Tag, InstanceTag>) {
        return limits.instance;
    } else if constexpr (std::same_as<Tag, ProcessTag>) {
        return limits.process;
    } else {
        return std::numeric_limits<std::size_t>::max();
    }
}

template <typename Value>
bool ids_in_range(const Value& value, const IdLimits& limits);

template <typename Tag>
bool ids_in_range(const Id<Tag> id, const IdLimits& limits)
{
    return !id.valid() || id.value() < limit_for<Tag>(limits);
}

template <typename Value>
bool ids_in_range(const Value& value, const IdLimits& limits)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (requires { value.generated_text; }) {
        if (!sv::generated_text_kind_valid(value.generated_text)) {
            return false;
        }
    }
    if constexpr (requires { value.output_generated_text; }) {
        if (!sv::generated_text_kind_valid(value.output_generated_text)) {
            return false;
        }
    }
    if constexpr (std::same_as<Type, sv::SourceToken>) {
        return value.source.valid()
            && value.source.value() < limits.source_span;
    } else if constexpr (std::same_as<Type, sv::GeneratedTextKind>) {
        return sv::generated_text_kind_valid(value);
    } else if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::same_as<Type, std::string>
        || std::same_as<Type, std::filesystem::path>) {
        return true;
    } else if constexpr (IsVector<Type>::value) {
        return std::ranges::all_of(value,
            [&](const auto& item) { return ids_in_range(item, limits); });
    } else if constexpr (IsOptional<Type>::value) {
        return !value || ids_in_range(*value, limits);
    } else if constexpr (IsPair<Type>::value) {
        return ids_in_range(value.first, limits)
            && ids_in_range(value.second, limits);
    } else if constexpr (IsSharedPtr<Type>::value) {
        return !value || ids_in_range(*value, limits);
    } else if constexpr (std::is_aggregate_v<Type>) {
        bool valid = true;
        boost::pfr::for_each_field(value, [&](const auto& field) {
            valid = valid && ids_in_range(field, limits);
        });
        return valid;
    } else {
        return true;
    }
}

template <typename Record, typename Identity, typename Predicate>
bool valid_identity_records(const std::vector<Record>& records,
    const std::vector<Identity>& identities,
    std::set<std::uint32_t>& claimed, Predicate predicate,
    const std::string_view record_kind, std::string& error)
{
    for (const auto& record : records) {
        if (!record.id.valid()) {
            error = std::string { record_kind } + " has an invalid ID";
            return false;
        }
        if (record.id.value() >= identities.size()) {
            error = std::string { record_kind } + " ID "
                + std::to_string(record.id.value())
                + " has no semantic identity";
            return false;
        }
        if (!claimed.insert(record.id.value()).second) {
            error = std::string { record_kind } + " ID "
                + std::to_string(record.id.value())
                + " is claimed by multiple HIR records";
            return false;
        }
        if (!predicate(record, identities[record.id.value()])) {
            const auto& identity = identities[record.id.value()];
            error = std::string { record_kind } + " ID "
                + std::to_string(record.id.value())
                + " does not match its semantic identity (source "
                + std::to_string(record.source.value()) + " versus "
                + std::to_string(identity.source.value()) + ", origin "
                + std::to_string(record.origin.value()) + " versus "
                + std::to_string(identity.origin.value());
            if constexpr (requires { record.scope; identity.scope; }) {
                error += ", scope " + std::to_string(record.scope.value())
                    + " versus " + std::to_string(identity.scope.value());
            }
            error += ')';
            return false;
        }
    }
    return true;
}

template <typename Identity>
bool complete_identity_records(const std::vector<Identity>& identities,
    const std::set<std::uint32_t>& claimed, const Model& semantics,
    const std::string_view identity_kind, std::string& error)
{
    for (const auto& identity : identities) {
        if (!identity.scope.valid()
            || identity.scope.value() >= semantics.scopes().size()) {
            error = std::string { identity_kind }
                + " has an invalid semantic scope";
            return false;
        }
        const auto unit = semantics.scopes()[identity.scope.value()].unit;
        if (!unit.valid() || unit.value() >= semantics.units().size()) {
            error = std::string { identity_kind }
                + " has an invalid semantic unit owner";
            return false;
        }
        if (semantics.units()[unit.value()].language == Language::systemc) {
            continue;
        }
        if (!claimed.contains(identity.id.value())) {
            error = std::string { identity_kind } + " ID "
                + std::to_string(identity.id.value())
                + " has no SystemVerilog or VHDL HIR record";
            return false;
        }
    }
    return true;
}

template <typename Value>
bool validate_ids_in_range(const Value& value, const IdLimits& limits,
    const std::string_view record_kind, std::string& error)
{
    if (ids_in_range(value, limits)) {
        return true;
    }
    error = std::string { record_kind }
        + " contains an out-of-range semantic ID";
    return false;
}

bool equivalent_origins(const Model& model, OriginId left, OriginId right)
{
    while (left != right) {
        if (!left.valid() || !right.valid()
            || left.value() >= model.origins().size()
            || right.value() >= model.origins().size()) {
            return false;
        }
        const auto& left_origin = model.origins()[left.value()];
        const auto& right_origin = model.origins()[right.value()];
        if (left_origin.kind != right_origin.kind
            || left_origin.source != right_origin.source
            || left_origin.detail != right_origin.detail
            || left_origin.parent.has_value()
                != right_origin.parent.has_value()) {
            return false;
        }
        if (!left_origin.parent) {
            return true;
        }
        left = *left_origin.parent;
        right = *right_origin.parent;
    }
    return true;
}

std::string structural_hir_error(const CompiledDesign& design)
{
    if (const auto error = vhdl_instance_ownership_error(design);
        !error.empty()) {
        return error;
    }
    if (!design.valid()) {
        return "semantic model or language HIR is invalid";
    }
    const auto limits = id_limits(design.semantics);
    std::string error;
    if (!validate_ids_in_range(design.systemverilog_hir.units(), limits,
            "SystemVerilog unit HIR", error)
        || !validate_ids_in_range(
            design.systemverilog_hir.declarations(), limits,
            "SystemVerilog declaration HIR", error)
        || !validate_ids_in_range(design.systemverilog_hir.types(), limits,
            "SystemVerilog type HIR", error)
        || !validate_ids_in_range(
            design.systemverilog_hir.expressions(), limits,
            "SystemVerilog expression HIR", error)
        || !validate_ids_in_range(
            design.systemverilog_hir.statements(), limits,
            "SystemVerilog statement HIR", error)
        || !validate_ids_in_range(
            design.systemverilog_hir.processes(), limits,
            "SystemVerilog process HIR", error)
        || !validate_ids_in_range(design.systemverilog_hir.classes(), limits,
            "SystemVerilog class HIR", error)
        || !validate_ids_in_range(
            design.systemverilog_hir.instances(), limits,
            "SystemVerilog instance HIR", error)
        || !validate_ids_in_range(design.systemverilog_hir.udps(), limits,
            "SystemVerilog UDP HIR", error)
        || !validate_ids_in_range(
            design.systemverilog_hir.dpi_declarations(), limits,
            "SystemVerilog DPI HIR", error)
        || !validate_ids_in_range(
            design.systemverilog_hir.covergroup_instances(), limits,
            "SystemVerilog covergroup-instance HIR", error)
        || !validate_ids_in_range(design.vhdl_hir.units(), limits,
            "VHDL unit HIR", error)
        || !validate_ids_in_range(design.vhdl_hir.declarations(), limits,
            "VHDL declaration HIR", error)
        || !validate_ids_in_range(design.vhdl_hir.types(), limits,
            "VHDL type HIR", error)
        || !validate_ids_in_range(design.vhdl_hir.overload_sets(), limits,
            "VHDL overload-set HIR", error)
        || !validate_ids_in_range(design.vhdl_hir.expressions(), limits,
            "VHDL expression HIR", error)
        || !validate_ids_in_range(design.vhdl_hir.statements(), limits,
            "VHDL statement HIR", error)
        || !validate_ids_in_range(design.vhdl_hir.processes(), limits,
            "VHDL process HIR", error)
        || !validate_ids_in_range(design.vhdl_hir.instances(), limits,
            "VHDL instance HIR", error)) {
        return error;
    }
    std::set<std::uint32_t> declarations;
    std::set<std::uint32_t> types;
    std::set<std::uint32_t> expressions;
    std::set<std::uint32_t> statements;
    std::set<std::uint32_t> processes;
    std::set<std::uint32_t> instances;
    const auto declaration_matches = [&](const auto& record,
                                         const auto& identity) {
        return record.scope == identity.scope
            && record.source == identity.source
            && equivalent_origins(
                design.semantics, record.origin, identity.origin);
    };
    const auto type_matches = [&](const auto& record,
                                  const auto& identity) {
        return record.source == identity.source
            && equivalent_origins(
                design.semantics, record.origin, identity.origin);
    };
    const auto instance_matches = [&](const auto& record,
                                      const auto& identity) {
        // Semantic instances retain the declaration occurrence while the
        // language HIR may retain a generated or specialized occurrence.
        // Their structural identity is the shared ID, scope, and source.
        return record.scope == identity.scope
            && record.source == identity.source;
    };
    if (!valid_identity_records(
               design.systemverilog_hir.declarations(),
               design.semantics.declarations(), declarations,
               declaration_matches, "SystemVerilog declaration", error)
        || !valid_identity_records(design.vhdl_hir.declarations(),
            design.semantics.declarations(), declarations,
            declaration_matches, "VHDL declaration", error)
        || !valid_identity_records(design.systemverilog_hir.types(),
            design.semantics.types(), types, type_matches,
            "SystemVerilog type", error)
        || !valid_identity_records(design.vhdl_hir.types(),
            design.semantics.types(), types, type_matches,
            "VHDL type", error)
        || !valid_identity_records(
            design.systemverilog_hir.expressions(),
            design.semantics.expression_identities(), expressions,
            declaration_matches, "SystemVerilog expression", error)
        || !valid_identity_records(design.vhdl_hir.expressions(),
            design.semantics.expression_identities(), expressions,
            declaration_matches, "VHDL expression", error)
        || !valid_identity_records(design.systemverilog_hir.statements(),
            design.semantics.statement_identities(), statements,
            declaration_matches, "SystemVerilog statement", error)
        || !valid_identity_records(design.vhdl_hir.statements(),
            design.semantics.statement_identities(), statements,
            declaration_matches, "VHDL statement", error)
        || !valid_identity_records(design.systemverilog_hir.processes(),
            design.semantics.process_identities(), processes,
            declaration_matches, "SystemVerilog process", error)
        || !valid_identity_records(design.vhdl_hir.processes(),
            design.semantics.process_identities(), processes,
            declaration_matches, "VHDL process", error)
        || !valid_identity_records(design.systemverilog_hir.instances(),
            design.semantics.instances(), instances,
            instance_matches, "SystemVerilog instance", error)
        || !valid_identity_records(design.vhdl_hir.instances(),
            design.semantics.instances(), instances,
            instance_matches, "VHDL instance", error)) {
        return error;
    }
    // Semantic declarations, types, expressions, and statements also model
    // compiler-provided leaves and derived facts that intentionally have no
    // language-HIR owner. Processes and instances are structural hierarchy
    // records, so every non-SystemC semantic identity must have exactly one
    // language-HIR counterpart.
    if (!complete_identity_records(
            design.semantics.process_identities(), processes,
            design.semantics, "semantic process identity", error)
        || !complete_identity_records(design.semantics.instances(),
            instances, design.semantics,
            "semantic instance identity", error)) {
        return error;
    }
    if (auto class_error = sv::class_hir_error(design.semantics,
            design.systemverilog_hir.units(),
            design.systemverilog_hir.declarations(),
            design.systemverilog_hir.statements(),
            design.systemverilog_hir.classes());
        !class_error.empty()) {
        return class_error;
    }
    return { };
}

thread_local bool compiled_hir_trusted = false;

// The structural check, unless the bundle comes from a trusted load.
std::string checked_structural_hir_error(const CompiledDesign& design)
{
    return TrustedCompiledHirLoad::active()
        ? std::string { } : structural_hir_error(design);
}

template <typename T>
void append(std::vector<T>& destination, std::vector<T>& source)
{
    linker_detail::append_records_hosted(destination, source);
}

template <typename Record, typename Predicate>
std::vector<Record> select_records(
    const std::vector<Record>& input,
    std::vector<std::uint32_t>& mapping,
    Predicate predicate)
{
    mapping.assign(input.size(), kRemovedId);
    std::vector<Record> output;
    for (const auto& record : input) {
        if (!predicate(record)) {
            continue;
        }
        mapping.at(record.id.value())
            = static_cast<std::uint32_t>(output.size());
        output.push_back(record);
    }
    return output;
}

// A set of record ids of one table: a flag per id (O(1) insert and
// lookup, no allocation per id) and the members in insertion order, which
// may grow while they are walked by index.
class RetainedIds {
public:
    bool insert(const std::uint32_t id)
    {
        if (id >= flags_.size()) {
            flags_.resize(static_cast<std::size_t>(id) + 1U, 0U);
        }
        if (flags_[id] != 0U) {
            return false;
        }
        flags_[id] = 1U;
        members_.push_back(id);
        return true;
    }

    [[nodiscard]] bool contains(const std::uint32_t id) const noexcept
    {
        return id < flags_.size() && flags_[id] != 0U;
    }

    [[nodiscard]] const std::vector<std::uint32_t>& members() const noexcept
    {
        return members_;
    }

private:
    std::vector<std::uint8_t> flags_;
    std::vector<std::uint32_t> members_;
};

struct RetainedProvenance {
    RetainedIds source_files;
    RetainedIds expansions;
    RetainedIds source_spans;
    RetainedIds origins;
};

template <typename Value>
void retain_provenance(
    const Value& value, RetainedProvenance& retained);

template <typename Tag>
void retain_provenance(
    const Id<Tag> id, RetainedProvenance& retained)
{
    if (!id.valid()) {
        return;
    }
    if constexpr (std::same_as<Tag, SourceFileTag>) {
        retained.source_files.insert(id.value());
    } else if constexpr (std::same_as<Tag, ExpansionTag>) {
        retained.expansions.insert(id.value());
    } else if constexpr (std::same_as<Tag, SourceSpanTag>) {
        retained.source_spans.insert(id.value());
    } else if constexpr (std::same_as<Tag, OriginTag>) {
        retained.origins.insert(id.value());
    }
}

template <typename Value>
void retain_provenance(
    const Value& value, RetainedProvenance& retained)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::same_as<Type, std::string>
        || std::same_as<Type, std::filesystem::path>) {
        return;
    } else if constexpr (IsVector<Type>::value) {
        for (const auto& item : value) {
            retain_provenance(item, retained);
        }
    } else if constexpr (IsOptional<Type>::value) {
        if (value) {
            retain_provenance(*value, retained);
        }
    } else if constexpr (IsPair<Type>::value) {
        retain_provenance(value.first, retained);
        retain_provenance(value.second, retained);
    } else if constexpr (IsSharedPtr<Type>::value) {
        if (value) {
            retain_provenance(*value, retained);
        }
    } else if constexpr (std::is_aggregate_v<Type>) {
        boost::pfr::for_each_field(value, [&](const auto& field) {
            retain_provenance(field, retained);
        });
    }
}

template <typename Records, typename Predicate>
void retain_record_provenance(
    const Records& records, Predicate predicate,
    RetainedProvenance& retained)
{
    for (const auto& record : records) {
        if (predicate(record)) {
            retain_provenance(record, retained);
        }
    }
}

template <typename UnitPredicate, typename LibraryPredicate,
    typename ScopePredicate, typename ClassPredicate, typename UdpPredicate>
ModelRecords project_model_records(
    const CompiledDesign& design,
    UnitPredicate select_unit,
    LibraryPredicate select_auxiliary_library,
    ScopePredicate select_scope,
    ClassPredicate select_class,
    UdpPredicate select_udp,
    Projection& projection)
{
    // The model's records, read in place: copying all of them made every
    // projection pay for the whole design (gate BD D2 compile time).
    const auto& input = design.semantics;
    ModelRecords output;
    output.units = select_records(input.units(), projection.unit,
        [&](const Unit& unit) {
            return select_unit(unit);
        });
    output.scopes = select_records(input.scopes(), projection.scope,
        [&](const Scope& scope) {
            return retained(scope.unit, projection) && select_scope(scope);
        });
    const auto retained_scope = [&](const auto& record) {
        return retained(record.scope, projection);
    };
    output.types = select_records(
        input.types(), projection.type, retained_scope);
    output.values = select_records(
        input.values(), projection.value, retained_scope);
    output.instances = select_records(
        input.instances(), projection.instance, retained_scope);
    output.declarations = select_records(
        input.declarations(), projection.declaration, retained_scope);
    output.expression_identities = select_records(
        input.expression_identities(), projection.expression,
        retained_scope);
    output.statement_identities = select_records(
        input.statement_identities(), projection.statement,
        retained_scope);
    output.process_identities = select_records(
        input.process_identities(), projection.process,
        retained_scope);

    RetainedProvenance retained_provenance;
    retain_provenance(output, retained_provenance);
    const auto retained_id = [&](const auto id) {
        return retained(id, projection);
    };
    retain_record_provenance(
        design.systemverilog_hir.units(),
        [&](const sv::Unit& unit) { return retained_id(unit.id); },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.declarations(),
        [&](const sv::Declaration& declaration) {
            return retained_id(declaration.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.types(),
        [&](const sv::TypeDefinition& type) {
            return retained_id(type.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.expressions(),
        [&](const sv::Expression& expression) {
            return retained_id(expression.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.statements(),
        [&](const sv::Statement& statement) {
            return retained_id(statement.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.processes(),
        [&](const sv::Process& process) {
            return retained_id(process.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.classes(),
        [&](const sv::ClassDeclaration& declaration) {
            return retained_id(declaration.scope) && select_class(declaration);
        },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.instances(),
        [&](const sv::Instance& instance) {
            return retained_id(instance.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.udps(),
        [&](const sv::UdpDeclaration& declaration) {
            return select_udp(declaration);
        },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.dpi_declarations(),
        [&](const sv::DpiDeclaration& declaration) {
            return retained_id(declaration.owner_scope);
        },
        retained_provenance);
    retain_record_provenance(
        design.systemverilog_hir.covergroup_instances(),
        [&](const sv::CovergroupInstance& instance) {
            return retained_id(instance.owner_scope);
        },
        retained_provenance);
    retain_record_provenance(
        design.vhdl_hir.units(),
        [&](const vhdl::Unit& unit) { return retained_id(unit.id); },
        retained_provenance);
    retain_record_provenance(
        design.vhdl_hir.declarations(),
        [&](const vhdl::Declaration& declaration) {
            return retained_id(declaration.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.vhdl_hir.types(),
        [&](const vhdl::TypeDefinition& type) {
            return retained_id(type.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.vhdl_hir.overload_sets(),
        [&](const vhdl::OverloadSet& overload) {
            return retained_id(overload.scope);
        },
        retained_provenance);
    retain_record_provenance(
        design.vhdl_hir.expressions(),
        [&](const vhdl::Expression& expression) {
            return retained_id(expression.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.vhdl_hir.statements(),
        [&](const vhdl::Statement& statement) {
            return retained_id(statement.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.vhdl_hir.processes(),
        [&](const vhdl::Process& process) {
            return retained_id(process.id);
        },
        retained_provenance);
    retain_record_provenance(
        design.vhdl_hir.instances(),
        [&](const vhdl::Instance& instance) {
            return retained_id(instance.id);
        },
        retained_provenance);
    if (select_auxiliary_library("std")) {
        for (const auto& source : input.source_files()) {
            const auto path = std::filesystem::path {
                source.physical_name
            };
            // fsim-standard/<edition>/std/<file>
            if (path.parent_path().filename() == "std"
                && path.parent_path().parent_path().parent_path().filename()
                    == "fsim-standard") {
                retained_provenance.source_files.insert(
                    source.id.value());
            }
        }
    }

    // The closure of the retained provenance: each member is visited once,
    // members added on the way are visited in turn.
    bool changed { true };
    std::size_t next_span { };
    std::size_t next_origin { };
    std::size_t next_expansion { };
    while (changed) {
        changed = false;
        for (; next_span < retained_provenance.source_spans.members().size(); ++next_span) {
            const auto source = retained_provenance.source_spans.members()[next_span];
            if (source >= input.source_spans().size()) {
                continue;
            }
            const auto& span = input.source_spans()[source];
            if (span.file.valid()
                && retained_provenance.source_files
                       .insert(span.file.value())) {
                changed = true;
            }
            if (span.expansion && span.expansion->valid()
                && retained_provenance.expansions
                       .insert(span.expansion->value())) {
                changed = true;
            }
        }
        for (; next_origin < retained_provenance.origins.members().size(); ++next_origin) {
            const auto origin = retained_provenance.origins.members()[next_origin];
            if (origin >= input.origins().size()) {
                continue;
            }
            const auto& record = input.origins()[origin];
            if (record.source.valid()
                && retained_provenance.source_spans
                       .insert(record.source.value())) {
                changed = true;
            }
            if (record.parent && record.parent->valid()
                && retained_provenance.origins
                       .insert(record.parent->value())) {
                changed = true;
            }
        }
        for (; next_expansion < retained_provenance.expansions.members().size();
             ++next_expansion) {
            const auto expansion = retained_provenance.expansions.members()[next_expansion];
            if (expansion >= input.expansions().size()) {
                continue;
            }
            const auto& record = input.expansions()[expansion];
            if (record.parent && record.parent->valid()
                && retained_provenance.expansions
                       .insert(record.parent->value())) {
                changed = true;
            }
        }
    }
    output.source_files = select_records(input.source_files(),
        projection.source_file, [&](const SourceFile& record) {
            return retained_provenance.source_files.contains(
                record.id.value());
        });
    output.expansions = select_records(input.expansions(),
        projection.expansion, [&](const Expansion& record) {
            return retained_provenance.expansions.contains(
                record.id.value());
        });
    output.source_spans = select_records(input.source_spans(),
        projection.source_span, [&](const SourceSpan& record) {
            return retained_provenance.source_spans.contains(
                record.id.value());
        });
    output.origins = select_records(input.origins(),
        projection.origin, [&](const Origin& record) {
            return retained_provenance.origins.contains(
                record.id.value());
        });
    project(output, projection);
    return output;
}

template <typename ClassPredicate, typename UdpPredicate>
sv::Hir project_hir(const sv::Hir& input,
    ClassPredicate select_class,
    UdpPredicate select_udp,
    const Projection& projection)
{
    auto output = input;
    std::erase_if(output.mutable_units(),
        [&](const sv::Unit& unit) {
            return !retained(unit.id, projection);
        });
    std::erase_if(output.mutable_declarations(),
        [&](const sv::Declaration& declaration) {
            return !retained(declaration.id, projection);
        });
    std::erase_if(output.mutable_types(),
        [&](const sv::TypeDefinition& type) {
            return !retained(type.id, projection);
        });
    std::erase_if(output.mutable_expressions(),
        [&](const sv::Expression& expression) {
            return !retained(expression.id, projection);
        });
    std::erase_if(output.mutable_statements(),
        [&](const sv::Statement& statement) {
            return !retained(statement.id, projection);
        });
    std::erase_if(output.mutable_processes(),
        [&](const sv::Process& process) {
            return !retained(process.id, projection);
        });
    std::erase_if(output.mutable_classes(),
        [&](const sv::ClassDeclaration& declaration) {
            return !retained(declaration.scope, projection)
                || !select_class(declaration);
        });
    std::erase_if(output.mutable_instances(),
        [&](const sv::Instance& instance) {
            return !retained(instance.id, projection);
        });
    std::erase_if(output.mutable_udps(),
        [&](const sv::UdpDeclaration& declaration) {
            return !select_udp(declaration);
        });
    std::erase_if(output.mutable_dpi_declarations(),
        [&](const sv::DpiDeclaration& declaration) {
            return !retained(declaration.owner_scope, projection);
        });
    std::erase_if(output.mutable_covergroup_instances(),
        [&](const sv::CovergroupInstance& instance) {
            return !retained(instance.owner_scope, projection);
        });
    project(output.mutable_units(), projection);
    project(output.mutable_declarations(), projection);
    project(output.mutable_types(), projection);
    project(output.mutable_expressions(), projection);
    project(output.mutable_statements(), projection);
    project(output.mutable_processes(), projection);
    project(output.mutable_classes(), projection);
    project(output.mutable_instances(), projection);
    project(output.mutable_udps(), projection);
    project(output.mutable_dpi_declarations(), projection);
    project(output.mutable_covergroup_instances(), projection);
    return output;
}

vhdl::Hir project_hir(
    const vhdl::Hir& input,
    const Projection& projection);

std::vector<CompiledReference> project_systemverilog_package_member_uses(
    const CompiledDesign& design, const Projection& projection);

std::vector<CompiledReference> project_systemverilog_type_targets(
    const CompiledDesign& design, const Projection& projection,
    const std::function<bool(const sv::ClassDeclaration&)>& select_class);

template <typename UnitPredicate, typename LibraryPredicate,
    typename ScopePredicate, typename ClassPredicate, typename UdpPredicate>
CompiledLinkResult project_compiled_design(
    const CompiledDesign& design, UnitPredicate select_unit,
    LibraryPredicate select_auxiliary_library,
    ScopePredicate select_scope,
    ClassPredicate select_class,
    UdpPredicate select_udp,
    const std::string_view invalid_projection,
    const bool publish = false)
{
    if (const auto error = publish
            ? std::string { } : checked_structural_hir_error(design);
        !error.empty()) {
        return { std::nullopt,
            "cannot project a structurally invalid compiled-HIR design: "
                + error };
    }
    Projection projection;
    auto records = project_model_records(
        design, select_unit, select_auxiliary_library, select_scope,
        select_class, select_udp, projection);
    auto model = Model::from_records(std::move(records));
    if (!model) {
        return { std::nullopt,
            "compiled-HIR library projection produced an invalid semantic model" };
    }
    auto type_targets = project_systemverilog_type_targets(design,
        projection, [&](const sv::ClassDeclaration& declaration) {
            return select_class(declaration);
        });
    auto systemverilog = project_hir(
        design.systemverilog_hir, select_class, select_udp, projection);
    auto vhdl = project_hir(design.vhdl_hir, projection);
    CompiledDesign output {
        std::move(*model), std::move(systemverilog), std::move(vhdl)
    };
    for (auto& reference : project_systemverilog_package_member_uses(
             design, projection)) {
        output.mutable_references().push_back(std::move(reference));
    }
    for (auto& reference : type_targets) {
        output.mutable_references().push_back(std::move(reference));
    }
    refresh_compiled_design_metadata(output);
    if (auto error
        = rebind_vhdl_declaration_anchors(output, AnchorRebind::projection);
        !error.empty()) {
        return { std::nullopt, std::string { invalid_projection } + ": " + error };
    }
    // A published object's expression, range, generate and class
    // annotations are not read before a link recomputes all of them
    // (finalize_linked_design resets each before its pass), so publish
    // stores them as the checked design computed them, less the ids the
    // projection removed (analysis plan A3a; probe A1: normalizing here
    // only rewrote expression dependencies). Every other projection is used
    // without a link and is normalized here.
    if (!publish && !normalize_compiled_design(output)) {
        return { std::nullopt, std::string { invalid_projection } };
    }
    if (const auto error = checked_structural_hir_error(output);
        !error.empty()) {
        return { std::nullopt, std::string { invalid_projection }
                + ": " + error };
    }
    return { std::move(output), { } };
}

template <typename UnitPredicate, typename LibraryPredicate>
CompiledLinkResult project_compiled_design(
    const CompiledDesign& design, UnitPredicate select_unit,
    LibraryPredicate select_auxiliary_library,
    const std::string_view invalid_projection)
{
    return project_compiled_design(design, select_unit,
        select_auxiliary_library, [](const Scope&) { return true; },
        [](const sv::ClassDeclaration&) { return true; },
        [&](const sv::UdpDeclaration& declaration) {
            return select_auxiliary_library(
                normalized_library(declaration.library));
        }, invalid_projection);
}

template <typename UnitPredicate, typename LibraryPredicate>
CompiledLinkResult consume_or_project_compiled_design(
    CompiledDesign&& design, UnitPredicate select_unit,
    LibraryPredicate select_auxiliary_library,
    const std::string_view invalid_projection)
{
    const auto selects_every_record
        = std::ranges::all_of(design.units(), select_unit)
        && std::ranges::all_of(design.systemverilog_hir.udps(),
            [&](const sv::UdpDeclaration& declaration) {
                return select_auxiliary_library(
                    normalized_library(declaration.library));
            });
    if (!selects_every_record) {
        return project_compiled_design(design, select_unit,
            select_auxiliary_library, invalid_projection);
    }
    if (const auto error = checked_structural_hir_error(design);
        !error.empty()) {
        return { std::nullopt,
            "cannot project a structurally invalid compiled-HIR design: "
                + error };
    }
    return { std::move(design), { } };
}

// Copies only the retained elements: a projection usually keeps a small
// part of the design (one object's units), and copying the whole HIR first
// made every projection pay for every unit (gate BD D2 compile time).
template <typename Element, typename Keep>
void copy_retained(std::vector<Element>& output,
    const std::vector<Element>& input, const Keep& keep)
{
    output.reserve(static_cast<std::size_t>(
        std::ranges::count_if(input, keep)));
    for (const auto& element : input) {
        if (keep(element)) {
            output.push_back(element);
        }
    }
}

vhdl::Hir project_hir(
    const vhdl::Hir& input,
    const Projection& projection)
{
    vhdl::Hir output;
    output.continue_revision_of(input);
    copy_retained(output.mutable_units(), input.units(),
        [&](const vhdl::Unit& unit) {
            return retained(unit.id, projection);
        });
    copy_retained(output.mutable_declarations(), input.declarations(),
        [&](const vhdl::Declaration& declaration) {
            return retained(declaration.id, projection);
        });
    copy_retained(output.mutable_types(), input.types(),
        [&](const vhdl::TypeDefinition& type) {
            return retained(type.id, projection);
        });
    copy_retained(output.mutable_overload_sets(), input.overload_sets(),
        [&](const vhdl::OverloadSet& overload) {
            return retained(overload.scope, projection);
        });
    copy_retained(output.mutable_expressions(), input.expressions(),
        [&](const vhdl::Expression& expression) {
            return retained(expression.id, projection);
        });
    copy_retained(output.mutable_statements(), input.statements(),
        [&](const vhdl::Statement& statement) {
            return retained(statement.id, projection);
        });
    copy_retained(output.mutable_processes(), input.processes(),
        [&](const vhdl::Process& process) {
            return retained(process.id, projection);
        });
    copy_retained(output.mutable_instances(), input.instances(),
        [&](const vhdl::Instance& instance) {
            return retained(instance.id, projection);
        });
    project(output.mutable_units(), projection);
    project(output.mutable_declarations(), projection);
    project(output.mutable_types(), projection);
    project(output.mutable_overload_sets(), projection);
    project(output.mutable_expressions(), projection);
    project(output.mutable_statements(), projection);
    project(output.mutable_processes(), projection);
    project(output.mutable_instances(), projection);
    return output;
}

Relocation relocation_for(const ModelRecords& records)
{
    return Relocation {
        static_cast<std::uint32_t>(records.source_files.size()),
        static_cast<std::uint32_t>(records.expansions.size()),
        static_cast<std::uint32_t>(records.source_spans.size()),
        static_cast<std::uint32_t>(records.origins.size()),
        static_cast<std::uint32_t>(records.units.size()),
        static_cast<std::uint32_t>(records.scopes.size()),
        static_cast<std::uint32_t>(records.declarations.size()),
        static_cast<std::uint32_t>(records.types.size()),
        static_cast<std::uint32_t>(records.values.size()),
        static_cast<std::uint32_t>(records.expression_identities.size()),
        static_cast<std::uint32_t>(records.statement_identities.size()),
        static_cast<std::uint32_t>(records.instances.size()),
        static_cast<std::uint32_t>(records.process_identities.size()),
    };
}

void append_records(ModelRecords& destination, ModelRecords source)
{
    append(destination.source_files, source.source_files);
    append(destination.expansions, source.expansions);
    append(destination.source_spans, source.source_spans);
    append(destination.origins, source.origins);
    append(destination.scopes, source.scopes);
    append(destination.units, source.units);
    append(destination.types, source.types);
    append(destination.values, source.values);
    append(destination.instances, source.instances);
    append(destination.declarations, source.declarations);
    append(destination.expression_identities, source.expression_identities);
    append(destination.statement_identities, source.statement_identities);
    append(destination.process_identities, source.process_identities);
}

template <typename T>
void reserve_total(std::vector<T>& destination, const std::size_t total)
{
    if (total > destination.size()) {
        destination.reserve(total);
    }
}

// The size of every linked vector once all inputs are appended.
void reserve_linked(ModelRecords& records, CompiledDesign& output,
    const std::span<const CompiledDesign> inputs,
    const CompiledDesign* const also = nullptr)
{
    std::array<std::size_t, 13> model { };
    std::array<std::size_t, 11> systemverilog { };
    std::array<std::size_t, 8> vhdl { };
    // The largest capacity of each HIR table among the inputs: when one
    // could hold the whole linked table, the output's is not reserved and
    // that input takes the records appended before it (append: it hosts
    // when the output lacks room and it has room for the output's records).
    // An input projected later loses that room; the loop reserves again
    // then (audit R12-4).
    std::array<std::size_t, 11> systemverilog_room { };
    std::array<std::size_t, 8> vhdl_room { };
    std::vector<const CompiledDesign*> counted;
    counted.reserve(inputs.size() + 1U);
    for (const auto& input : inputs) {
        counted.push_back(&input);
    }
    if (also != nullptr) {
        counted.push_back(also);
    }
    for (const auto* const counted_input : counted) {
        const auto& input = *counted_input;
        const auto& m = input.semantics;
        std::size_t at = 0;
        for (const auto size : { m.source_files().size(),
                 m.expansions().size(), m.source_spans().size(),
                 m.origins().size(), m.scopes().size(), m.units().size(),
                 m.types().size(), m.values().size(), m.instances().size(),
                 m.declarations().size(), m.expression_identities().size(),
                 m.statement_identities().size(),
                 m.process_identities().size() }) {
            model[at++] += size;
        }
        const auto& s = input.systemverilog_hir;
        at = 0;
        const auto count_systemverilog = [&](const auto& table) {
            systemverilog[at] += table.size();
            systemverilog_room[at]
                = std::max(systemverilog_room[at], table.capacity());
            ++at;
        };
        count_systemverilog(s.units());
        count_systemverilog(s.declarations());
        count_systemverilog(s.types());
        count_systemverilog(s.expressions());
        count_systemverilog(s.statements());
        count_systemverilog(s.processes());
        count_systemverilog(s.classes());
        count_systemverilog(s.instances());
        count_systemverilog(s.udps());
        count_systemverilog(s.dpi_declarations());
        count_systemverilog(s.covergroup_instances());
        const auto& v = input.vhdl_hir;
        at = 0;
        const auto count_vhdl = [&](const auto& table) {
            vhdl[at] += table.size();
            vhdl_room[at] = std::max(vhdl_room[at], table.capacity());
            ++at;
        };
        count_vhdl(v.units());
        count_vhdl(v.declarations());
        count_vhdl(v.types());
        count_vhdl(v.overload_sets());
        count_vhdl(v.expressions());
        count_vhdl(v.statements());
        count_vhdl(v.processes());
        count_vhdl(v.instances());
    }
    // records and output hold the first input already; inputs are the rest.
    reserve_total(records.source_files, records.source_files.size() + model[0]);
    reserve_total(records.expansions, records.expansions.size() + model[1]);
    reserve_total(records.source_spans, records.source_spans.size() + model[2]);
    reserve_total(records.origins, records.origins.size() + model[3]);
    reserve_total(records.scopes, records.scopes.size() + model[4]);
    reserve_total(records.units, records.units.size() + model[5]);
    reserve_total(records.types, records.types.size() + model[6]);
    reserve_total(records.values, records.values.size() + model[7]);
    reserve_total(records.instances, records.instances.size() + model[8]);
    reserve_total(records.declarations, records.declarations.size() + model[9]);
    reserve_total(records.expression_identities,
        records.expression_identities.size() + model[10]);
    reserve_total(records.statement_identities,
        records.statement_identities.size() + model[11]);
    reserve_total(records.process_identities,
        records.process_identities.size() + model[12]);
    const auto reserve_unless_hosted = [](auto& table, const std::size_t added,
                                           const std::size_t room) {
        const auto total = table.size() + added;
        if (room < total) {
            reserve_total(table, total);
        }
    };
    auto& s = output.systemverilog_hir;
    reserve_unless_hosted(s.mutable_units(), systemverilog[0], systemverilog_room[0]);
    reserve_unless_hosted(s.mutable_declarations(), systemverilog[1], systemverilog_room[1]);
    reserve_unless_hosted(s.mutable_types(), systemverilog[2], systemverilog_room[2]);
    reserve_unless_hosted(s.mutable_expressions(), systemverilog[3], systemverilog_room[3]);
    reserve_unless_hosted(s.mutable_statements(), systemverilog[4], systemverilog_room[4]);
    reserve_unless_hosted(s.mutable_processes(), systemverilog[5], systemverilog_room[5]);
    reserve_unless_hosted(s.mutable_classes(), systemverilog[6], systemverilog_room[6]);
    reserve_unless_hosted(s.mutable_instances(), systemverilog[7], systemverilog_room[7]);
    reserve_unless_hosted(s.mutable_udps(), systemverilog[8], systemverilog_room[8]);
    reserve_unless_hosted(s.mutable_dpi_declarations(), systemverilog[9], systemverilog_room[9]);
    reserve_unless_hosted(s.mutable_covergroup_instances(), systemverilog[10], systemverilog_room[10]);
    auto& v = output.vhdl_hir;
    reserve_unless_hosted(v.mutable_units(), vhdl[0], vhdl_room[0]);
    reserve_unless_hosted(v.mutable_declarations(), vhdl[1], vhdl_room[1]);
    reserve_unless_hosted(v.mutable_types(), vhdl[2], vhdl_room[2]);
    reserve_unless_hosted(v.mutable_overload_sets(), vhdl[3], vhdl_room[3]);
    reserve_unless_hosted(v.mutable_expressions(), vhdl[4], vhdl_room[4]);
    reserve_unless_hosted(v.mutable_statements(), vhdl[5], vhdl_room[5]);
    reserve_unless_hosted(v.mutable_processes(), vhdl[6], vhdl_room[6]);
    reserve_unless_hosted(v.mutable_instances(), vhdl[7], vhdl_room[7]);
}

void append_hir(sv::Hir& destination, sv::Hir source)
{
    append(destination.mutable_units(), source.mutable_units());
    append(destination.mutable_declarations(), source.mutable_declarations());
    append(destination.mutable_types(), source.mutable_types());
    append(destination.mutable_expressions(), source.mutable_expressions());
    append(destination.mutable_statements(), source.mutable_statements());
    append(destination.mutable_processes(), source.mutable_processes());
    append(destination.mutable_classes(), source.mutable_classes());
    append(destination.mutable_instances(), source.mutable_instances());
    append(destination.mutable_udps(), source.mutable_udps());
    append(destination.mutable_dpi_declarations(),
        source.mutable_dpi_declarations());
    append(destination.mutable_covergroup_instances(),
        source.mutable_covergroup_instances());
}

void append_hir(vhdl::Hir& destination, vhdl::Hir source)
{
    append(destination.mutable_units(), source.mutable_units());
    append(destination.mutable_declarations(), source.mutable_declarations());
    append(destination.mutable_types(), source.mutable_types());
    append(destination.mutable_overload_sets(), source.mutable_overload_sets());
    append(destination.mutable_expressions(), source.mutable_expressions());
    append(destination.mutable_statements(), source.mutable_statements());
    append(destination.mutable_processes(), source.mutable_processes());
    append(destination.mutable_instances(), source.mutable_instances());
}

void relocate_hir(sv::Hir& hir, const Relocation& relocation)
{
    hir.note_structure_changed();
    relocate(hir.mutable_units(), relocation);
    relocate(hir.mutable_declarations(), relocation);
    relocate(hir.mutable_types(), relocation);
    relocate(hir.mutable_expressions(), relocation);
    relocate(hir.mutable_statements(), relocation);
    relocate(hir.mutable_processes(), relocation);
    relocate(hir.mutable_classes(), relocation);
    relocate(hir.mutable_instances(), relocation);
    relocate(hir.mutable_udps(), relocation);
    relocate(hir.mutable_dpi_declarations(), relocation);
    relocate(hir.mutable_covergroup_instances(), relocation);
}

void relocate_hir(vhdl::Hir& hir, const Relocation& relocation)
{
    hir.note_structure_changed();
    relocate(hir.mutable_units(), relocation);
    relocate(hir.mutable_declarations(), relocation);
    relocate(hir.mutable_types(), relocation);
    relocate(hir.mutable_overload_sets(), relocation);
    relocate(hir.mutable_expressions(), relocation);
    relocate(hir.mutable_statements(), relocation);
    relocate(hir.mutable_processes(), relocation);
    relocate(hir.mutable_instances(), relocation);
}

// Objects compiled from one source each carry its file, expansion and span
// records. Linking keeps one record per file (name and digest), expansion and
// span, so a position in a shared source has one ID in the linked design.
// A source span as the link deduplicates it: file, interned logical name
// (one pointer per distinct name: analysis plan C3), positions, expansion.
struct LinkedSpanKey {
    std::uint32_t file { };
    support::InternedText logical_name;
    SourcePosition begin;
    SourcePosition end;
    std::uint32_t expansion { };

    bool operator==(const LinkedSpanKey&) const = default;
};

struct LinkedSpanKeyHash {
    [[nodiscard]] std::size_t operator()(const LinkedSpanKey& key) const noexcept
    {
        // The name hashes by its pooled address: equal names are one string.
        auto seed = std::hash<const void*> { }(&key.logical_name.str());
        const auto mix = [&](const std::uint64_t value) {
            seed ^= std::hash<std::uint64_t> { }(value) + 0x9e3779b97f4a7c15ULL
                + (seed << 6U) + (seed >> 2U);
        };
        mix(key.file);
        mix(key.begin.offset);
        mix((static_cast<std::uint64_t>(key.begin.line) << 32U) | key.begin.column);
        mix(key.end.offset);
        mix((static_cast<std::uint64_t>(key.end.line) << 32U) | key.end.column);
        mix(key.expansion);
        return seed;
    }
};

struct LinkedSourceIndex {
    std::map<std::pair<std::string, std::string>, std::uint32_t> files;
    std::map<std::pair<std::uint32_t, std::string>, std::uint32_t> expansions;
    // Looked up and inserted only, never iterated: a hash map (the ordered
    // map of string keys was the link's largest cost after step C).
    std::unordered_map<LinkedSpanKey, std::uint32_t, LinkedSpanKeyHash> spans;
};

struct SourceMerge {
    std::uint32_t file_base { };
    std::uint32_t expansion_base { };
    std::uint32_t span_base { };
    std::vector<std::uint32_t> file;
    std::vector<std::uint32_t> expansion;
    std::vector<std::uint32_t> span;
};

std::uint32_t optional_index(const std::optional<ExpansionId>& id)
{
    return id && id->valid() ? id->value() : kRemovedId;
}

template <typename Value>
void merge_sources(Value& value, const SourceMerge& merge);

template <typename Tag>
void merge_sources(Id<Tag>& id, const SourceMerge& merge)
{
    const auto remap = [&](const std::uint32_t base,
                           const std::vector<std::uint32_t>& mapping) {
        if (id.valid() && id.value() >= base
            && id.value() - base < mapping.size()) {
            id = Id<Tag>::from_index(mapping[id.value() - base]);
        }
    };
    if constexpr (std::same_as<Tag, SourceFileTag>) {
        remap(merge.file_base, merge.file);
    } else if constexpr (std::same_as<Tag, ExpansionTag>) {
        remap(merge.expansion_base, merge.expansion);
    } else if constexpr (std::same_as<Tag, SourceSpanTag>) {
        remap(merge.span_base, merge.span);
    }
}

template <typename Value>
void merge_sources(Value& value, const SourceMerge& merge)
{
    using Type = std::remove_cvref_t<Value>;
    if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
        || std::same_as<Type, std::string>
        || std::same_as<Type, std::filesystem::path>) {
        return;
    } else if constexpr (IsVector<Type>::value) {
        for (auto& item : value) {
            merge_sources(item, merge);
        }
    } else if constexpr (IsOptional<Type>::value) {
        if (value) {
            merge_sources(*value, merge);
        }
    } else if constexpr (IsPair<Type>::value) {
        merge_sources(value.first, merge);
        merge_sources(value.second, merge);
    } else if constexpr (std::is_aggregate_v<Type>) {
        boost::pfr::for_each_field(
            value, [&](auto& field) { merge_sources(field, merge); });
    }
}

void index_linked_sources(
    const ModelRecords& records, LinkedSourceIndex& index)
{
    for (const auto& file : records.source_files) {
        index.files.try_emplace(
            { file.physical_name, file.content_digest }, file.id.value());
    }
    for (const auto& expansion : records.expansions) {
        index.expansions.try_emplace(
            { optional_index(expansion.parent), expansion.description },
            expansion.id.value());
    }
    index.spans.reserve(records.source_spans.size());
    for (const auto& span : records.source_spans) {
        index.spans.try_emplace(LinkedSpanKey { span.file.value(),
                                    span.logical_name, span.begin, span.end,
                                    optional_index(span.expansion) },
            span.id.value());
    }
}

template <typename Records>
bool records_numbered_from(const Records& records, const std::uint32_t base)
{
    for (std::size_t index = 0; index < records.size(); ++index) {
        if (records[index].id.value() != base + index) {
            return false;
        }
    }
    return true;
}

// Maps the relocated input's source records onto equal records already
// linked and numbers the others after them. Every source ID in `records`,
// both HIRs and `references` is rewritten; merged records are dropped.
void merge_linked_sources(const Relocation& relocation,
    LinkedSourceIndex& index, ModelRecords& records, sv::Hir& systemverilog,
    vhdl::Hir& vhdl, std::vector<CompiledReference>& references)
{
    if (!records_numbered_from(records.source_files, relocation.source_file)
        || !records_numbered_from(records.expansions, relocation.expansion)
        || !records_numbered_from(
            records.source_spans, relocation.source_span)) {
        return;
    }
    SourceMerge merge { relocation.source_file, relocation.expansion,
        relocation.source_span, { }, { }, { } };
    std::vector<bool> keep_file;
    std::vector<bool> keep_expansion;
    std::vector<bool> keep_span;
    // Numbers one record: an equal linked record's ID, or the next new one.
    const auto assign = [](auto& map, auto key, std::uint32_t& next,
                            std::vector<std::uint32_t>& mapping,
                            std::vector<bool>& keep) {
        const auto [found, inserted] = map.try_emplace(std::move(key), next);
        mapping.push_back(found->second);
        keep.push_back(inserted);
        if (inserted) {
            ++next;
        }
    };
    std::uint32_t next = relocation.source_file;
    for (const auto& file : records.source_files) {
        assign(index.files,
            std::pair { file.physical_name, file.content_digest }, next,
            merge.file, keep_file);
    }
    const auto mapped = [](const std::uint32_t value, const std::uint32_t base,
                            const std::vector<std::uint32_t>& mapping) {
        return value != kRemovedId && value >= base
                && value - base < mapping.size()
            ? mapping[value - base]
            : value;
    };
    next = relocation.expansion;
    for (const auto& expansion : records.expansions) {
        const auto parent = optional_index(expansion.parent);
        // A parent numbered after its child keeps the child apart.
        if (parent != kRemovedId && parent >= relocation.expansion
            && parent - relocation.expansion >= merge.expansion.size()) {
            merge.expansion.push_back(next++);
            keep_expansion.push_back(true);
            continue;
        }
        assign(index.expansions,
            std::pair { mapped(parent, relocation.expansion, merge.expansion),
                expansion.description },
            next, merge.expansion, keep_expansion);
    }
    next = relocation.source_span;
    for (const auto& span : records.source_spans) {
        assign(index.spans,
            LinkedSpanKey { mapped(span.file.value(), relocation.source_file,
                                merge.file),
                span.logical_name, span.begin, span.end,
                mapped(optional_index(span.expansion), relocation.expansion,
                    merge.expansion) },
            next, merge.span, keep_span);
    }
    // Nothing merged (the input's files are new to the link, the usual case
    // for an object's own sources): every record keeps its relocated ID, so
    // no record needs rewriting.
    const auto identity = [](const std::vector<std::uint32_t>& mapping,
                              const std::uint32_t base) {
        for (std::size_t index = 0; index < mapping.size(); ++index) {
            if (mapping[index] != base + index) {
                return false;
            }
        }
        return true;
    };
    if (identity(merge.file, relocation.source_file)
        && identity(merge.expansion, relocation.expansion)
        && identity(merge.span, relocation.source_span)) {
        return;
    }
    merge_sources(records, merge);
    merge_sources(systemverilog.mutable_units(), merge);
    merge_sources(systemverilog.mutable_declarations(), merge);
    merge_sources(systemverilog.mutable_types(), merge);
    merge_sources(systemverilog.mutable_expressions(), merge);
    merge_sources(systemverilog.mutable_statements(), merge);
    merge_sources(systemverilog.mutable_processes(), merge);
    merge_sources(systemverilog.mutable_classes(), merge);
    merge_sources(systemverilog.mutable_instances(), merge);
    merge_sources(systemverilog.mutable_udps(), merge);
    merge_sources(systemverilog.mutable_dpi_declarations(), merge);
    merge_sources(systemverilog.mutable_covergroup_instances(), merge);
    merge_sources(vhdl.mutable_units(), merge);
    merge_sources(vhdl.mutable_declarations(), merge);
    merge_sources(vhdl.mutable_types(), merge);
    merge_sources(vhdl.mutable_overload_sets(), merge);
    merge_sources(vhdl.mutable_expressions(), merge);
    merge_sources(vhdl.mutable_statements(), merge);
    merge_sources(vhdl.mutable_processes(), merge);
    merge_sources(vhdl.mutable_instances(), merge);
    merge_sources(references, merge);
    const auto drop_merged = [](auto& items, const std::vector<bool>& keep) {
        std::size_t position = 0;
        std::erase_if(items,
            [&](const auto&) { return !keep[position++]; });
    };
    drop_merged(records.source_files, keep_file);
    drop_merged(records.expansions, keep_expansion);
    drop_merged(records.source_spans, keep_span);
}

std::string reference_name(const std::string_view text)
{
    const auto separator = text.find_last_of(".:");
    if (separator == std::string_view::npos) {
        return std::string { text };
    }
    auto begin = separator + 1U;
    while (begin < text.size() && text[begin] == ':') {
        ++begin;
    }
    return std::string { text.substr(begin) };
}

std::string reference_library(
    const std::string_view text, const std::string_view fallback)
{
    const auto separator = text.find_first_of(".:");
    if (separator == std::string_view::npos) {
        return std::string { normalized_library(fallback) };
    }
    return std::string { text.substr(0, separator) };
}

// The library and unit of a VHDL `[library.]unit` reference spelling, split
// at the selected-name dots outside extended identifiers (IEEE 1076-2008
// 8.3, 15.4.3): `work.\a.b\` is unit `\a.b\` of `work`, never unit `b\`
// (gate BE H6 risk probes v09/v10). A name of more parts keeps its first
// as the library and its last as the unit, as the plain split did.
// Each part is in the form unit_key gives a unit name: a basic identifier
// folded, an extended one as written.
std::string vhdl_reference_part(const std::string_view part)
{
    return support::is_extended_vhdl_identifier(part)
        ? std::string { part }
        : support::ascii_lower(part);
}

std::pair<std::string, std::string> vhdl_reference_parts(
    const std::string_view text, const std::string_view owner_library)
{
    const auto parts = support::split_vhdl_selected_name(text);
    if (parts.empty()) {
        return { std::string { normalized_library(owner_library) },
            std::string { text } };
    }
    return { parts.size() >= 2U
            ? vhdl_reference_part(parts.front())
            : std::string { normalized_library(owner_library) },
        vhdl_reference_part(parts.back()) };
}

// add_reference for a VHDL name (vhdl_reference_parts).
void add_vhdl_reference(std::vector<CompiledReference>& output,
    const CompiledReferenceKind kind, const UnitId owner,
    const std::string_view owner_library, const vhdl::Name& name,
    const SourceSpanId source, const std::string_view secondary = {})
{
    const auto spelling = name.canonical.empty()
        ? std::string_view { name.spelling }
        : std::string_view { name.canonical };
    if (spelling.empty()) {
        return;
    }
    auto [library, unit] = vhdl_reference_parts(spelling, owner_library);
    output.push_back(CompiledReference {
        kind,
        owner,
        std::move(library),
        std::move(unit),
        std::string { secondary },
        source,
        std::nullopt,
    });
}

template <typename Name>
void add_reference(std::vector<CompiledReference>& output,
    const CompiledReferenceKind kind, const UnitId owner,
    const std::string_view owner_library, const Name& name,
    const SourceSpanId source, const std::string_view secondary = {})
{
    auto spelling = std::string_view { name.spelling };
    if constexpr (requires { name.canonical; }) {
        if (!name.canonical.empty()) {
            spelling = name.canonical;
        }
    }
    if (spelling.empty()) {
        return;
    }
    output.push_back(CompiledReference {
        kind,
        owner,
        reference_library(spelling, owner_library),
        reference_name(spelling),
        std::string { secondary },
        source,
        std::nullopt,
    });
}

void add_source_dependency(const CompiledDesign& design,
    std::vector<CompiledDependency>& output, const UnitId owner,
    const SourceSpanId source)
{
    if (!source.valid()
        || source.value() >= design.semantics.source_spans().size()) {
        return;
    }
    const auto& span = design.semantics.source_spans().at(source.value());
    if (!span.file.valid()
        || span.file.value() >= design.semantics.source_files().size()) {
        return;
    }
    const auto& file = design.semantics.source_files().at(span.file.value());
    output.push_back({ owner, span.logical_name, file.content_digest });
}

using UnitKey = std::tuple<Language, UnitKind, std::string,
    std::string, std::string>;

using UnitDefinitions = std::map<UnitKey, bool>;

std::string vhdl_reference_name(
    const std::string_view name, const bool extended = false)
{
    if (support::is_extended_vhdl_identifier(name)) {
        return std::string { name };
    }
    return extended ? support::encode_vhdl_identifier(name, true)
                    : support::ascii_lower(name);
}

// The HIR record of each unit id in the SystemVerilog and VHDL HIRs (the
// first with the id), built once per pass over a design that is not being
// appended to (gate BD2 E1 R1; replaces a find over the HIR units per call).
class HirUnitLookup {
public:
    explicit HirUnitLookup(const CompiledDesign& design)
    {
        systemverilog_.reserve(design.systemverilog_hir.units().size());
        for (const auto& unit : design.systemverilog_hir.units()) {
            systemverilog_.emplace(unit.id.value(), &unit);
        }
        vhdl_.reserve(design.vhdl_hir.units().size());
        for (const auto& unit : design.vhdl_hir.units()) {
            vhdl_.emplace(unit.id.value(), &unit);
        }
    }

    [[nodiscard]] const sv::Unit* systemverilog(const UnitId id) const
    {
        const auto found = systemverilog_.find(id.value());
        const auto* const result
            = found == systemverilog_.end() ? nullptr : found->second;
        return result;
    }

    [[nodiscard]] const vhdl::Unit* vhdl(const UnitId id) const
    {
        const auto found = vhdl_.find(id.value());
        const auto* const result
            = found == vhdl_.end() ? nullptr : found->second;
        return result;
    }

private:
    std::unordered_map<std::uint32_t, const sv::Unit*> systemverilog_;
    std::unordered_map<std::uint32_t, const vhdl::Unit*> vhdl_;
};

UnitKey unit_key(const HirUnitLookup& hir, const Unit& unit)
{
    const auto language = unit.language == Language::verilog
        ? Language::system_verilog
        : unit.language;
    const auto library = unit.language == Language::vhdl
        ? support::ascii_lower(normalized_library(unit.library))
        : std::string { normalized_library(unit.library) };
    // Decoded bundles are not required to have passed through the parser's
    // canonical spelling path. Normalize VHDL basic identifiers here while
    // preserving the case-sensitive payload of extended identifiers.
    const auto* const vhdl_unit
        = unit.language == Language::vhdl ? hir.vhdl(unit.id) : nullptr;
    // An extended identifier is distinct from every basic identifier
    // (IEEE 1076-2008 15.4.3): `\ctx\` and `ctx` are two library units.
    const auto name = unit.language == Language::vhdl
        ? vhdl_reference_name(unit.name,
              vhdl_unit != nullptr && vhdl_unit->extended_name)
        : unit.name;
    auto secondary_name = unit.language == Language::vhdl
        ? vhdl_reference_name(unit.secondary_name,
              vhdl_unit != nullptr && vhdl_unit->extended_primary_name)
        : unit.secondary_name;
    // A compiler-served unit is one per edition: the editions' copies of a
    // package coexist in a design that mixes editions (owner 11-23).
    if (vhdl_unit != nullptr && !vhdl_unit->standard_package_revision.empty()) {
        secondary_name += '\x01';
        secondary_name += vhdl_unit->standard;
    }
    return {
        language,
        unit.kind,
        library,
        name,
        secondary_name,
    };
}

using UdpKey = std::tuple<Language, std::string, std::string>;

UdpKey udp_key(const sv::UdpDeclaration& declaration)
{
    return { declaration.language,
        std::string { normalized_library(declaration.library) },
        declaration.name };
}

bool is_external_unit(const HirUnitLookup& hir, const Unit& unit)
{
    if (unit.language != Language::verilog
        && unit.language != Language::system_verilog) {
        return false;
    }
    const auto* const hir_unit = hir.systemverilog(unit.id);
    return hir_unit != nullptr && hir_unit->external;
}

const Unit* reference_owner(
    const CompiledDesign& design, const CompiledReference& reference)
{
    if (!reference.owner.valid()
        || reference.owner.value() >= design.semantics.units().size()) {
        return nullptr;
    }
    return &design.semantics.units()[reference.owner.value()];
}

bool reference_kind_matches(
    const CompiledReferenceKind kind, const Unit& unit)
{
    switch (kind) {
    case CompiledReferenceKind::package:
    case CompiledReferenceKind::import:
        return unit.kind == UnitKind::systemverilog_package
            || unit.kind == UnitKind::vhdl_package;
    case CompiledReferenceKind::entity:
        return unit.kind == UnitKind::vhdl_entity;
    case CompiledReferenceKind::architecture:
        return unit.kind == UnitKind::vhdl_architecture;
    case CompiledReferenceKind::module:
    case CompiledReferenceKind::bind:
        return unit.kind == UnitKind::verilog_module
            || unit.kind == UnitKind::systemverilog_interface
            || unit.kind == UnitKind::systemverilog_program;
    case CompiledReferenceKind::configuration:
        return unit.kind == UnitKind::vhdl_configuration
            || unit.kind == UnitKind::systemverilog_configuration;
    case CompiledReferenceKind::context:
        return unit.kind == UnitKind::vhdl_context;
    case CompiledReferenceKind::class_declaration:
        return false;
    }
    return false;
}

bool reference_name_matches(
    const CompiledDesign& design, const HirUnitLookup& hir,
    const CompiledReference& reference, const Unit& unit)
{
    if (!reference_kind_matches(reference.kind, unit)) {
        return false;
    }
    const auto vhdl = unit.language == Language::vhdl;
    const auto equals = [&](const std::string_view left,
                            const std::string_view right) {
        return vhdl ? same_vhdl_identifier(left, right) : left == right;
    };
    // VHDL `work` denotes the library of the unit naming it (IEEE
    // 1076-2008 13.2).
    auto library = normalized_library(reference.library);
    if (vhdl && same_vhdl_identifier(library, "work")) {
        if (const auto* owner = reference_owner(design, reference);
            owner != nullptr && owner->language == Language::vhdl) {
            library = normalized_library(owner->library);
        }
    }
    if (!equals(normalized_library(unit.library), library)) {
        return false;
    }
    if (unit.kind == UnitKind::vhdl_context) {
        const auto* const context = hir.vhdl(unit.id);
        return context != nullptr
            && vhdl::unit_name_matches(*context, reference.name);
    }
    if (unit.kind == UnitKind::vhdl_package) {
        const auto* const package = hir.vhdl(unit.id);
        return package != nullptr
            && vhdl::unit_name_matches(*package, reference.name)
            && (reference.secondary_name.empty()
                || equals(unit.secondary_name, reference.secondary_name));
    }
    // A VHDL unit stores its decoded names with extended flags; a reference
    // names it in the lexical form (an extended identifier as written), so
    // the two compare as identities (IEEE 1076-2008 15.4.3; gate BE H6 risk
    // probe v09).
    if (vhdl) {
        if (const auto* const record = hir.vhdl(unit.id)) {
            if (unit.kind == UnitKind::vhdl_architecture) {
                return !reference.secondary_name.empty()
                    && support::vhdl_name_matches_spelling(
                        record->primary_name, record->extended_primary_name,
                        reference.name)
                    && support::vhdl_name_matches_spelling(record->name,
                        record->extended_name, reference.secondary_name);
            }
            return vhdl::unit_name_matches(*record, reference.name)
                && (reference.secondary_name.empty()
                    || equals(unit.secondary_name, reference.secondary_name));
        }
    }
    if (unit.kind == UnitKind::vhdl_architecture) {
        return equals(unit.secondary_name, reference.name)
            && !reference.secondary_name.empty()
            && equals(unit.name, reference.secondary_name);
    }
    return equals(unit.name, reference.name)
        && (reference.secondary_name.empty()
            || equals(unit.secondary_name, reference.secondary_name));
}

// Class declarations by declaration identity, canonical identity, and
// name, so resolving each class reference is a lookup instead of a scan
// (with an identity string built per class) over every class.
class ClassReferenceIndex {
public:
    explicit ClassReferenceIndex(const CompiledDesign& design)
    {
        for (const auto& declaration : design.systemverilog_hir.classes()) {
            by_identity_[sv::class_declaration_identity(declaration)]
                .push_back(&declaration);
            by_identity_[declaration.canonical_identity]
                .push_back(&declaration);
            by_name_[declaration.name].push_back(&declaration);
        }
        units_by_file_ = first_units_by_file(design);
    }

    [[nodiscard]] std::optional<UnitId> resolve(
        const CompiledDesign& design,
        const CompiledReference& reference) const
    {
        const auto& index = reference.secondary_name.empty()
            ? by_name_ : by_identity_;
        const auto found = index.find(reference.secondary_name.empty()
                ? reference.name : reference.secondary_name);
        if (found == index.end()) {
            return std::nullopt;
        }
        // A declaration whose identity equals its canonical identity is
        // listed twice; the reference resolves only to a unique class.
        const auto* selected = found->second.front();
        if (std::ranges::any_of(found->second,
                [&](const auto* candidate) { return candidate != selected; })) {
            return std::nullopt;
        }
        return compiled_class_owner(design, *selected, units_by_file_);
    }

private:
    std::unordered_map<std::string,
        std::vector<const sv::ClassDeclaration*>> by_identity_;
    std::unordered_map<std::string,
        std::vector<const sv::ClassDeclaration*>> by_name_;
    FirstUnitByFile units_by_file_;
};

// Resolves references to the units of one design (gate BD2 E1 R1: a lookup
// by name instead of a scan of every unit per reference). Built once per
// pass over a design whose units and HIR units are not changing. Units are
// bucketed by the folded text a reference's name can match: the unit name
// (the secondary name for an architecture; the HIR unit name too for a
// VHDL package or context, which match through the HIR record). A
// reference visits only the units of its buckets, in unit order, with the
// predicate and selection of the scan it replaces.
class UnitReferenceResolver {
public:
    explicit UnitReferenceResolver(const CompiledDesign& design)
        : design_(design)
        , hir_(design)
    {
        const auto& units = design.semantics.units();
        for (std::uint32_t position = 0; position < units.size();
            ++position) {
            const auto& unit = units[position];
            add(unit.kind == UnitKind::vhdl_architecture
                    ? unit.secondary_name
                    : unit.name,
                position);
            if (unit.kind == UnitKind::vhdl_package
                || unit.kind == UnitKind::vhdl_context) {
                if (const auto* const record = hir_.vhdl(unit.id)) {
                    add(record->name, position);
                }
            }
        }
    }

    // The unit of the reference; verify mode checks the by-name buckets
    // (with the selection predicate on top) against the scan of every unit.
    [[nodiscard]] std::optional<UnitId> resolve(
        const CompiledReference& reference) const
    {
        return semantic::checked_find(
            "compiled_design_linker.cpp:UnitReferenceResolver::resolve: unit "
            "by reference",
            [&] { return resolve_indexed(reference); },
            [&] { return resolve_by_scan(reference); });
    }

private:
    [[nodiscard]] std::optional<UnitId> resolve_indexed(
        const CompiledReference& reference) const
    {
        // Class references resolve through ClassReferenceIndex, the only
        // route that passes them; a unit never matches one.
        if (reference.kind == CompiledReferenceKind::class_declaration) {
            return std::nullopt;
        }
        std::vector<std::uint32_t> candidates;
        collect(support::ascii_lower(reference.name), candidates);
        if (support::is_extended_vhdl_identifier(reference.name)) {
            collect(support::ascii_lower(
                        support::decode_vhdl_identifier(reference.name)),
                candidates);
        }
        std::ranges::sort(candidates);
        candidates.erase(std::unique(candidates.begin(), candidates.end()),
            candidates.end());
        const auto& units = design_.semantics.units();
        const auto* owner = reference_owner(design_, reference);
        const auto matches = [&](const Unit& unit) {
            if (!reference_name_matches(design_, hir_, reference, unit)) {
                return false;
            }
            if (owner == nullptr) {
                return true;
            }
            if (owner->language == Language::vhdl) {
                return unit.language == Language::vhdl;
            }
            return unit.language == Language::verilog
                || unit.language == Language::system_verilog;
        };
        const Unit* selected = nullptr;
        auto ambiguous = false;
        auto matched_vhdl_package_declaration = false;
        auto matched_vhdl_package_body = false;
        const auto vhdl_package_declaration = [&](const Unit& unit) {
            if (unit.kind != UnitKind::vhdl_package) {
                return false;
            }
            const auto* const record = hir_.vhdl(unit.id);
            return record != nullptr && record->primary_name.empty();
        };
        for (const auto position : candidates) {
            const auto& unit = units[position];
            if (!matches(unit)) {
                continue;
            }
            const auto definition = !is_external_unit(hir_, unit);
            if (selected == nullptr) {
                selected = &unit;
                if (unit.kind == UnitKind::vhdl_package) {
                    const auto declaration = vhdl_package_declaration(unit);
                    matched_vhdl_package_declaration = declaration;
                    matched_vhdl_package_body = !declaration;
                }
                continue;
            }
            const auto selected_definition
                = !is_external_unit(hir_, *selected);
            if (definition && !selected_definition) {
                selected = &unit;
                ambiguous = false;
            } else if (definition == selected_definition) {
                const auto package_pair
                    = reference.kind == CompiledReferenceKind::package
                        || reference.kind == CompiledReferenceKind::import;
                if (package_pair && unit.kind == UnitKind::vhdl_package
                    && selected->kind == UnitKind::vhdl_package) {
                    const auto declaration = vhdl_package_declaration(unit);
                    auto& matched = declaration
                        ? matched_vhdl_package_declaration
                        : matched_vhdl_package_body;
                    if (matched) {
                        ambiguous = true;
                    } else {
                        matched = true;
                    }
                    if (declaration) {
                        selected = &unit;
                    }
                } else {
                    ambiguous = true;
                }
            }
        }
        const auto result = selected != nullptr && !ambiguous
            ? std::optional<UnitId> { selected->id }
            : std::nullopt;
        return result;
    }

    // The 2ca63ec8 resolve_reference body (class references never reach
    // the resolver: resolve returns nullopt for them).
    [[nodiscard]] std::optional<UnitId> resolve_by_scan(
        const CompiledReference& reference) const
    {
        if (reference.kind == CompiledReferenceKind::class_declaration) {
            return std::nullopt;
        }
        const auto* owner = reference_owner(design_, reference);
        const auto matches = [&](const Unit& unit) {
            if (!reference_name_matches(design_, hir_, reference, unit)) {
                return false;
            }
            if (owner == nullptr) {
                return true;
            }
            if (owner->language == Language::vhdl) {
                return unit.language == Language::vhdl;
            }
            return unit.language == Language::verilog
                || unit.language == Language::system_verilog;
        };
        const Unit* selected = nullptr;
        auto ambiguous = false;
        auto matched_vhdl_package_declaration = false;
        auto matched_vhdl_package_body = false;
        const auto vhdl_package_declaration = [&](const Unit& unit) {
            if (unit.kind != UnitKind::vhdl_package) {
                return false;
            }
            const auto record = std::ranges::find(
                design_.vhdl_hir.units(), unit.id, &vhdl::Unit::id);
            return record != design_.vhdl_hir.units().end()
                && record->primary_name.empty();
        };
        for (const auto& unit : design_.semantics.units()) {
            if (!matches(unit)) {
                continue;
            }
            const auto definition = !is_external_unit(hir_, unit);
            if (selected == nullptr) {
                selected = &unit;
                if (unit.kind == UnitKind::vhdl_package) {
                    const auto declaration = vhdl_package_declaration(unit);
                    matched_vhdl_package_declaration = declaration;
                    matched_vhdl_package_body = !declaration;
                }
                continue;
            }
            const auto selected_definition
                = !is_external_unit(hir_, *selected);
            if (definition && !selected_definition) {
                selected = &unit;
                ambiguous = false;
            } else if (definition == selected_definition) {
                const auto package_pair
                    = reference.kind == CompiledReferenceKind::package
                        || reference.kind == CompiledReferenceKind::import;
                if (package_pair && unit.kind == UnitKind::vhdl_package
                    && selected->kind == UnitKind::vhdl_package) {
                    const auto declaration = vhdl_package_declaration(unit);
                    auto& matched = declaration
                        ? matched_vhdl_package_declaration
                        : matched_vhdl_package_body;
                    if (matched) {
                        ambiguous = true;
                    } else {
                        matched = true;
                    }
                    if (declaration) {
                        selected = &unit;
                    }
                } else {
                    ambiguous = true;
                }
            }
        }
        return selected != nullptr && !ambiguous
            ? std::optional<UnitId> { selected->id }
            : std::nullopt;
    }

    void add(const std::string_view name, const std::uint32_t position)
    {
        auto& bucket = by_name_[support::ascii_lower(name)];
        if (bucket.empty() || bucket.back() != position) {
            bucket.push_back(position);
        }
    }

    void collect(const std::string& key,
        std::vector<std::uint32_t>& candidates) const
    {
        if (const auto found = by_name_.find(key); found != by_name_.end()) {
            candidates.insert(candidates.end(), found->second.begin(),
                found->second.end());
        }
    }

    const CompiledDesign& design_;
    HirUnitLookup hir_;
    std::unordered_map<std::string, std::vector<std::uint32_t>> by_name_;
};

std::string vhdl_architecture_primary_profile_error(
    const CompiledDesign& design)
{
    constexpr std::string_view strict_profile {
        "fsim-synopsys-ieee-compat-v2"
    };
    constexpr std::string_view legacy_profile {
        "fsim-synopsys-ieee-compat-v2,"
        "legacy-unprotected-shared-variable"
    };
    const HirUnitLookup hir { design };
    for (const auto& reference : design.references()) {
        if (reference.kind != CompiledReferenceKind::entity
            || !reference.target) {
            continue;
        }
        const auto* const architecture = hir.vhdl(reference.owner);
        const auto* const entity = hir.vhdl(*reference.target);
        if (architecture == nullptr || entity == nullptr
            || architecture->kind != vhdl::UnitKind::architecture
            || entity->kind != vhdl::UnitKind::entity) {
            continue;
        }
        const auto compatible_profiles =
            architecture->compatibility_profile
                    == entity->compatibility_profile
            || (entity->compatibility_profile == strict_profile
                && architecture->compatibility_profile == legacy_profile)
            || (entity->compatibility_profile == legacy_profile
                && architecture->compatibility_profile == strict_profile);
        // Every edition mixes (owner 11-23): an instantiated entity meets
        // the instantiating architecture at its ports, either edition; an
        // entity's own architecture depends on it, so it is analyzed under
        // the entity's edition or a newer one (an older unit never depends
        // on a newer user unit). Four-digit years order as text.
        const auto own_architecture
            = normalized_library(architecture->library) == normalized_library(entity->library)
            && vhdl_reference_name(architecture->primary_name, architecture->extended_primary_name)
                == vhdl_reference_name(entity->name, entity->extended_name);
        const auto editions_mix = !own_architecture
            || architecture->standard.empty() || entity->standard.empty()
            || architecture->standard >= entity->standard;
        if (editions_mix && compatible_profiles) {
            continue;
        }
        return "VHDL entity '"
            + std::string { normalized_library(entity->library) }
            + "." + entity->name + "' was analyzed as "
            + entity->standard + " with compatibility profile '"
            + entity->compatibility_profile + "' but architecture '"
            + architecture->name + "' uses " + architecture->standard
            + " with compatibility profile '"
            + architecture->compatibility_profile + "'";
    }
    return { };
}

void resolve_linked_vhdl_architecture_names(CompiledDesign& design)
{
    // Names are resolved by compile-time analysis (12.3, 12.4) and the
    // operations by its typing (12.5), never here by spelling (gate BD2 K3):
    // the link keeps their stored results (rebound by the anchors) and
    // derives only the native operator family of an operation typing
    // decided, from the declaration typing selected. A unit no analysis
    // stamped (a compiler-served context, which has no expressions) gets
    // no annotation.
    const auto resolve_annotations = [&] {
        std::vector<CompiledVhdlExpressionAnnotation> annotations;
        const auto& expressions = design.vhdl_hir.expressions();
        annotations.reserve(expressions.size());
        for (const auto& expression : expressions) {
            CompiledVhdlExpressionAnnotation annotation;
            annotation.expression = expression.id;
            const bool operation = expression.kind == vhdl::ExpressionKind::unary
                || expression.kind == vhdl::ExpressionKind::binary;
            const auto* declaration = operation && expression.resolved_declaration
                ? design.vhdl_hir.find_declaration(*expression.resolved_declaration)
                : nullptr;
            const auto* entry = declaration == nullptr
                ? nullptr
                : vhdl_native_of(*declaration);
            if (entry != nullptr) {
                annotation.builtin_operator = vhdl_native_operator(*entry);
            }
            annotations.push_back(std::move(annotation));
        }
        return annotations;
    };

    auto annotations = resolve_annotations();
    if (design.apply_linked_vhdl_expression_annotations(annotations)) {
        return;
    }

    // A stale lookup cache can be used safely through the resolver's linear
    // fallback, but refresh before retrying so the linker keeps its usual
    // indexed-resolution behavior.
    design.refresh_lookup_indexes();
    annotations = resolve_annotations();
    if (design.apply_linked_vhdl_expression_annotations(annotations)) {
        return;
    }

    // This is only a defensive path for a malformed identity sequence. Do
    // not restore the revision stamp unless the scoped API proves its
    // contract; finish through an ordinary mutation and full index rebuild.
    auto& expressions = design.vhdl_hir.mutable_expressions();
    for (std::size_t position = 0;
        position < std::min(expressions.size(), annotations.size());
        ++position) {
        auto& expression = expressions[position];
        auto& annotation = annotations[position];
        if (expression.id != annotation.expression) {
            continue;
        }
        expression.builtin_operator = annotation.builtin_operator;
    }
    design.refresh_lookup_indexes();
}

// Projecting one library drops type identities owned by another, so a
// type whose subtype indications name a type from a different library (for
// example `subtype t is complex` or `array (natural range <>) of complex`
// under `use ieee.math_complex.all`) loses its model type. Rebind those
// marks in the declaring unit once every library is linked, restoring the
// subtype chain and element types (IEEE 1076-2008 5.3, 6.3). The marks are
// bound from what compile-time analysis stored (the anchors rebound before
// this pass, then the written mark's selection), never by their spelling
// (gate BD2 K3): a unit no analysis stamped keeps its marks as they are
// (analysis derives them when it analyzes the unit, 6.3).
void resolve_linked_vhdl_type_marks(CompiledDesign& design)
{
    enum class Slot : std::uint8_t { base, element, record_element, designated };
    struct Rebound {
        std::size_t type { };
        Slot slot { };
        std::size_t element { };
        TypeId target;
    };
    std::vector<Rebound> rebound;
    const auto& types = design.vhdl_hir.types();
    for (std::size_t position = 0; position < types.size(); ++position) {
        const auto& type = types[position];
        const auto declaration = design.find_declaration(type.declaration);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->scope.valid()
            || declaration->vhdl->scope.value()
                >= design.semantics.scopes().size()) {
            continue;
        }
        const auto scope = declaration->vhdl->scope;
        // Analysis stored every type mark of the unit's type definitions
        // (12.3, 12.4; the walk visits base, element, record element and
        // designated indications, and the stamp anchors their cross-unit
        // selections and model types).
        const auto rebind = [&](const vhdl::SubtypeIndication& subtype,
                                const Slot slot, const std::size_t element) {
            if (subtype.type_mark.target.valid()
                || subtype.type_mark.spelling.empty()) {
                return;
            }
            // The analyzed mark names its declaration (12.3, 12.4; anchored
            // across libraries): a subtype or alias of a type visible only
            // through a context reference (13.4) binds to that type without
            // looking its spelling up again.
            if (subtype.written_type_mark && subtype.written_type_mark->analyzed
                && subtype.written_type_mark->selected) {
                const auto marked = design.find_declaration(
                    *subtype.written_type_mark->selected);
                if (marked && marked->vhdl != nullptr
                    && marked->vhdl->declared_type
                    && *marked->vhdl->declared_type != type.id) {
                    rebound.push_back(
                        { position, slot, element, *marked->vhdl->declared_type });
                    return;
                }
            }
            // Any other analyzed mark of a declared type: the type analysis
            // stored (a 4.9 copy followed to its actual), never its spelling
            // again (K3 type_of_mark).
            if (subtype.written_type_mark && subtype.written_type_mark->analyzed) {
                const CompiledDesignResolver resolver {
                    design, design.semantics.scopes()[scope.value()].unit
                };
                const auto stored = resolver.stored_vhdl_type_identity(
                    *subtype.written_type_mark, scope);
                if (stored && stored->type) {
                    if (*stored->type != type.id) {
                        rebound.push_back({ position, slot, element, *stored->type });
                    }
                    return;
                }
            }
            // Any other mark is decided by what analysis stored: a STANDARD
            // row (16.3) is its own identity and has no model type to bind;
            // a mark the projection left unanalyzed selects a declaration of
            // a library unit outside this part of the link, whose anchor the
            // link holding that unit binds (13.5). None is looked up by its
            // spelling.
        };
        if (type.form == vhdl::TypeForm::subtype
            || type.form == vhdl::TypeForm::alias) {
            rebind(type.base, Slot::base, 0U);
        }
        if (type.element_subtype) {
            rebind(*type.element_subtype, Slot::element, 0U);
        }
        for (std::size_t element = 0; element < type.record_elements.size();
            ++element) {
            rebind(type.record_elements[element].subtype,
                Slot::record_element, element);
        }
        if (type.designated_subtype) {
            rebind(*type.designated_subtype, Slot::designated, 0U);
        }
    }
    if (rebound.empty()) {
        return;
    }
    auto& mutable_types = design.vhdl_hir.mutable_types();
    auto& declarations = design.vhdl_hir.mutable_declarations();
    // Declaration positions by id (BD2 E1 R1: a local map, built once; the
    // loop writes no key field and appends nothing).
    std::unordered_multimap<std::uint32_t, std::size_t> declarations_by_id;
    declarations_by_id.reserve(declarations.size());
    for (std::size_t position = 0; position < declarations.size();
        ++position) {
        declarations_by_id.emplace(declarations[position].id.value(), position);
    }
    for (const auto& entry : rebound) {
        auto& type = mutable_types[entry.type];
        switch (entry.slot) {
        case Slot::base:
            type.base.type_mark.target = entry.target;
            // The subtype declaration carries the same indication.
            {
                const auto [first, last]
                    = declarations_by_id.equal_range(type.declaration.value());
                for (auto at = first; at != last; ++at) {
                    auto& declaration = declarations[at->second];
                    if (declaration.subtype
                        && !declaration.subtype->type_mark.target.valid()
                        && declaration.subtype->type_mark.spelling
                            == type.base.type_mark.spelling) {
                        declaration.subtype->type_mark.target = entry.target;
                    }
                }
            }
            break;
        case Slot::element:
            type.element_subtype->type_mark.target = entry.target;
            break;
        case Slot::record_element:
            type.record_elements[entry.element].subtype.type_mark.target
                = entry.target;
            break;
        case Slot::designated:
            type.designated_subtype->type_mark.target = entry.target;
            break;
        }
    }
    design.refresh_lookup_indexes();
}

CompiledReference systemverilog_configuration_reference(
    const sv::Unit& owner, const CompiledReferenceKind kind,
    const std::string_view library, const std::string_view name,
    const SourceSpanId source)
{
    return {
        kind,
        owner.id,
        std::string { normalized_library(
            library.empty() ? owner.library : library) },
        std::string { name },
        {},
        source,
        std::nullopt,
    };
}

void append_systemverilog_configuration_references(
    std::vector<CompiledReference>& references, const sv::Unit& unit)
{
    if (!unit.configuration) {
        return;
    }
    for (const auto& design : unit.configuration->designs) {
        references.push_back(systemverilog_configuration_reference(
            unit, CompiledReferenceKind::module,
            design.library, design.cell, design.source));
    }
    for (const auto& rule : unit.configuration->rules) {
        if (rule.selection != sv::ConfigurationSelectionKind::use) {
            continue;
        }
        references.push_back(systemverilog_configuration_reference(
            unit,
            rule.use_configuration
                ? CompiledReferenceKind::configuration
                : CompiledReferenceKind::module,
            rule.use_library, rule.use_cell, rule.source));
    }
}

void link_systemverilog_configurations(CompiledDesign& design)
{
    const auto has_configurations = std::ranges::any_of(
        design.systemverilog_hir.units(),
        [](const sv::Unit& unit) { return unit.configuration.has_value(); });
    if (!has_configurations) {
        return;
    }
    auto& units = design.mutable_systemverilog().mutable_units();
    design.refresh_lookup_indexes();
    // Built once: the loop writes only configuration targets (not keys).
    const UnitReferenceResolver resolver { design };
    for (auto& unit : units) {
        if (!unit.configuration) {
            continue;
        }
        for (auto& configuration_design :
            unit.configuration->designs) {
            configuration_design.target = resolver.resolve(
                systemverilog_configuration_reference(
                            unit, CompiledReferenceKind::module,
                            configuration_design.library,
                            configuration_design.cell,
                            configuration_design.source));
        }
        for (auto& rule : unit.configuration->rules) {
            rule.target.reset();
            if (rule.selection
                != sv::ConfigurationSelectionKind::use) {
                continue;
            }
            rule.target = resolver.resolve(
                systemverilog_configuration_reference(
                            unit,
                            rule.use_configuration
                                ? CompiledReferenceKind::configuration
                                : CompiledReferenceKind::module,
                            rule.use_library, rule.use_cell,
                            rule.source));
        }
    }
}

std::pair<std::string_view, std::string_view> vhdl_entity_aspect(
    const vhdl::Name& name)
{
    const auto spelling = name.text();
    const auto close = spelling.find_last_not_of(" \t\r\n");
    if (close == std::string_view::npos || spelling[close] != ')') {
        return { spelling, { } };
    }
    const auto open = spelling.rfind('(', close);
    if (open == std::string_view::npos) {
        return { spelling, { } };
    }
    const auto entity = support::trim_ctype_whitespace(
        spelling.substr(0, open));
    const auto architecture = support::trim_ctype_whitespace(
        spelling.substr(open + 1U, close - open - 1U));
    if (entity.empty() || architecture.empty()) {
        return { spelling, { } };
    }
    return { entity, architecture };
}

void add_vhdl_entity_instance_references(
    std::vector<CompiledReference>& references, const UnitId owner,
    const std::string_view owner_library, const vhdl::Name& target,
    const SourceSpanId source)
{
    const auto [entity, architecture] = vhdl_entity_aspect(target);
    const auto [library, unit] = vhdl_reference_parts(entity, owner_library);
    references.push_back(CompiledReference {
        CompiledReferenceKind::entity,
        owner,
        library,
        unit,
        {},
        source,
        std::nullopt,
    });
    if (architecture.empty()) {
        return;
    }
    references.push_back(CompiledReference {
        CompiledReferenceKind::architecture,
        owner,
        library,
        unit,
        std::string { architecture },
        source,
        std::nullopt,
    });
}

void add_vhdl_use_reference(std::vector<CompiledReference>& references,
    const vhdl::Unit& owner, const vhdl::Name& name,
    const SourceSpanId source)
{
    const auto spelling = name.text();
    const auto parts = support::split_vhdl_selected_name(spelling);
    if (parts.size() < 2U) {
        return;
    }
    const auto library_prefix
        = vhdl::use_name_has_library_prefix(owner, parts.size(), parts[0]);
    if (library_prefix && parts.size() == 2U
        && same_vhdl_identifier(parts[1], "all")) {
        // `use lib.all` makes library contents visible and does not identify
        // one package unit for the compiled dependency graph.
        return;
    }
    const auto owner_library = owner.library.empty()
        ? std::string_view { "work" }
        : std::string_view { owner.library };
    const std::string library = library_prefix
            && !same_vhdl_identifier(parts[0], "work")
        ? std::string { parts[0] }
        : std::string { normalized_library(owner_library) };
    const auto package_name = library_prefix
        ? parts[1]
        : parts[0];
    references.push_back(CompiledReference {
        CompiledReferenceKind::package,
        owner.id,
        support::ascii_lower(library),
        vhdl_reference_name(package_name),
        {},
        source,
        std::nullopt,
    });
}

// The VHDL units of one design by library and name (gate BD2 E1 R1), built
// once per metadata pass: that pass appends references to the design, so
// its lookups use this local index, never a design accessor. Buckets keep
// table order. A key is the identifier's equivalence class: an extended
// identifier exactly, a basic one folded (same_vhdl_identifier).
class VhdlUnitIndex {
public:
    explicit VhdlUnitIndex(const CompiledDesign& design)
        : design_(design)
    {
        auto built = build(design);
        // Verify mode: the index built again from the HIR units.
        semantic::verify_index(
            "compiled_design_linker.cpp:VhdlUnitIndex: units by library and "
            "name",
            "linker-vhdl-units", built, [&] { return build(design); },
            [](auto& index) { perturb(index.entities); });
        entities_ = std::move(built.entities);
        architectures_ = std::move(built.architectures);
        packages_ = std::move(built.packages);
    }

    [[nodiscard]] const CompiledDesign& design() const noexcept
    {
        return design_;
    }

    // The entities of `library` (as normalized_library spells it) named
    // `name`.
    [[nodiscard]] std::span<const vhdl::Unit* const> entities(
        const std::string_view library, const std::string_view name) const
    {
        return bucket(entities_, key(library) + '\0' + key(name));
    }

    // The architectures of the entity `primary_name`.
    [[nodiscard]] std::span<const vhdl::Unit* const> architectures(
        const std::string_view library,
        const std::string_view primary_name) const
    {
        return bucket(
            architectures_, key(library) + '\0' + key(primary_name));
    }

    // The first package declaration (table order) of `library` that
    // `package_name` spells and that declares `member_name`.
    [[nodiscard]] const vhdl::Unit* package_declaring(
        const std::string_view library, const std::string_view package_name,
        const std::string_view member_name) const
    {
        const auto folded = support::ascii_lower(
            support::is_extended_vhdl_identifier(package_name)
                ? support::decode_vhdl_identifier(package_name)
                : std::string { package_name });
        // The first matching package of the bucket, in table order; verify
        // mode checks it against the scan of every VHDL unit.
        return semantic::checked_find(
            "compiled_design_linker.cpp:VhdlUnitIndex::package_declaring: "
            "package declaring a member",
            [&]() -> const vhdl::Unit* {
                for (const auto* const candidate : bucket(packages_, folded)) {
                    if (!vhdl::unit_name_matches(*candidate, package_name)
                        || !same_vhdl_identifier(
                            normalized_library(candidate->library), library)) {
                        continue;
                    }
                    if (members(*candidate).contains(key(member_name))) {
                        return candidate;
                    }
                }
                return nullptr;
            },
            [&]() -> const vhdl::Unit* {
                const auto found = std::ranges::find_if(
                    design_.vhdl_units(), [&](const vhdl::Unit& candidate) {
                        if (candidate.kind != vhdl::UnitKind::package
                            || !candidate.primary_name.empty()
                            || !vhdl::unit_name_matches(
                                candidate, package_name)
                            || !same_vhdl_identifier(
                                normalized_library(candidate.library),
                                library)) {
                            return false;
                        }
                        return std::ranges::any_of(candidate.declarations,
                            [&](const DeclarationId declaration_id) {
                                const auto declaration
                                    = design_.find_declaration(declaration_id);
                                return declaration
                                    && declaration->vhdl != nullptr
                                    && same_vhdl_identifier(
                                        declaration->vhdl->name, member_name);
                            });
                    });
                return found == design_.vhdl_units().end() ? nullptr : &*found;
            });
    }

private:
    using Buckets
        = std::unordered_map<std::string, std::vector<const vhdl::Unit*>>;

    struct Built {
        Buckets entities;
        Buckets architectures;
        Buckets packages;

        friend bool operator==(const Built&, const Built&) = default;
    };

    [[nodiscard]] static Built build(const CompiledDesign& design)
    {
        Built built;
        for (const auto& unit : design.vhdl_hir.units()) {
            const auto library = key(normalized_library(unit.library));
            if (unit.kind == vhdl::UnitKind::entity) {
                built.entities[library + '\0' + key(unit.name)].push_back(
                    &unit);
            } else if (unit.kind == vhdl::UnitKind::architecture) {
                built.architectures[library + '\0' + key(unit.primary_name)]
                    .push_back(&unit);
            } else if (unit.kind == vhdl::UnitKind::package
                && unit.primary_name.empty()) {
                built.packages[support::ascii_lower(unit.name)].push_back(
                    &unit);
            }
        }
        return built;
    }

    // What a faulty builder would leave: one bucket dropped, or a bucket
    // with no unit when the table is empty.
    static void perturb(Buckets& buckets)
    {
        if (buckets.empty()) {
            buckets.try_emplace(std::string { });
        } else {
            buckets.erase(buckets.begin());
        }
    }

    [[nodiscard]] static std::string key(const std::string_view name)
    {
        return support::is_extended_vhdl_identifier(name)
            ? std::string { name }
            : support::ascii_lower(name);
    }

    [[nodiscard]] static std::span<const vhdl::Unit* const> bucket(
        const Buckets& buckets, const std::string& wanted)
    {
        const auto found = buckets.find(wanted);
        return found == buckets.end()
            ? std::span<const vhdl::Unit* const> { }
            : std::span<const vhdl::Unit* const> { found->second };
    }

    // The keys of the names a unit declares directly.
    [[nodiscard]] const std::unordered_set<std::string>& members(
        const vhdl::Unit& unit) const
    {
        const auto [at, inserted] = members_.try_emplace(&unit);
        if (inserted) {
            for (const auto id : unit.declarations) {
                const auto declaration = design_.find_declaration(id);
                if (declaration && declaration->vhdl != nullptr) {
                    at->second.insert(key(declaration->vhdl->name));
                }
            }
        }
        return at->second;
    }

    const CompiledDesign& design_;
    Buckets entities_;
    Buckets architectures_;
    Buckets packages_;
    mutable std::unordered_map<const vhdl::Unit*,
        std::unordered_set<std::string>>
        members_;
};

void add_vhdl_selected_package_reference(const VhdlUnitIndex& units,
    std::vector<CompiledReference>& references, const UnitId owner,
    const std::string_view owner_library,
    const vhdl::Expression& expression)
{
    if (expression.kind != vhdl::ExpressionKind::name
        && (expression.kind != vhdl::ExpressionKind::call
            || !expression.referenced_name)) {
        return;
    }
    const auto raw_spelling = expression.referenced_name
        ? std::string_view { expression.referenced_name->spelling }
        : std::string_view { };
    const auto has_extended_identifier
        = raw_spelling.find('\\') != std::string_view::npos;
    const auto spelling = has_extended_identifier
        ? raw_spelling
        : expression.referenced_name
                && !expression.referenced_name->canonical.empty()
            ? std::string_view { expression.referenced_name->canonical }
            : std::string_view { expression.text };
    const auto parts = support::split_vhdl_selected_name(spelling);
    if (parts.size() < 2U) {
        return;
    }
    // `lib.pkg.member` or `pkg.member`, either followed by selections within
    // the member (a protected method or record element of a package object,
    // IEEE 1076-2008 8.3); the library-qualified reading is tried first.
    const auto add = [&](const bool qualified) {
        const auto specified_library = qualified
            ? parts[0]
            : normalized_library(owner_library);
        const auto library = same_vhdl_identifier(specified_library, "work")
            ? normalized_library(owner_library)
            : specified_library;
        const auto package_name = qualified ? parts[1] : parts[0];
        const auto member_name = qualified ? parts[2] : parts[1];
        if (units.package_declaring(library, package_name, member_name)
            == nullptr) {
            return false;
        }
        references.push_back(CompiledReference {
            CompiledReferenceKind::package,
            owner,
            support::ascii_lower(library),
            vhdl_reference_name(package_name),
            {},
            expression.source,
            std::nullopt,
        });
        return true;
    };
    if (parts.size() < 3U || !add(true)) {
        add(false);
    }
}

// A name or call normalization folded into a literal keeps the declaration
// it denoted (vhdl::Expression::folded_from): the unit still depends on the
// package declaring it (IEEE 1076-2019 13.5), by its stored identity (the
// folded node has no name left to read).
void add_vhdl_folded_package_reference(const CompiledDesign& design,
    std::vector<CompiledReference>& references, const UnitId owner,
    const vhdl::Expression& expression)
{
    if (!expression.folded_from) {
        return;
    }
    const auto& model = design.semantics;
    const auto declaration = *expression.folded_from;
    if (!declaration.valid()
        || declaration.value() >= model.declarations().size()) {
        return;
    }
    const auto scope = model.declarations()[declaration.value()].scope;
    if (!scope.valid() || scope.value() >= model.scopes().size()) {
        return;
    }
    const auto unit_id = model.scopes()[scope.value()].unit;
    if (!unit_id.valid() || unit_id == owner) {
        return;
    }
    const auto view = design.find_unit(unit_id);
    if (!view || view->vhdl == nullptr) {
        return;
    }
    const auto& unit = *view->vhdl;
    if (unit.kind != vhdl::UnitKind::package || !unit.primary_name.empty()) {
        return;
    }
    references.push_back(CompiledReference {
        CompiledReferenceKind::package,
        owner,
        std::string { normalized_library(unit.library) },
        vhdl_reference_name(unit.name, unit.extended_name),
        {},
        expression.source,
        std::nullopt,
    });
}

// A type mark that is an expanded name `lib.pkg.t` (IEEE 1076-2008 8.3)
// depends on package `pkg` even without a use clause naming it. Only a mark
// the source writes (SubtypeIndication::written_type_mark) names a package:
// the spelling of a subtype the front end made up (a type declaration's own,
// `<source path>:<line>:<name>`) is no name, and a source path with a dot in
// it would read as `lib.pkg.t` and store that path as a library.
void add_vhdl_type_mark_package_reference(
    std::vector<CompiledReference>& references, const vhdl::Unit& owner,
    const vhdl::SubtypeIndication& subtype)
{
    if (!subtype.written_type_mark) {
        return;
    }
    const auto& type_mark = subtype.type_mark;
    const auto parts = support::split_vhdl_selected_name(subtype.written_type_mark->spelling);
    if (parts.size() != 3U
        || !vhdl::use_name_has_library_prefix(owner, parts.size(), parts[0])) {
        return;
    }
    const auto owner_library = owner.library.empty()
        ? std::string_view { "work" }
        : std::string_view { owner.library };
    const auto library = same_vhdl_identifier(parts[0], "work")
        ? normalized_library(owner_library)
        : parts[0];
    references.push_back(CompiledReference {
        CompiledReferenceKind::package,
        owner.id,
        support::ascii_lower(library),
        vhdl_reference_name(parts[1]),
        {},
        type_mark.source,
        std::nullopt,
    });
}

void add_vhdl_context_reference(std::vector<CompiledReference>& references,
    const UnitId owner, const std::string_view owner_library,
    const vhdl::Name& name, const SourceSpanId source)
{
    const auto spelling = name.text();
    const auto parts = support::split_vhdl_selected_name(spelling);
    if (parts.size() < 2U) {
        return;
    }
    const auto specified_library = std::string_view {
        parts[parts.size() - 2U]
    };
    const auto library = same_vhdl_identifier(specified_library, "work")
        ? normalized_library(owner_library)
        : specified_library;
    references.push_back(CompiledReference {
        CompiledReferenceKind::context,
        owner,
        std::string { library },
        std::string { parts.back() },
        {},
        source,
        std::nullopt,
    });
}

void add_class_reference(std::vector<CompiledReference>& references,
    const UnitId owner, const std::string_view canonical_identity,
    const SourceSpanId source)
{
    if (canonical_identity.empty()) {
        return;
    }
    references.push_back(CompiledReference {
        CompiledReferenceKind::class_declaration,
        owner,
        reference_library(canonical_identity, "work"),
        reference_name(canonical_identity),
        std::string { canonical_identity },
        source,
        std::nullopt,
    });
}

void add_vhdl_default_architecture_references(
    const VhdlUnitIndex& units,
    std::vector<CompiledReference>& references, const UnitId owner,
    const std::string_view owner_library,
    const vhdl::BindingIndication& binding)
{
    const auto spelling = binding.entity.text();
    const auto parts = support::split_vhdl_selected_name(spelling);
    if (parts.empty() || parts.size() > 2U) {
        return;
    }

    const auto entity_name = parts.back();
    const bool extended = support::is_extended_vhdl_identifier(entity_name);
    if (extended) {
        return;
    }
    auto library = parts.size() == 2U
        ? std::string { parts.front() }
        : std::string { normalized_library(owner_library) };
    if (same_vhdl_identifier(library, "work")) {
        library = std::string { normalized_library(owner_library) };
    } else {
        library = std::string { normalized_library(library) };
    }

    const vhdl::Unit* primary { };
    const auto entities = units.entities(library, entity_name);
    const auto matching_entities = entities.size();
    for (const auto* const candidate : entities) {
        if (!candidate->extended_name) {
            primary = candidate;
        }
    }
    // The binding HIR stores the decoded name. Do not infer through a
    // basic/extended collision or an extended-only target when form has been
    // lost; only a unique basic entity can use the legacy reference matcher.
    if (matching_entities != 1U || primary == nullptr) {
        return;
    }

    std::vector<const vhdl::Unit*> architectures;
    for (const auto* const candidate :
        units.architectures(library, primary->name)) {
        // Do not partially close the candidate set through the legacy
        // name-only architecture matcher.
        if (candidate->extended_primary_name || candidate->extended_name) {
            return;
        }
        architectures.push_back(candidate);
    }
    for (const auto* architecture : architectures) {
        references.push_back(CompiledReference {
            CompiledReferenceKind::architecture,
            owner,
            library,
            vhdl_reference_name(primary->name),
            vhdl_reference_name(architecture->name),
            binding.source,
            std::nullopt,
        });
    }
}

void add_vhdl_binding_references(const VhdlUnitIndex& units,
    std::vector<CompiledReference>& references, const UnitId owner,
    const std::string_view owner_library,
    const vhdl::BindingIndication& binding)
{
    if (binding.kind == vhdl::BindingKind::entity) {
        add_vhdl_reference(references, CompiledReferenceKind::entity,
            owner, owner_library, binding.entity, binding.source);
        if (!binding.architecture.empty()) {
            add_vhdl_reference(references,
                CompiledReferenceKind::architecture, owner, owner_library,
                binding.entity, binding.source, binding.architecture);
        } else {
            add_vhdl_default_architecture_references(
                units, references, owner, owner_library, binding);
        }
    } else if (binding.kind == vhdl::BindingKind::configuration) {
        add_vhdl_reference(references, CompiledReferenceKind::configuration,
            owner, owner_library, binding.configuration, binding.source);
    }
}

void add_vhdl_block_references(const VhdlUnitIndex& units,
    std::vector<CompiledReference>& references, const UnitId owner,
    const std::string_view owner_library,
    const vhdl::BlockConfiguration& block);

void add_vhdl_component_references(const VhdlUnitIndex& units,
    std::vector<CompiledReference>& references, const UnitId owner,
    const std::string_view owner_library,
    const std::vector<vhdl::ComponentConfiguration>& components)
{
    for (const auto& component : components) {
        add_vhdl_binding_references(
            units, references, owner, owner_library, component.binding);
        if (component.block_configuration) {
            add_vhdl_block_references(
                units, references, owner, owner_library,
                *component.block_configuration);
        }
    }
}

void add_vhdl_block_references(const VhdlUnitIndex& units,
    std::vector<CompiledReference>& references, const UnitId owner,
    const std::string_view owner_library,
    const vhdl::BlockConfiguration& block)
{
    add_vhdl_component_references(
        units, references, owner, owner_library, block.components);
    for (const auto& child : block.blocks) {
        add_vhdl_block_references(
            units, references, owner, owner_library, child);
    }
}

bool can_append_count(const std::size_t destination,
    const std::size_t source)
{
    constexpr auto maximum
        = static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max());
    return destination <= maximum && source <= maximum
        && source <= maximum - destination;
}

bool relocation_fits(
    const ModelRecords& destination, const ModelRecords& source)
{
    return can_append_count(
               destination.source_files.size(), source.source_files.size())
        && can_append_count(
            destination.expansions.size(), source.expansions.size())
        && can_append_count(destination.source_spans.size(),
            source.source_spans.size())
        && can_append_count(
            destination.origins.size(), source.origins.size())
        && can_append_count(destination.units.size(), source.units.size())
        && can_append_count(destination.scopes.size(), source.scopes.size())
        && can_append_count(destination.declarations.size(),
            source.declarations.size())
        && can_append_count(destination.types.size(), source.types.size())
        && can_append_count(destination.values.size(), source.values.size())
        && can_append_count(destination.expression_identities.size(),
            source.expression_identities.size())
        && can_append_count(destination.statement_identities.size(),
            source.statement_identities.size())
        && can_append_count(
            destination.instances.size(), source.instances.size())
        && can_append_count(destination.process_identities.size(),
            source.process_identities.size());
}

using UnitDigests = std::map<UnitKey, std::uint64_t>;

// The frontend's content digest of a SystemVerilog unit; zero for any other.
std::uint64_t unit_content_digest(const HirUnitLookup& hir, const Unit& unit)
{
    const auto* const hir_unit = hir.systemverilog(unit.id);
    return hir_unit == nullptr ? std::uint64_t { } : hir_unit->content_digest;
}

// The units `design` defines that an earlier input already defined from the
// same content (a package in a header that several objects include). The
// link keeps the earlier copy; this input's uses of the copy's members
// become references to it.
std::vector<UnitId> identical_unit_copies(const CompiledDesign& design,
    const UnitDefinitions& units, const UnitDigests& digests)
{
    std::vector<UnitId> copies;
    const HirUnitLookup hir { design };
    for (const auto& unit : design.semantics.units()) {
        if (unit.kind == UnitKind::systemverilog_compilation_unit
            || is_external_unit(hir, unit)) {
            continue;
        }
        const auto key = unit_key(hir, unit);
        const auto registered = units.find(key);
        const auto digest = digests.find(key);
        const auto content = unit_content_digest(hir, unit);
        if (registered != units.end() && registered->second
            && digest != digests.end() && content != 0U
            && digest->second == content) {
            copies.push_back(unit.id);
        }
    }
    return copies;
}

bool register_definitions(const CompiledDesign& design,
    UnitDefinitions& units, UnitDigests& digests,
    std::set<std::string>& classes,
    std::set<UdpKey>& udps, std::string& error)
{
    const HirUnitLookup hir { design };
    for (const auto& unit : design.semantics.units()) {
        if (unit.kind == UnitKind::systemverilog_compilation_unit) {
            continue;
        }
        const auto definition = !is_external_unit(hir, unit);
        const auto key = unit_key(hir, unit);
        if (definition) {
            digests.try_emplace(key, unit_content_digest(hir, unit));
        }
        const auto [registered, inserted]
            = units.try_emplace(key, definition);
        if (!inserted && definition && registered->second) {
            error = "compiled-HIR unit collision for logical identity '"
                + std::string { normalized_library(unit.library) }
                + "." + unit.name + "'";
            // Two units with digests are copies that differ: two files
            // declare the unit, or a file several sources include changed
            // since one of them was compiled.
            if (const auto known = digests.find(key); known != digests.end()
                && known->second != 0U
                && unit_content_digest(hir, unit) != 0U) {
                error += "; the copies differ (two files declare it, or an "
                         "included file changed since one source was "
                         "compiled): recompile together every source that "
                         "includes it";
            }
            return false;
        }
        registered->second = registered->second || definition;
    }
    for (const auto& declaration : design.systemverilog_hir.classes()) {
        const auto identity = sv::class_declaration_identity(declaration);
        if (!identity.empty() && !classes.insert(identity).second) {
            error = "compiled-HIR class collision for logical identity '"
                + identity + "'";
            return false;
        }
    }
    for (const auto& declaration : design.systemverilog_hir.udps()) {
        if (!udps.insert(udp_key(declaration)).second) {
            error = "compiled-HIR UDP collision for logical identity '"
                + std::string { normalized_library(declaration.library) }
                + "." + declaration.name + "'";
            return false;
        }
    }
    return true;
}

using InputUnitKey = std::tuple<UnitKey, bool, std::string, std::string>;
using InputShapeKey = std::tuple<std::size_t, std::size_t, std::size_t,
    std::size_t, std::size_t, std::size_t, std::size_t, std::size_t,
    std::size_t, std::size_t, std::size_t, std::size_t, std::size_t>;
using CompiledInputOrderKey = std::tuple<std::vector<InputUnitKey>,
    std::vector<std::string>, std::vector<UdpKey>, InputShapeKey>;

CompiledInputOrderKey compiled_input_order_key(
    const CompiledDesign& design)
{
    std::vector<InputUnitKey> units;
    units.reserve(design.units().size());
    const HirUnitLookup hir { design };
    for (const auto& unit : design.units()) {
        std::string logical_name;
        std::string content_digest;
        if (unit.source.valid()
            && unit.source.value() < design.semantics.source_spans().size()) {
            const auto& span
                = design.semantics.source_spans()[unit.source.value()];
            logical_name = span.logical_name;
            if (span.file.valid()
                && span.file.value()
                    < design.semantics.source_files().size()) {
                content_digest = design.semantics.source_files()
                                     [span.file.value()]
                                         .content_digest;
            }
        }
        units.emplace_back(unit_key(hir, unit),
            is_external_unit(hir, unit),
            std::move(logical_name), std::move(content_digest));
    }
    std::ranges::sort(units);

    std::vector<std::string> classes;
    classes.reserve(design.systemverilog_hir.classes().size());
    for (const auto& declaration : design.systemverilog_hir.classes()) {
        classes.push_back(sv::class_declaration_identity(declaration));
    }
    std::ranges::sort(classes);

    std::vector<UdpKey> udps;
    udps.reserve(design.systemverilog_hir.udps().size());
    for (const auto& declaration : design.systemverilog_hir.udps()) {
        udps.push_back(udp_key(declaration));
    }
    std::ranges::sort(udps);

    const auto& records = design.semantics;
    return { std::move(units), std::move(classes), std::move(udps),
        InputShapeKey {
            records.source_files().size(), records.expansions().size(),
            records.source_spans().size(), records.origins().size(),
            records.units().size(), records.scopes().size(),
            records.declarations().size(), records.types().size(),
            records.values().size(), records.expression_identities().size(),
            records.statement_identities().size(), records.instances().size(),
            records.process_identities().size() } };
}

void append_systemverilog_package_uses(const CompiledDesign& design,
    std::vector<CompiledReference>& references)
{
    const auto& model = design.semantics;
    std::map<UnitId, const sv::Unit*> packages;
    // The packages by name, in unit id order (gate BD2 E1 R1).
    std::unordered_map<std::string_view, std::vector<const sv::Unit*>>
        packages_by_name;
    for (const auto& unit : design.systemverilog_units()) {
        if (unit.kind == sv::UnitKind::package)
            packages.emplace(unit.id, &unit);
    }
    for (const auto& [id, package] : packages) {
        (void)id;
        packages_by_name[package->name].push_back(package);
    }
    const auto append = [&](const ScopeId owner_scope,
                            const ScopeId provider_scope,
                            const SourceSpanId source) {
        if (!owner_scope.valid() || !provider_scope.valid()
            || owner_scope.value() >= model.scopes().size()
            || provider_scope.value() >= model.scopes().size())
            return;
        const auto owner = model.scopes()[owner_scope.value()].unit;
        const auto provider = model.scopes()[provider_scope.value()].unit;
        const auto selected = packages.find(provider);
        if (owner == provider || selected == packages.end())
            return;
        references.push_back({ CompiledReferenceKind::package, owner,
            selected->second->library, selected->second->name, { }, source,
            provider });
    };
    // A name written with `::` by its identifiers (gate BE R5): `p::x`
    // uses package p of the owner's library, `lib::p::x` (as analysis
    // bound it) package p of lib.
    const auto symbolic_use = [&](const ScopeId scope,
                                  const support::ScopedName& path,
                                  const SourceSpanId source) {
        if (!scope.valid() || scope.value() >= model.scopes().size())
            return;
        const auto owner = model.scopes()[scope.value()].unit;
        if (!owner.valid() || owner.value() >= model.units().size())
            return;
        if (!path.scoped())
            return;
        const auto explicit_library = path.size() >= 3U;
        const auto library = explicit_library
            ? std::string_view { path.first() }
            : std::string_view { model.units()[owner.value()].library };
        const auto name = explicit_library
            ? std::string_view { path.components[1U] }
            : std::string_view { path.first() };
        const sv::Unit* selected { };
        const auto named = packages_by_name.find(name);
        if (named != packages_by_name.end()) {
            for (const auto* package : named->second) {
                if (package->library == library) {
                    selected = package;
                    break;
                }
            }
            // Without an explicit library the one package of the name.
            if (selected == nullptr && !explicit_library) {
                if (named->second.size() != 1U) {
                    return;
                }
                selected = named->second.front();
            }
        }
        if (selected != nullptr)
            append(scope, selected->scope, source);
    };
    const auto type_target = [&](const ScopeId scope,
                                 const semantic::TypeReference& type,
                                 const support::ScopedName& written) {
        if (type.target.valid() && type.target.value() < model.types().size())
            append(scope, model.types()[type.target.value()].scope, type.source);
        symbolic_use(scope, written, type.source);
    };
    const auto type_use = [&](const auto& self, const ScopeId scope,
                              const sv::TypeReference& type) -> void {
        type_target(scope, type.target, sv::type_target_path(type));
        if (type.associative_index) {
            const auto& metadata = type.associative_index_metadata;
            type_target(scope, *type.associative_index,
                metadata && !metadata->target_components.empty()
                    ? support::ScopedName { metadata->target_components }
                    : support::ScopedName { });
        }
        for (const auto& element : type.container_element_types)
            self(self, scope, element);
        for (const auto& actual : type.interface_parameter_actuals) {
            if (actual.type)
                self(self, scope, *actual.type);
        }
        for (const auto& owner : type.class_owner)
            self(self, scope, owner);
    };
    // `task_method` is the method identity a marked task callee names: the
    // method's declaration stands in for the (empty) name then (gate BE
    // R5: the identity is never split).
    const auto name_use = [&](const ScopeId scope, const sv::Name& name,
                              const SourceSpanId source,
                              const std::string_view task_method = { }) {
        const auto declaration_use = [&](const DeclarationId id) {
            if (id.valid() && id.value() < model.declarations().size())
                append(scope, model.declarations()[id.value()].scope, source);
        };
        if (task_method.empty()) {
            symbolic_use(scope, sv::scope_path(name), source);
        } else {
            const auto& classes = design.systemverilog_hir.classes();
            for (const auto& member :
                design.systemverilog_class_methods_with_identity(task_method)) {
                const auto& owner = classes[member.class_position];
                if (member.member_position < owner.methods.size())
                    declaration_use(
                        owner.methods[member.member_position].declaration);
            }
        }
        if (name.selected)
            declaration_use(*name.selected);
        for (const auto id : name.overloads)
            declaration_use(id);
    };
    for (const auto& expression : design.systemverilog_hir.expressions()) {
        if (expression.referenced_name)
            name_use(expression.scope, *expression.referenced_name, expression.source);
    }
    for (const auto& statement : design.systemverilog_hir.statements())
        name_use(statement.scope, statement.task, statement.source,
            statement.task_marker == support::ExpressionMarker::sv_task
                    || statement.task_marker
                        == support::ExpressionMarker::sv_base_method
                    || statement.task_marker
                        == support::ExpressionMarker::sv_static_task
                ? std::string_view { statement.task_marker_argument }
                : std::string_view { });
    for (const auto& declaration : design.systemverilog_hir.declarations()) {
        if (declaration.type)
            type_use(type_use, declaration.scope, *declaration.type);
        if (declaration.default_type)
            type_use(type_use, declaration.scope, *declaration.default_type);
        if (declaration.callable)
            type_use(type_use, declaration.scope, declaration.callable->return_type);
    }
    for (const auto& type : design.systemverilog_hir.types()) {
        if (!type.id.valid() || type.id.value() >= model.types().size())
            continue;
        const auto scope = model.types()[type.id.value()].scope;
        type_use(type_use, scope, type.base);
        for (const auto& member : type.members)
            type_use(type_use, scope, member.type);
        if (type.container && type.container->associative_index)
            type_use(type_use, scope, *type.container->associative_index);
    }
    for (const auto& instance : design.systemverilog_hir.instances()) {
        const auto actuals_use = [&](const auto& actuals) {
            for (const auto& actual : actuals) {
                if (actual.type)
                    type_use(type_use, instance.scope, *actual.type);
            }
        };
        actuals_use(instance.parameters);
        actuals_use(instance.ports);
    }
}

bool systemverilog_callable_form(const sv::DeclarationForm form)
{
    return form == sv::DeclarationForm::function
        || form == sv::DeclarationForm::task;
}

// The declarations of a package a use can lead to and the library objects keep
// by identity (IEEE 1800-2023 26.3). CompiledDesign::valid checks them with a
// list of its own.
bool systemverilog_package_member_form(const sv::DeclarationForm form)
{
    return sv::package_member_kept_by_identity(form);
}

struct SystemVerilogPackageTarget {
    UnitId unit;
    std::string library;
    std::string package;
    std::optional<CompiledSystemVerilogPackageDeclarationIdentity>
        declaration;
};

std::optional<CompiledSystemVerilogPackageDeclarationIdentity>
systemverilog_package_declaration_identity(
    const CompiledDesign& design, const sv::Declaration& declaration,
    const sv::Unit& package)
{
    if (!systemverilog_package_member_form(declaration.form)
        || !declaration.id.valid()
        || declaration.id.value() >= design.semantics.declarations().size()
        || !declaration.source.valid()
        || declaration.source.value() >= design.semantics.source_spans().size()) {
        return std::nullopt;
    }
    const auto& semantic_declaration
        = design.semantics.declarations()[declaration.id.value()];
    if (!semantic_declaration.scope.valid()
        || semantic_declaration.scope.value()
            >= design.semantics.scopes().size()
        || design.semantics.scopes()[semantic_declaration.scope.value()].unit
            != package.id) {
        return std::nullopt;
    }
    const auto& span
        = design.semantics.source_spans()[declaration.source.value()];
    if (!span.file.valid()
        || span.file.value() >= design.semantics.source_files().size()) {
        return std::nullopt;
    }
    const auto& digest
        = design.semantics.source_files()[span.file.value()].content_digest;
    if (digest.empty() || span.begin.offset >= span.end.offset) {
        return std::nullopt;
    }
    return CompiledSystemVerilogPackageDeclarationIdentity {
        std::string { normalized_library(package.library) }, package.name,
        declaration.form, declaration.name, digest,
        span.begin.offset, span.end.offset
    };
}

std::optional<SystemVerilogPackageTarget>
external_systemverilog_package_target(const CompiledDesign& design,
    const DeclarationId declaration_id, const UnitId owner,
    const std::vector<const sv::Declaration*>& declarations,
    const std::vector<const sv::Unit*>& hir_units)
{
    if (!declaration_id.valid()
        || declaration_id.value() >= declarations.size()
        || declarations[declaration_id.value()] == nullptr) {
        return std::nullopt;
    }
    const auto& declaration = *declarations[declaration_id.value()];
    if (!systemverilog_package_member_form(declaration.form)
        || !declaration.scope.valid()
        || declaration.scope.value() >= design.semantics.scopes().size()) {
        return std::nullopt;
    }
    const auto provider
        = design.semantics.scopes()[declaration.scope.value()].unit;
    if (!provider.valid() || provider == owner
        || provider.value() >= design.semantics.units().size()
        || (design.semantics.units()[provider.value()].kind
                != UnitKind::systemverilog_package
            && design.semantics.units()[provider.value()].kind
                != UnitKind::systemverilog_compilation_unit)) {
        return std::nullopt;
    }
    const auto* const package = provider.value() < hir_units.size()
        ? hir_units[provider.value()]
        : nullptr;
    // A compilation-unit scope's declarations (IEEE 1800-2023 3.12.1)
    // are kept through the library objects like a package's.
    if (package == nullptr
        || (package->kind != sv::UnitKind::package
            && package->kind != sv::UnitKind::compilation_unit)) {
        return std::nullopt;
    }
    return SystemVerilogPackageTarget {
        provider,
        std::string { normalized_library(package->library) },
        package->name,
        systemverilog_package_declaration_identity(
            design, declaration, *package)
    };
}

// The HIR record holding a type slot, named for the sv-lookup record.
struct SystemVerilogTypeSlotHolder {
    std::string_view kind;
    std::uint32_t id { };
    std::string_view name;
};

// Gate BD2 K3: each type slot of a retained SystemVerilog HIR record whose
// stored target another library object owns (a typedef of a package or of a
// compilation-unit scope, IEEE 1800-2023 26.3, 3.12.1) is dropped by the
// projection (its target is not retained). Each such slot is kept by an
// anchor (CompiledSystemVerilogTypeTarget: the holder, the slot's position,
// the typedef's source-backed identity) on a package reference to the
// provider; the link restores the target from it
// (restore_systemverilog_type_targets). Anchors the input design already
// carries (targets a link did not restore) are kept while their holder is.
// Each slot is recorded on the sv-lookup channel: kept by its anchor, or
// dropped and why.
std::vector<CompiledReference> project_systemverilog_type_targets(
    const CompiledDesign& design, const Projection& projection,
    const std::function<bool(const sv::ClassDeclaration&)>& select_class)
{
    std::vector<CompiledReference> result;
    for (const auto& source : design.references()) {
        if (!source.systemverilog_type_target) {
            continue;
        }
        // A provider this projection keeps holds the typedef itself.
        if (source.target && retained(*source.target, projection)) {
            continue;
        }
        auto reference = source;
        project(reference, projection);
        const auto& anchor = *reference.systemverilog_type_target;
        if (reference.owner.valid()
            && (anchor.unit || anchor.declaration || anchor.type
                || anchor.expression || anchor.statement || anchor.process
                || anchor.instance || !anchor.class_identity.empty())) {
            result.push_back(std::move(reference));
        }
    }
    const auto& hir = design.systemverilog_hir;
    const auto& model = design.semantics;
    std::vector<const sv::Declaration*> declarations(
        model.declarations().size());
    // The type parameter declaring each type that has no definition.
    std::unordered_map<std::uint32_t, DeclarationId> type_parameters;
    for (const auto& declaration : hir.declarations()) {
        if (declaration.id.valid()
            && declaration.id.value() < declarations.size()) {
            declarations[declaration.id.value()] = &declaration;
        }
        if (declaration.form == sv::DeclarationForm::type_parameter
            && declaration.declared_type) {
            type_parameters.emplace(
                declaration.declared_type->value(), declaration.id);
        }
    }
    std::vector<const sv::Unit*> hir_units(model.units().size());
    for (const auto& unit : hir.units()) {
        if (unit.id.valid() && unit.id.value() < hir_units.size()
            && hir_units[unit.id.value()] == nullptr) {
            hir_units[unit.id.value()] = &unit;
        }
    }
    const bool tracing
        = support::trace_enabled(support::TraceChannel::sv_lookup);
    // The typedef whose written data type names each type (a typedef that
    // renames an anonymous structure, union or enumeration, 6.18), of the
    // typedefs a package or compilation-unit scope declares; built on the
    // first dropped type no typedef declares. Several: kNoTypedef.
    constexpr auto kNoTypedef = std::numeric_limits<std::uint32_t>::max();
    std::optional<std::unordered_map<std::uint32_t, std::uint32_t>>
        renaming_typedefs;
    const auto renaming_typedef = [&](const TypeId type)
        -> std::optional<DeclarationId> {
        if (!renaming_typedefs) {
            renaming_typedefs.emplace();
            for (const auto& declaration : hir.declarations()) {
                if (declaration.form != sv::DeclarationForm::typedef_declaration
                    || !declaration.type
                    || !declaration.type->target.target.valid()
                    || declaration.type->target.target
                        == declaration.declared_type) {
                    continue;
                }
                const auto [found, inserted] = renaming_typedefs->try_emplace(
                    declaration.type->target.target.value(),
                    declaration.id.value());
                if (!inserted && found->second != declaration.id.value()) {
                    found->second = kNoTypedef;
                }
            }
        }
        const auto found = renaming_typedefs->find(type.value());
        if (found == renaming_typedefs->end() || found->second == kNoTypedef) {
            return std::nullopt;
        }
        return DeclarationId::from_index(found->second);
    };
    // `set_holder` names the record in an anchor.
    // `more` visits further records the holder carries after its own.
    const auto holder = [&](const auto& record, const ScopeId scope,
                            const SystemVerilogTypeSlotHolder& named,
                            const auto& set_holder, const auto&... more) {
        const auto owner
            = scope.valid() && scope.value() < model.scopes().size()
            ? model.scopes()[scope.value()].unit
            : UnitId { };
        SourceSpanId source;
        if constexpr (requires { record.source; }) {
            source = record.source;
        }
        std::uint32_t ordinal { };
        auto visit = [&](const auto& slot) {
            const auto position = ordinal++;
            const std::optional<TypeId> target = slot;
            if (!target || !target->valid()
                || retained(*target, projection)) {
                return;
            }
            const auto* const definition = hir.find_type(*target);
            // The typedef declaring the type, else the one renaming it.
            // The provider may be the holder's own unit: a typedef of a
            // class (8.23) of that package or compilation unit, which
            // another object carries (a class is selected per object).
            const auto typedef_target
                = [&](const DeclarationId typedef_declaration) {
                      return external_systemverilog_package_target(design,
                          typedef_declaration, UnitId { }, declarations,
                          hir_units);
                  };
            bool written_type { };
            auto package = definition != nullptr
                    && definition->declaration.valid()
                    && definition->declaration.value() < declarations.size()
                    && declarations[definition->declaration.value()]
                        != nullptr
                    && declarations[definition->declaration.value()]
                            ->declared_type
                        == target
                ? typedef_target(definition->declaration)
                : std::nullopt;
            if (!package && definition != nullptr) {
                if (const auto renaming = renaming_typedef(*target)) {
                    package = typedef_target(*renaming);
                    written_type = package.has_value();
                }
            }
            const auto parameter = type_parameters.find(target->value());
            if (definition == nullptr && parameter != type_parameters.end()) {
                package = typedef_target(parameter->second);
            }
            const char* dropped { };
            if (definition == nullptr && !package) {
                dropped = "no type definition";
            } else if (!package) {
                dropped = "no typedef of a package or compilation unit "
                          "declares or renames it";
            } else if (!package->declaration) {
                dropped = "its typedef has no source identity";
            }
            if (tracing) {
                support::TraceLocation location;
                if (source.valid()
                    && source.value() < model.source_spans().size()) {
                    const auto& span = model.source_spans()[source.value()];
                    if (span.file.valid()
                        && span.file.value() < model.source_files().size()) {
                        location = { model.source_files()[span.file.value()]
                                         .physical_name,
                            span.begin.line, span.begin.column };
                    }
                }
                support::trace(support::TraceChannel::sv_lookup, location,
                    "linker projection: type slot " + std::to_string(position)
                        + " of " + std::string { named.kind } + " "
                        + std::to_string(named.id) + " '"
                        + std::string { named.name } + "' names type "
                        + std::to_string(target->value()) + " '"
                        + (definition != nullptr ? definition->name
                                                 : std::string { })
                        + "' of another object: "
                        + (dropped != nullptr
                                ? "dropped (" + std::string { dropped } + ")"
                                : "kept by anchor "
                                    + support::spelled(support::ScopedName { {
                                        package->library, package->package,
                                        package->declaration->name } })
                                    + (written_type ? " (its written type)"
                                                    : "")));
            }
            if (dropped != nullptr) {
                return;
            }
            CompiledSystemVerilogTypeTarget anchor;
            set_holder(anchor);
            anchor.slot = position;
            anchor.typedef_declaration = *package->declaration;
            anchor.written_type = written_type;
            CompiledReference reference { CompiledReferenceKind::package,
                owner, package->library, package->package, { }, source,
                package->unit };
            reference.systemverilog_type_target = std::move(anchor);
            project(reference, projection);
            if (reference.owner.valid()) {
                result.push_back(std::move(reference));
            }
        };
        visit_type_slots(record, visit);
        (more(visit), ...);
    };
    // A compilation unit's DPI declarations are design-level records (IEEE
    // 1800-2023 35.5.4, 3.12.1); the unit owning their scope holds their
    // type slots after its own, so a formal or result type of another
    // object's package is kept by an anchor. Indexed once, table order.
    std::unordered_map<std::uint32_t, std::vector<const sv::DpiDeclaration*>>
        dpi_by_scope;
    for (const auto& declaration : hir.dpi_declarations()) {
        if (declaration.owner_scope.valid()) {
            dpi_by_scope[declaration.owner_scope.value()].push_back(
                &declaration);
        }
    }
    for (const auto& unit : hir.units()) {
        if (retained(unit.id, projection)) {
            holder(unit, unit.scope, { "unit", unit.id.value(), unit.name },
                [&](auto& anchor) { anchor.unit = unit.id; },
                [&](auto& visit) {
                    if (const auto found = dpi_by_scope.find(unit.scope.value());
                        found != dpi_by_scope.end()) {
                        for (const auto* const declaration : found->second) {
                            visit_type_slots(*declaration, visit);
                        }
                    }
                });
        }
    }
    for (const auto& declaration : hir.declarations()) {
        if (retained(declaration.id, projection)) {
            holder(declaration, declaration.scope,
                { "declaration", declaration.id.value(), declaration.name },
                [&](auto& anchor) {
                    anchor.declaration = declaration.id;
                });
        }
    }
    for (const auto& type : hir.types()) {
        if (retained(type.id, projection)
            && type.id.value() < model.types().size()) {
            holder(type, model.types()[type.id.value()].scope,
                { "type", type.id.value(), type.name },
                [&](auto& anchor) { anchor.type = type.id; });
        }
    }
    for (const auto& expression : hir.expressions()) {
        if (retained(expression.id, projection)) {
            holder(expression, expression.scope,
                { "expression", expression.id.value(), expression.text },
                [&](auto& anchor) {
                    anchor.expression = expression.id;
                });
        }
    }
    for (const auto& statement : hir.statements()) {
        if (retained(statement.id, projection)) {
            holder(statement, statement.scope,
                { "statement", statement.id.value(), statement.label },
                [&](auto& anchor) {
                    anchor.statement = statement.id;
                });
        }
    }
    for (const auto& process : hir.processes()) {
        if (retained(process.id, projection)) {
            holder(process, process.scope,
                { "process", process.id.value(), process.name },
                [&](auto& anchor) {
                    anchor.process = process.id;
                });
        }
    }
    for (const auto& declaration : hir.classes()) {
        if (retained(declaration.scope, projection)
            && select_class(declaration)) {
            holder(declaration, declaration.scope,
                { "class", declaration.scope.value(), declaration.name },
                [&](auto& anchor) {
                    anchor.class_identity
                        = sv::class_declaration_identity(declaration);
                });
        }
    }
    for (const auto& instance : hir.instances()) {
        if (retained(instance.id, projection)) {
            holder(instance, instance.scope,
                { "instance", instance.id.value(), instance.name },
                [&](auto& anchor) {
                    anchor.instance = instance.id;
                });
        }
    }
    return result;
}

void mark_projected_package_member_use(
    const CompiledSystemVerilogPackageMemberUse& original,
    CompiledSystemVerilogPackageMemberUse& projected)
{
    if (original.selected_present && original.selected_complete
        && original.retained_selected && !projected.retained_selected) {
        projected.selected_complete = false;
    }
    if (original.overloads.size() != projected.overloads.size()) {
        projected.overloads_complete = false;
        return;
    }
    for (std::size_t index = 0; index < original.overloads.size(); ++index) {
        if (original.overloads[index].retained_declaration
            && !projected.overloads[index].retained_declaration) {
            projected.overloads_complete = false;
        }
    }
}

// The name whose resolution a name expression's package member use keeps:
// its referenced name, or, for a scoped member select (`pkg::obj.m`, 7.2,
// 26.3) whose dotted referenced name selects nothing, the name of the item
// it selects from (gate BE H6). Saving and restoring pick it alike.
template <typename ExpressionRecord>
auto& systemverilog_package_use_name(ExpressionRecord& expression)
{
    auto& referenced = *expression.referenced_name;
    if (!referenced.selected && referenced.overloads.empty()
        && expression.member_select && expression.item_member
        && !expression.item_member->components.empty()) {
        return expression.item_member->components.front().name;
    }
    return referenced;
}

std::vector<CompiledReference> project_systemverilog_package_member_uses(
    const CompiledDesign& design, const Projection& projection)
{
    std::vector<CompiledReference> result;
    for (const auto& source : design.references()) {
        if (!source.systemverilog_package_member) {
            continue;
        }
        auto reference = source;
        project(reference, projection);
        if (!reference.systemverilog_package_member
            || !reference.owner.valid()) {
            continue;
        }
        auto& projected = *reference.systemverilog_package_member;
        mark_projected_package_member_use(
            *source.systemverilog_package_member, projected);
        if ((!projected.expression || !projected.expression->valid())
            && (!projected.statement || !projected.statement->valid())) {
            continue;
        }
        result.push_back(std::move(reference));
    }

    std::vector<const sv::Declaration*> declarations(
        design.semantics.declarations().size());
    for (const auto& declaration : design.systemverilog_hir.declarations()) {
        if (declaration.id.valid()
            && declaration.id.value() < declarations.size()) {
            declarations[declaration.id.value()] = &declaration;
        }
    }

    // The first HIR record of each unit id, built once.
    std::vector<const sv::Unit*> hir_units(design.semantics.units().size());
    for (const auto& unit : design.systemverilog_hir.units()) {
        if (unit.id.valid() && unit.id.value() < hir_units.size()
            && hir_units[unit.id.value()] == nullptr) {
            hir_units[unit.id.value()] = &unit;
        }
    }

    const auto append_use = [&](const ScopeId scope,
                                const SourceSpanId source,
                                const sv::Name& name,
                                const std::optional<ExpressionId> expression,
                                const std::optional<StatementId> statement) {
        if (!scope.valid() || scope.value() >= design.semantics.scopes().size()) {
            return;
        }
        const auto owner = design.semantics.scopes()[scope.value()].unit;
        if (!owner.valid() || owner.value() >= design.semantics.units().size()) {
            return;
        }

        CompiledSystemVerilogPackageMemberUse use;
        use.expression = expression;
        use.statement = statement;
        std::optional<SystemVerilogPackageTarget> anchor;
        const auto package_target = [&](const DeclarationId id) {
            return external_systemverilog_package_target(
                design, id, owner, declarations, hir_units);
        };
        const auto choose_anchor = [&](
                                    const std::optional<SystemVerilogPackageTarget>& target) {
            if (target && !anchor) {
                anchor = target;
            }
        };

        if (name.selected) {
            use.selected_present = true;
            if (const auto target = package_target(*name.selected)) {
                choose_anchor(target);
                if (target->declaration) {
                    use.package_selected = target->declaration;
                } else {
                    use.retained_selected = *name.selected;
                }
            } else {
                if (name.selected->valid()
                    && name.selected->value() < declarations.size()
                    && declarations[name.selected->value()] != nullptr
                    && systemverilog_callable_form(
                        declarations[name.selected->value()]->form)) {
                    use.retained_selected = *name.selected;
                } else {
                    use.selected_complete = false;
                }
            }
        }
        if (name.overloads.size()
            > std::numeric_limits<std::uint32_t>::max()) {
            return;
        }
        use.overload_count = static_cast<std::uint32_t>(name.overloads.size());
        use.overloads.reserve(name.overloads.size());
        for (std::size_t index = 0; index < name.overloads.size(); ++index) {
            CompiledSystemVerilogPackageOverloadIdentity overload;
            overload.position = static_cast<std::uint32_t>(index);
            if (const auto target = package_target(name.overloads[index])) {
                choose_anchor(target);
                if (target->declaration) {
                    overload.package_declaration = target->declaration;
                } else {
                    overload.retained_declaration = name.overloads[index];
                }
            } else {
                const auto id = name.overloads[index];
                if (id.valid() && id.value() < declarations.size()
                    && declarations[id.value()] != nullptr
                    && systemverilog_callable_form(
                        declarations[id.value()]->form)) {
                    overload.retained_declaration = id;
                } else {
                    use.overloads_complete = false;
                }
            }
            use.overloads.push_back(std::move(overload));
        }
        if (!anchor) {
            return;
        }

        CompiledReference reference {
            CompiledReferenceKind::package,
            owner,
            anchor->library,
            anchor->package,
            {},
            source,
            anchor->unit,
            std::move(use),
        };
        const auto original_use = *reference.systemverilog_package_member;
        project(reference, projection);
        if (!reference.systemverilog_package_member
            || !reference.owner.valid()) {
            return;
        }
        auto& projected_use = *reference.systemverilog_package_member;
        mark_projected_package_member_use(original_use, projected_use);
        if ((!projected_use.expression || !projected_use.expression->valid())
            && (!projected_use.statement || !projected_use.statement->valid())) {
            return;
        }
        result.push_back(std::move(reference));
    };

    for (const auto& expression : design.systemverilog_hir.expressions()) {
        // A name expression's resolution is recorded like a call's: a name
        // that leads to a package's declaration (IEEE 1800-2023 26.3) keeps
        // that declaration through the library objects.
        if ((expression.kind == sv::ExpressionKind::call
                || expression.kind == sv::ExpressionKind::name)
            && expression.referenced_name) {
            append_use(expression.scope, expression.source,
                systemverilog_package_use_name(expression), expression.id,
                std::nullopt);
        }
    }
    for (const auto& statement : design.systemverilog_hir.statements()) {
        if (statement.kind == sv::StatementKind::task_call) {
            append_use(statement.scope, statement.source, statement.task,
                std::nullopt, statement.id);
        }
    }
    return result;
}

using SystemVerilogPackageDeclarationIndex =
    std::map<CompiledSystemVerilogPackageDeclarationIdentity,
        std::vector<DeclarationId>>;

SystemVerilogPackageDeclarationIndex
systemverilog_package_declaration_index(const CompiledDesign& design)
{
    SystemVerilogPackageDeclarationIndex result;
    std::vector<const sv::Unit*> units(design.semantics.units().size());
    for (const auto& unit : design.systemverilog_hir.units()) {
        if (unit.id.valid() && unit.id.value() < units.size()) {
            units[unit.id.value()] = &unit;
        }
    }
    for (const auto& declaration : design.systemverilog_hir.declarations()) {
        if (!declaration.id.valid()
            || declaration.id.value() >= design.semantics.declarations().size()
            || !declaration.scope.valid()
            || declaration.scope.value() >= design.semantics.scopes().size()) {
            continue;
        }
        const auto package_id
            = design.semantics.scopes()[declaration.scope.value()].unit;
        if (!package_id.valid() || package_id.value() >= units.size()
            || units[package_id.value()] == nullptr
            || (units[package_id.value()]->kind != sv::UnitKind::package
                && units[package_id.value()]->kind
                    != sv::UnitKind::compilation_unit)) {
            continue;
        }
        if (auto identity = systemverilog_package_declaration_identity(
                design, declaration, *units[package_id.value()])) {
            result[*identity].push_back(declaration.id);
        }
    }
    return result;
}

std::optional<DeclarationId> resolve_systemverilog_package_declaration(
    const SystemVerilogPackageDeclarationIndex& index,
    const CompiledSystemVerilogPackageDeclarationIdentity& identity)
{
    const auto found = index.find(identity);
    if (found == index.end() || found->second.size() != 1U) {
        return std::nullopt;
    }
    return found->second.front();
}

void restore_systemverilog_package_member_uses(CompiledDesign& design)
{
    using Callsite = std::pair<bool, std::uint32_t>;
    std::map<Callsite, CompiledSystemVerilogPackageMemberUse> uses;
    std::set<Callsite> ambiguous;
    for (const auto& reference : design.references()) {
        if (!reference.systemverilog_package_member) {
            continue;
        }
        const auto& use = *reference.systemverilog_package_member;
        if (use.expression && use.expression->valid()) {
            const Callsite callsite { false, use.expression->value() };
            const auto [found, inserted] = uses.emplace(callsite, use);
            if (!inserted && found->second != use) {
                ambiguous.insert(callsite);
            }
        } else if (use.statement && use.statement->valid()) {
            const Callsite callsite { true, use.statement->value() };
            const auto [found, inserted] = uses.emplace(callsite, use);
            if (!inserted && found->second != use) {
                ambiguous.insert(callsite);
            }
        }
    }
    if (uses.empty()) {
        return;
    }
    const auto declaration_index
        = systemverilog_package_declaration_index(design);
    const auto resolve_candidate = [&](
                                    const CompiledSystemVerilogPackageOverloadIdentity& candidate)
        -> std::optional<DeclarationId> {
        if (candidate.retained_declaration
            && !candidate.package_declaration) {
            return candidate.retained_declaration;
        }
        if (!candidate.retained_declaration
            && candidate.package_declaration) {
            return resolve_systemverilog_package_declaration(
                declaration_index, *candidate.package_declaration);
        }
        return std::nullopt;
    };
    const auto restore_name = [&](sv::Name& name,
                                  const CompiledSystemVerilogPackageMemberUse& use,
                                  const Callsite callsite) {
        if (ambiguous.contains(callsite)) {
            name.selected.reset();
            name.overloads.clear();
            return;
        }
        if (use.selected_present) {
            std::optional<DeclarationId> selected;
            if (use.selected_complete) {
                if (use.retained_selected && !use.package_selected) {
                    selected = use.retained_selected;
                } else if (!use.retained_selected && use.package_selected) {
                    selected = resolve_systemverilog_package_declaration(
                        declaration_index, *use.package_selected);
                }
            }
            name.selected = selected;
        } else {
            name.selected.reset();
        }

        if (!use.overloads_complete
            || use.overloads.size() != use.overload_count) {
            name.overloads.clear();
            return;
        }
        std::vector<DeclarationId> overloads;
        overloads.reserve(use.overloads.size());
        for (std::size_t position = 0; position < use.overloads.size();
            ++position) {
            const auto& candidate = use.overloads[position];
            if (candidate.position != position) {
                name.overloads.clear();
                return;
            }
            const auto declaration = resolve_candidate(candidate);
            if (!declaration) {
                name.overloads.clear();
                return;
            }
            overloads.push_back(*declaration);
        }
        name.overloads = std::move(overloads);
    };

    // Positions by id from the HIR's indexed finds (the first record with
    // the id; the loop writes names only, never a key, and appends nothing).
    // An interned constant answers from outside the table: no position.
    for (const auto& [callsite, use] : uses) {
        if (callsite.first) {
            const auto& statements = design.systemverilog_hir.statements();
            const auto* const statement = design.systemverilog_hir.find_statement(
                StatementId::from_index(callsite.second));
            const bool in_table = statement != nullptr && !statements.empty()
                && statement >= statements.data()
                && statement < statements.data() + statements.size();
            if (!in_table) {
                continue;
            }
            const auto position
                = static_cast<std::size_t>(statement - statements.data());
            auto& task
                = design.systemverilog_hir.mutable_statements()[position].task;
            restore_name(task, use, callsite);
        } else {
            const auto& expressions = design.systemverilog_hir.expressions();
            const auto* const expression
                = design.systemverilog_hir.find_expression(
                    ExpressionId::from_index(callsite.second));
            const bool in_table = expression != nullptr && !expressions.empty()
                && expression >= expressions.data()
                && expression < expressions.data() + expressions.size();
            if (!in_table) {
                continue;
            }
            const auto position
                = static_cast<std::size_t>(expression - expressions.data());
            auto& record
                = design.systemverilog_hir.mutable_expressions()[position];
            if (record.referenced_name) {
                restore_name(systemverilog_package_use_name(record), use,
                    callsite);
            }
        }
    }
}

// Gate BD2 K3: sets each type slot a projection dropped (its target a
// typedef another library object owns, IEEE 1800-2023 26.3, 3.12.1) to the
// type that typedef declares in the linked design, from its anchor
// (CompiledSystemVerilogTypeTarget, project_systemverilog_type_targets):
// the holder by its id (or a class by its declaration identity), the slot by
// its position, the typedef by its source-backed identity. Nothing is looked
// up by spelling. A slot already set, an anchor whose typedef this design
// lacks, and two anchors of one slot that disagree are left as they are, and
// recorded on the sv-lookup channel.
void restore_systemverilog_type_targets(CompiledDesign& design)
{
    std::vector<const CompiledSystemVerilogTypeTarget*> anchors;
    for (const auto& reference : design.references()) {
        if (reference.systemverilog_type_target) {
            anchors.push_back(&*reference.systemverilog_type_target);
        }
    }
    if (anchors.empty()) {
        return;
    }
    const bool tracing
        = support::trace_enabled(support::TraceChannel::sv_lookup);
    const auto note = [&](const CompiledSystemVerilogTypeTarget& anchor,
                          const std::string_view outcome) {
        if (tracing) {
            support::trace(support::TraceChannel::sv_lookup,
                "linker link: type slot " + std::to_string(anchor.slot)
                    + " anchored to "
                    + support::spelled(support::ScopedName { {
                        anchor.typedef_declaration.library,
                        anchor.typedef_declaration.package,
                        anchor.typedef_declaration.name } })
                    + ": "
                    + std::string { outcome });
        }
    };
    enum class Table : std::uint8_t {
        unit,
        declaration,
        type,
        expression,
        statement,
        process,
        instance,
        class_declaration,
    };
    const auto& hir = design.systemverilog_hir;
    const auto position_in = [](const auto* const record, const auto& table)
        -> std::optional<std::size_t> {
        if (record == nullptr || table.empty() || record < table.data()
            || record >= table.data() + table.size()) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(record - table.data());
    };
    const auto holder_of = [&](const CompiledSystemVerilogTypeTarget& anchor)
        -> std::optional<std::pair<Table, std::size_t>> {
        const auto at = [](const Table table,
                            const std::optional<std::size_t> position)
            -> std::optional<std::pair<Table, std::size_t>> {
            if (!position) {
                return std::nullopt;
            }
            return std::pair { table, *position };
        };
        if (anchor.unit) {
            return at(Table::unit,
                position_in(hir.find_unit(*anchor.unit), hir.units()));
        }
        if (anchor.declaration) {
            return at(Table::declaration,
                position_in(hir.find_declaration(*anchor.declaration),
                    hir.declarations()));
        }
        if (anchor.type) {
            return at(Table::type,
                position_in(hir.find_type(*anchor.type), hir.types()));
        }
        if (anchor.expression) {
            return at(Table::expression,
                position_in(hir.find_expression(*anchor.expression),
                    hir.expressions()));
        }
        if (anchor.statement) {
            return at(Table::statement,
                position_in(hir.find_statement(*anchor.statement),
                    hir.statements()));
        }
        if (anchor.process) {
            return at(Table::process,
                position_in(hir.find_process(*anchor.process),
                    hir.processes()));
        }
        if (anchor.instance) {
            return at(Table::instance,
                position_in(hir.find_instance(*anchor.instance),
                    hir.instances()));
        }
        if (!anchor.class_identity.empty()) {
            const auto positions
                = design.systemverilog_classes_with_declaration_identity(
                    anchor.class_identity);
            if (positions.size() == 1U) {
                return std::pair { Table::class_declaration,
                    static_cast<std::size_t>(positions.front()) };
            }
        }
        return std::nullopt;
    };
    const auto declaration_index
        = systemverilog_package_declaration_index(design);
    // The targets by holder and slot; an empty target: anchors disagree.
    std::map<std::pair<Table, std::size_t>,
        std::map<std::uint32_t, std::optional<TypeId>>>
        writes;
    for (const auto* const anchor : anchors) {
        const auto holder = holder_of(*anchor);
        if (!holder) {
            note(*anchor, "not restored (no holder record)");
            continue;
        }
        const auto typedefs
            = declaration_index.find(anchor->typedef_declaration);
        if (typedefs == declaration_index.end()
            || typedefs->second.size() != 1U) {
            // A link without the provider (the typedef is linked later).
            note(*anchor, typedefs == declaration_index.end()
                    ? "not restored (no typedef of its identity in this link)"
                    : "not restored (" + std::to_string(typedefs->second.size())
                        + " typedefs of its identity)");
            continue;
        }
        const auto* const record
            = hir.find_declaration(typedefs->second.front());
        const auto type
            = record == nullptr || !sv::declares_type(record->form)
            ? std::optional<TypeId> { }
            : anchor->written_type
            ? (record->type && record->type->target.target.valid()
                      ? std::optional { record->type->target.target }
                      : std::nullopt)
            : record->declared_type;
        if (!type || !type->valid()) {
            note(*anchor, "not restored (its typedef names no type)");
            continue;
        }
        const auto [found, inserted]
            = writes[*holder].try_emplace(anchor->slot, *type);
        if (!inserted && found->second != type) {
            found->second.reset();
            note(*anchor, "not restored (anchors of the slot disagree)");
        }
    }
    bool restored { };
    const auto restore = [&](auto& record, const auto& slots,
                             const auto&... more) {
        std::uint32_t ordinal { };
        auto visit = [&](auto& slot) {
            const auto position = ordinal++;
            const auto found = slots.find(position);
            if (found == slots.end() || !found->second) {
                return;
            }
            const std::optional<TypeId> current = slot;
            if (current && current->valid()) {
                return;
            }
            slot = *found->second;
            restored = true;
            if (tracing) {
                support::trace(support::TraceChannel::sv_lookup,
                    "linker link: type slot " + std::to_string(position)
                        + " restored from its anchor to type "
                        + std::to_string(found->second->value()));
            }
        };
        visit_type_slots(record, visit);
        (more(visit), ...);
    };
    auto& mutable_hir = design.systemverilog_hir;
    // The design-level DPI declarations by owner scope, in table order: a
    // compilation unit holds their type slots after its own (as projected).
    std::unordered_map<std::uint32_t, std::vector<sv::DpiDeclaration*>>
        dpi_by_scope;
    for (auto& declaration : mutable_hir.mutable_dpi_declarations()) {
        if (declaration.owner_scope.valid()) {
            dpi_by_scope[declaration.owner_scope.value()].push_back(
                &declaration);
        }
    }
    for (const auto& [holder, slots] : writes) {
        const auto [table, position] = holder;
        switch (table) {
        case Table::unit: {
            auto& unit = mutable_hir.mutable_units()[position];
            restore(unit, slots, [&](auto& visit) {
                if (const auto found = dpi_by_scope.find(unit.scope.value());
                    found != dpi_by_scope.end()) {
                    for (auto* const declaration : found->second) {
                        visit_type_slots(*declaration, visit);
                    }
                }
            });
            break;
        }
        case Table::declaration:
            restore(mutable_hir.mutable_declarations()[position], slots);
            break;
        case Table::type:
            restore(mutable_hir.mutable_types()[position], slots);
            break;
        case Table::expression:
            restore(mutable_hir.mutable_expressions()[position], slots);
            break;
        case Table::statement:
            restore(mutable_hir.mutable_statements()[position], slots);
            break;
        case Table::process:
            restore(mutable_hir.mutable_processes()[position], slots);
            break;
        case Table::instance:
            restore(mutable_hir.mutable_instances()[position], slots);
            break;
        case Table::class_declaration:
            restore(mutable_hir.mutable_classes()[position], slots);
            break;
        }
    }
    if (restored) {
        // Declaration type targets key the lookup indexes.
        design.refresh_lookup_indexes();
    }
}

// Record on each direct entity instantiation the unit its entity reference
// resolved to, the one binding elaboration and the VHPI library model share
// (IEEE 1076-2019 11.7.1). The reference is the edge
// `add_vhdl_entity_instance_references` made for the instance: the same
// owner, kind, library, entity name and source. A change of any instance
// restamps the HIR, so the lookup indexes are refreshed only then.
void link_vhdl_entity_instances(CompiledDesign& design)
{
    const auto& references = design.references();
    const auto key = [](const CompiledReference& reference) {
        return std::tie(reference.owner, reference.kind, reference.library,
            reference.name, reference.secondary_name, reference.source,
            reference.systemverilog_package_member);
    };
    const auto& instances = design.vhdl_hir.instances();
    std::vector<std::pair<std::size_t, std::optional<UnitId>>> changes;
    for (std::size_t index { }; index < instances.size(); ++index) {
        const auto& instance = instances[index];
        std::optional<UnitId> linked;
        if (!instance.component && !instance.configuration
            && instance.scope.valid()
            && instance.scope.value() < design.semantics.scopes().size()) {
            const auto owner
                = design.semantics.scopes()[instance.scope.value()].unit;
            if (owner.valid() && owner.value() < design.units().size()) {
                const auto& unit = design.units()[owner.value()];
                const auto [entity, architecture]
                    = vhdl_entity_aspect(instance.target);
                (void)architecture;
                auto [entity_library, entity_unit]
                    = vhdl_reference_parts(entity, unit.library);
                const CompiledReference wanted {
                    CompiledReferenceKind::entity,
                    unit.id,
                    std::move(entity_library),
                    std::move(entity_unit),
                    {},
                    instance.source,
                    std::nullopt,
                };
                const auto found = std::ranges::lower_bound(
                    references, key(wanted), std::less<> { }, key);
                if (found != references.end()
                    && key(*found) == key(wanted)) {
                    linked = found->target;
                }
            }
        }
        if (linked != instance.linked_entity) {
            changes.emplace_back(index, linked);
        }
    }
    if (changes.empty()) {
        return;
    }
    auto& mutable_instances = design.vhdl_hir.mutable_instances();
    for (const auto& [index, linked] : changes) {
        mutable_instances[index].linked_entity = linked;
    }
    design.refresh_lookup_indexes();
}

} // namespace

void refresh_compiled_design_metadata(CompiledDesign& design)
{
    auto& dependencies = design.mutable_dependencies();
    auto& references = design.mutable_references();
    std::vector<CompiledReference> package_member_uses;
    for (const auto& reference : references) {
        if (reference.systemverilog_package_member
            || reference.systemverilog_type_target) {
            package_member_uses.push_back(reference);
        }
    }
    dependencies.clear();
    references.clear();
    for (const auto& unit : design.systemverilog_hir.units()) {
        add_source_dependency(design, dependencies, unit.id, unit.source);
        for (const auto& import : unit.imports) {
            add_reference(references, CompiledReferenceKind::import,
                unit.id, unit.library, import.package, import.source);
        }
        for (const auto& export_item : unit.exports) {
            add_reference(references, CompiledReferenceKind::package,
                unit.id, unit.library, export_item.package,
                export_item.source);
        }
        for (const auto& bind : unit.binds) {
            add_reference(references, CompiledReferenceKind::bind,
                unit.id, unit.library, bind.target, bind.source);
        }
        append_systemverilog_configuration_references(references, unit);
    }
    // The packages of a compilation unit are part of every design that
    // elaborates one of its design elements (IEEE 1800-2023 3.12.1, 26.1),
    // even when no element imports them.
    std::map<std::string_view, std::vector<const sv::Unit*>> unit_packages;
    for (const auto& unit : design.systemverilog_hir.units()) {
        if (unit.kind == sv::UnitKind::package
            && !unit.compilation_unit_identity.empty()
            && !unit.compilation_unit_package) {
            unit_packages[unit.compilation_unit_identity].push_back(&unit);
        }
    }
    for (const auto& unit : design.systemverilog_hir.units()) {
        if (unit.kind == sv::UnitKind::package || unit.external) {
            continue;
        }
        const auto packages = unit_packages.find(
            unit.compilation_unit_identity);
        if (packages == unit_packages.end()) {
            continue;
        }
        for (const auto* const package : packages->second) {
            if (package->library != unit.library) {
                continue;
            }
            references.push_back(CompiledReference {
                CompiledReferenceKind::package,
                unit.id,
                package->library,
                package->name,
                { },
                unit.source,
                std::nullopt,
            });
        }
    }
    append_compiled_class_references(design, references);
    append_systemverilog_package_uses(design, references);
    for (const auto& expression : design.systemverilog_hir.expressions()) {
        if (!expression.scope.valid()
            || expression.scope.value() >= design.semantics.scopes().size()) {
            continue;
        }
        add_class_reference(references,
            design.semantics.scopes()[expression.scope.value()].unit,
            expression.class_identity, expression.source);
    }
    // A package or generic subprogram instance depends on its template's
    // package (IEEE 1076-2008 4.4, 4.9, 8.3); a simple subprogram template
    // name is visible without one.
    const auto add_instance_template_reference
        = [&](const auto owner, const auto& library,
              const vhdl::Declaration& declaration) {
              if (!declaration.package) {
                  return;
              }
              if (declaration.form
                      == vhdl::DeclarationForm::generic_function_instance
                  || declaration.form
                      == vhdl::DeclarationForm::generic_procedure_instance) {
                  // `[lib.]pkg.subprogram`: the package is the part before
                  // the last, split outside extended identifiers and kept
                  // as written (8.3, 15.4.3; gate BE H6).
                  const auto parts = support::split_vhdl_selected_name(
                      declaration.package->template_name.text());
                  if (parts.size() < 2U) {
                      return;
                  }
                  references.push_back(CompiledReference {
                      CompiledReferenceKind::package,
                      owner,
                      parts.size() >= 3U
                          ? vhdl_reference_part(parts.front())
                          : std::string { normalized_library(library) },
                      vhdl_reference_part(parts[parts.size() - 2U]),
                      {},
                      declaration.source,
                      std::nullopt,
                  });
                  return;
              }
              add_vhdl_reference(references, CompiledReferenceKind::package,
                  owner, library, declaration.package->template_name,
                  declaration.source);
          };
    const VhdlUnitIndex vhdl_units { design };
    for (const auto& unit : design.vhdl_hir.units()) {
        add_source_dependency(design, dependencies, unit.id, unit.source);
        if (unit.kind == vhdl::UnitKind::architecture
            && !unit.primary_name.empty()) {
            references.push_back(CompiledReference {
                CompiledReferenceKind::entity,
                unit.id,
                std::string { normalized_library(unit.library) },
                unit.primary_name,
                {},
                unit.source,
                std::nullopt,
            });
        } else if (unit.kind == vhdl::UnitKind::package
            && !unit.primary_name.empty()) {
            references.push_back(CompiledReference {
                CompiledReferenceKind::package,
                unit.id,
                std::string { normalized_library(unit.library) },
                vhdl_reference_name(
                    unit.primary_name, unit.extended_primary_name),
                {},
                unit.source,
                std::nullopt,
            });
        }
        for (const auto& context : unit.context) {
            for (const auto& selected : context.selected_names) {
                if (context.kind == vhdl::ContextKind::use_clause) {
                    add_vhdl_use_reference(references, unit, selected,
                        context.source);
                } else if (context.kind
                    == vhdl::ContextKind::context_reference) {
                    add_vhdl_context_reference(references, unit.id,
                        unit.library, selected, context.source);
                }
            }
        }
        for (const auto declaration_id : unit.declarations) {
            if (const auto* declaration
                = design.vhdl_hir.find_declaration(declaration_id)) {
                add_instance_template_reference(
                    unit.id, unit.library, *declaration);
            }
        }
        add_vhdl_component_references(vhdl_units, references, unit.id,
            unit.library, unit.component_configurations);
        if (unit.configuration) {
            add_vhdl_block_references(vhdl_units, references, unit.id,
                unit.library, *unit.configuration);
        }
    }
    const auto instance_owner = [&](const ScopeId scope)
        -> const Unit* {
        if (!scope.valid()
            || scope.value() >= design.semantics.scopes().size()) {
            return nullptr;
        }
        const auto unit = design.semantics.scopes()[scope.value()].unit;
        if (!unit.valid() || unit.value() >= design.units().size()) {
            return nullptr;
        }
        return &design.units()[unit.value()];
    };
    // Instances declared in a block, generate or process declarative part
    // belong to no unit's declaration list.
    for (const auto& declaration : design.vhdl_hir.declarations()) {
        const auto* owner = declaration.package
            ? instance_owner(declaration.scope)
            : nullptr;
        if (owner != nullptr && owner->language == Language::vhdl) {
            add_instance_template_reference(
                owner->id, owner->library, declaration);
        }
    }
    for (const auto& expression : design.vhdl_hir.expressions()) {
        const auto* owner = instance_owner(expression.scope);
        if (owner == nullptr || owner->language != Language::vhdl) {
            continue;
        }
        add_vhdl_selected_package_reference(vhdl_units, references,
            owner->id, owner->library, expression);
        add_vhdl_folded_package_reference(
            design, references, owner->id, expression);
    }
    // A procedure call by expanded name (`work.pkg.proc(x)`, IEEE 1076-2008
    // 8.3) depends on its package like a selected function call.
    for (const auto& statement : design.vhdl_hir.statements()) {
        if (statement.kind != vhdl::StatementKind::procedure_call) {
            continue;
        }
        const auto* owner = instance_owner(statement.scope);
        if (owner == nullptr || owner->language != Language::vhdl) {
            continue;
        }
        vhdl::Expression call;
        call.kind = vhdl::ExpressionKind::call;
        call.text = statement.procedure.spelling;
        call.referenced_name = statement.procedure;
        add_vhdl_selected_package_reference(vhdl_units, references,
            owner->id, owner->library, call);
    }
    for (const auto& declaration : design.vhdl_hir.declarations()) {
        const auto* owner = instance_owner(declaration.scope);
        const auto owner_view = owner != nullptr && declaration.subtype
            ? design.find_unit(owner->id)
            : std::nullopt;
        if (!owner_view || owner_view->vhdl == nullptr) {
            continue;
        }
        add_vhdl_type_mark_package_reference(references, *owner_view->vhdl,
            *declaration.subtype);
    }
    for (const auto& instance : design.systemverilog_hir.instances()) {
        const auto* owner = instance_owner(instance.scope);
        if (owner == nullptr || instance.udp) {
            continue;
        }
        add_reference(references, CompiledReferenceKind::module,
            owner->id, owner->library, instance.target,
            instance.source);
    }
    for (const auto& instance : design.vhdl_hir.instances()) {
        const auto* owner = instance_owner(instance.scope);
        if (owner == nullptr) {
            continue;
        }
        if (instance.configuration) {
            add_vhdl_reference(references,
                CompiledReferenceKind::configuration,
                owner->id, owner->library, instance.target,
                instance.source);
        } else {
            add_vhdl_entity_instance_references(references,
                owner->id, owner->library, instance.target,
                instance.source);
        }
    }
    references.insert(references.end(),
        std::make_move_iterator(package_member_uses.begin()),
        std::make_move_iterator(package_member_uses.end()));
    // Projections tie the members; copying the strings into each
    // comparison key dominated the sort.
    support::sort_unique(dependencies, [](const CompiledDependency& dependency) {
        return std::tie(
            dependency.owner, dependency.logical_name,
            dependency.content_digest);
    });
    support::sort_unique(references, [](const CompiledReference& reference) {
        return std::tie(
            reference.owner, reference.kind, reference.library,
            reference.name, reference.secondary_name, reference.source,
            reference.systemverilog_package_member,
            reference.systemverilog_type_target);
    });
    design.refresh_lookup_indexes();
    const ClassReferenceIndex classes { design };
    const UnitReferenceResolver resolver { design };
    for (auto& reference : references) {
        reference.target
            = reference.kind == CompiledReferenceKind::class_declaration
            ? classes.resolve(design, reference)
            : resolver.resolve(reference);
    }
    link_systemverilog_configurations(design);
    link_vhdl_entity_instances(design);
}

CompiledLinkResult extract_compiled_library(
    const CompiledDesign& design,
    const std::string_view library)
{
    const auto select_library = [&](const std::string_view candidate) {
        return normalized_library(candidate)
            == normalized_library(library);
    };
    return project_compiled_design(design,
        [&](const Unit& unit) {
            return select_library(unit.library);
        }, select_library,
        "compiled-HIR library projection is structurally invalid");
}

CompiledLinkResult extract_compiled_library(
    CompiledDesign&& design,
    const std::string_view library)
{
    const auto select_library = [&](const std::string_view candidate) {
        return normalized_library(candidate)
            == normalized_library(library);
    };
    return consume_or_project_compiled_design(std::move(design),
        [&](const Unit& unit) {
            return select_library(unit.library);
        }, select_library,
        "compiled-HIR library projection is structurally invalid");
}

CompiledLinkResult extract_compiled_libraries(
    const CompiledDesign& design,
    const std::span<const std::string> libraries)
{
    const auto select_library = [&](const std::string_view candidate) {
        return std::ranges::any_of(libraries,
            [&](const std::string_view selected) {
                return normalized_library(candidate)
                    == normalized_library(selected);
            });
    };
    return project_compiled_design(design,
        [&](const Unit& unit) {
            return select_library(unit.library);
        }, select_library,
        "compiled-HIR library-set projection is structurally invalid");
}

CompiledLinkResult extract_compiled_libraries(
    CompiledDesign&& design,
    const std::span<const std::string> libraries)
{
    const auto select_library = [&](const std::string_view candidate) {
        return std::ranges::any_of(libraries,
            [&](const std::string_view selected) {
                return normalized_library(candidate)
                    == normalized_library(selected);
            });
    };
    return consume_or_project_compiled_design(std::move(design),
        [&](const Unit& unit) {
            return select_library(unit.library);
        }, select_library,
        "compiled-HIR library-set projection is structurally invalid");
}

CompiledLinkResult extract_compiled_units(
    const CompiledDesign& design,
    const std::span<const UnitId> units,
    const std::span<const std::string> supporting_libraries)
{
    const auto select_supporting_library
        = [&](const std::string_view candidate) {
        return std::ranges::any_of(supporting_libraries,
            [&](const std::string_view selected) {
                return normalized_library(candidate)
                    == normalized_library(selected);
            });
    };
    const std::unordered_set<std::uint32_t> selected_units = [&] {
        std::unordered_set<std::uint32_t> ids;
        for (const auto id : units) {
            ids.insert(id.value());
        }
        return ids;
    }();
    return project_compiled_design(design,
        [&](const Unit& unit) {
            return selected_units.contains(unit.id.value())
                || select_supporting_library(unit.library);
        }, select_supporting_library,
        "compiled-HIR unit projection is structurally invalid");
}

namespace {

// `publish`: `design` is the checked design, already found structurally
// valid, and the result is a published object (see project_compiled_design).
CompiledLinkResult extract_compiled_objects_impl(
    const CompiledDesign& design,
    const std::span<const UnitId> units,
    const std::span<const std::string> class_identities,
    const std::span<const CompiledUdpIdentity> udp_identities,
    const std::span<const std::string> supporting_libraries,
    const bool publish,
    CompiledDesign* const consumable = nullptr)
{
    const auto supporting_library = [&](const std::string_view candidate) {
        return std::ranges::any_of(supporting_libraries,
            [&](const std::string_view selected) {
                return normalized_library(candidate)
                    == normalized_library(selected);
            });
    };
    const auto scopes = design.semantics.scopes();
    // The selections as sets (gate BD2 E1 R1), built once per call.
    const std::unordered_set<std::string_view> selected_class_identities(
        class_identities.begin(), class_identities.end());
    const std::unordered_set<std::uint32_t> selected_units = [&] {
        std::unordered_set<std::uint32_t> ids;
        for (const auto id : units) {
            ids.insert(id.value());
        }
        return ids;
    }();
    std::set<std::pair<std::string_view, std::string_view>>
        selected_udp_names;
    for (const auto& selected : udp_identities) {
        selected_udp_names.emplace(
            normalized_library(selected.library), selected.name);
    }
    const auto select_class = [&](const sv::ClassDeclaration& declaration) {
        if (declaration.scope.valid()
            && declaration.scope.value() < scopes.size()) {
            const auto owner = design.find_unit(
                scopes[declaration.scope.value()].unit);
            if (owner && supporting_library(owner->identity->library)) {
                return true;
            }
        }
        const bool selected = selected_class_identities.contains(
            sv::class_declaration_identity(declaration));
        return selected;
    };
    std::vector<bool> excluded_scopes(scopes.size());
    std::vector<UnitId> class_owners;
    for (const auto& declaration : design.systemverilog_hir.classes()) {
        if (declaration.scope.valid()
            && declaration.scope.value() < scopes.size()
            && !select_class(declaration)) {
            excluded_scopes[declaration.scope.value()] = true;
        }
    }
    for (const auto& declaration : design.systemverilog_hir.classes()) {
        if (declaration.scope.valid()
            && declaration.scope.value() < scopes.size()
            && select_class(declaration)) {
            excluded_scopes[declaration.scope.value()] = false;
            class_owners.push_back(scopes[declaration.scope.value()].unit);
        }
    }
    const auto select_scope = [&](const Scope& scope) {
        auto current = std::optional<ScopeId> { scope.id };
        for (std::size_t depth = 0; current && depth < scopes.size(); ++depth) {
            if (!current->valid() || current->value() >= scopes.size()) {
                return false;
            }
            if (excluded_scopes[current->value()]) {
                return false;
            }
            current = scopes[current->value()].parent;
        }
        return !current;
    };
    const auto select_udp = [&](const sv::UdpDeclaration& declaration) {
        const bool selected = selected_udp_names.contains(
            { normalized_library(declaration.library),
                std::string_view { declaration.name } });
        return supporting_library(declaration.library) || selected;
    };
    // The UDP-holder units a unit may stand for: the (primitive name,
    // source, library) of every UDP declaration the selection takes.
    std::set<std::tuple<std::string_view, std::uint32_t, std::string_view>>
        selected_udp_holders;
    for (const auto& declaration : design.systemverilog_hir.udps()) {
        if (select_udp(declaration)) {
            selected_udp_holders.emplace(declaration.name,
                declaration.source.value(),
                normalized_library(declaration.library));
        }
    }
    const HirUnitLookup hir_units { design };
    const std::unordered_set<std::uint32_t> class_owner_ids = [&] {
        std::unordered_set<std::uint32_t> ids;
        for (const auto id : class_owners) {
            ids.insert(id.value());
        }
        return ids;
    }();
    const auto select_unit = [&](const Unit& unit) {
            if (unit.kind == UnitKind::systemverilog_compilation_unit
                && unit.udp_holder) {
                const bool selected = selected_udp_holders.contains(
                    { std::string_view { unit.udp_primitive },
                        unit.source.value(),
                        normalized_library(unit.library) });
                return selected;
            }
            // A unit of a precompiled standard library is a mapped
            // library's unit, never carried by the objects that use it
            // (IEEE 1076-2008 13.1: one definition per library unit).
            const auto precompiled_standard_unit = [&] {
                if (unit.language != Language::vhdl) {
                    return false;
                }
                const auto* const found = hir_units.vhdl(unit.id);
                return found != nullptr
                    && found->standard_package_form
                        == support::VhdlStandardPackageForm::artifact;
            };
            return selected_units.contains(unit.id.value())
                || class_owner_ids.contains(unit.id.value())
                || (supporting_library(unit.library)
                    && !precompiled_standard_unit());
        };
    // A design the caller gives up whose every unit, class and primitive is
    // selected (a workspace load: each object holds the units it selects)
    // is taken whole instead of copied: its caller links it, and that link
    // finalizes it (A2 groundwork).
    const bool consumed = consumable != nullptr && !publish
        && std::ranges::all_of(design.units(), select_unit)
        && std::ranges::all_of(design.systemverilog_hir.classes(), select_class)
        && std::ranges::all_of(design.systemverilog_hir.udps(), select_udp);
    CompiledLinkResult result;
    if (consumed) {
        if (const auto error = checked_structural_hir_error(design);
            !error.empty()) {
            return { std::nullopt,
                "compiled-HIR catalog projection is structurally invalid: "
                    + error };
        }
        result = { std::move(*consumable), { } };
    } else {
        result = project_compiled_design(design, select_unit,
            supporting_library, select_scope, select_class, select_udp,
            "compiled-HIR catalog projection is structurally invalid",
            publish);
    }
    if (!result.ok()) {
        return result;
    }
    auto& output = *result.design;
    // The UDP-holder compilation units of the output by (library, primitive,
    // source), kept current as units are added below (BD2 E1 R1; the loop
    // appends to the output, so no design accessor is used in it).
    std::set<std::tuple<std::string, std::string, std::uint32_t>> udp_holders;
    for (const auto& unit : output.systemverilog_hir.units()) {
        if (unit.kind == sv::UnitKind::compilation_unit
            && output.semantics.units()[unit.id.value()].udp_holder) {
            udp_holders.emplace(
                std::string { normalized_library(unit.library) },
                output.semantics.units()[unit.id.value()].udp_primitive,
                unit.source.value());
        }
    }
    for (const auto& declaration : output.systemverilog_hir.udps()) {
        const auto name = "$unit$udp$" + declaration.name;
        const auto& library = declaration.library;
        const bool held = udp_holders.contains(
            { std::string { normalized_library(library) }, declaration.name,
                declaration.source.value() });
        if (held) {
            continue;
        }
        // UDP declarations have no language-unit record. Give each standalone
        // primitive a private source owner so its runtime specialization never
        // borrows an unrelated module's semantic identity from the same file.
        const auto id = output.semantics.add_unit(declaration.language,
            UnitKind::systemverilog_compilation_unit, library, name, {},
            declaration.source, declaration.origin, true, declaration.name);
        sv::Unit unit;
        unit.id = id;
        unit.scope = output.semantics.units()[id.value()].scope;
        unit.kind = sv::UnitKind::compilation_unit;
        unit.library = library;
        unit.name = name;
        unit.source = declaration.source;
        unit.origin = declaration.origin;
        unit.compilation_unit_identity = name;
        const auto prefix = declaration.language == Language::verilog
            ? std::string_view { "verilog-" }
            : std::string_view { "systemverilog-" };
        unit.standard = declaration.standard.starts_with(prefix)
            ? declaration.standard.substr(prefix.size())
            : declaration.standard;
        unit.compatibility_profile = declaration.compatibility_profile;
        output.mutable_systemverilog().mutable_units().push_back(std::move(unit));
        udp_holders.emplace(std::string { normalized_library(library) },
            declaration.name, declaration.source.value());
    }
    refresh_compiled_design_metadata(output);
    if (const auto error = checked_structural_hir_error(output); !error.empty()) {
        return { std::nullopt,
            "compiled-HIR primitive source ownership is structurally invalid: "
                + error };
    }
    return result;
}

} // namespace

CompiledLinkResult extract_compiled_objects(
    const CompiledDesign& design,
    const std::span<const UnitId> units,
    const std::span<const std::string> class_identities,
    const std::span<const CompiledUdpIdentity> udp_identities,
    const std::span<const std::string> supporting_libraries)
{
    return extract_compiled_objects_impl(design, units, class_identities,
        udp_identities, supporting_libraries, false);
}

CompiledLinkResult extract_compiled_objects(
    CompiledDesign&& design,
    const std::span<const UnitId> units,
    const std::span<const std::string> class_identities,
    const std::span<const CompiledUdpIdentity> udp_identities,
    const std::span<const std::string> supporting_libraries)
{
    return extract_compiled_objects_impl(design, units, class_identities,
        udp_identities, supporting_libraries, false, &design);
}

bool extract_compiled_object_set(const CompiledDesign& design,
    const std::span<const CompiledObjectSelection> selections,
    const std::span<const std::string> supporting_libraries,
    const CompiledObjectConsumer& consume)
{
    if (const auto error = checked_structural_hir_error(design); !error.empty()) {
        for (std::size_t index = 0; index < selections.size(); ++index) {
            if (!consume(index, { std::nullopt,
                    "cannot project a structurally invalid compiled-HIR design: "
                        + error })) {
                return false;
            }
        }
        return true;
    }
    for (std::size_t index = 0; index < selections.size(); ++index) {
        const auto& selection = selections[index];
        if (!consume(index, extract_compiled_objects_impl(design,
                selection.units, selection.class_identities,
                selection.udp_identities, supporting_libraries, true))) {
            return false;
        }
    }
    return true;
}

CompiledLinkResult exclude_compiled_libraries(
    const CompiledDesign& design,
    const std::span<const std::string> libraries)
{
    const auto select_library = [&](const std::string_view candidate) {
        return std::ranges::none_of(libraries,
            [&](const std::string_view excluded) {
                return normalized_library(candidate)
                    == normalized_library(excluded);
            });
    };
    return project_compiled_design(design,
        [&](const Unit& unit) {
            return select_library(unit.library);
        }, select_library,
        "compiled-HIR library exclusion is structurally invalid");
}

CompiledLinkResult exclude_compiled_libraries(
    const CompiledDesign& design,
    const std::span<const std::string> libraries,
    const std::span<const UnitId> kept_units)
{
    const auto select_library = [&](const std::string_view candidate) {
        return std::ranges::none_of(libraries,
            [&](const std::string_view excluded) {
                return normalized_library(candidate)
                    == normalized_library(excluded);
            });
    };
    std::vector<std::uint8_t> kept(design.semantics.units().size(), 0U);
    for (const auto id : kept_units) {
        if (id.valid() && id.value() < kept.size()) {
            kept[id.value()] = 1U;
        }
    }
    return project_compiled_design(design,
        [&](const Unit& unit) {
            return (unit.id.valid() && unit.id.value() < kept.size()
                       && kept[unit.id.value()] != 0U)
                || select_library(unit.library);
        }, select_library,
        "compiled-HIR library exclusion is structurally invalid");
}

static CompiledLinkResult finalize_linked_design(CompiledDesign output)
{
    refresh_compiled_design_metadata(output);
    restore_systemverilog_package_member_uses(output);
    restore_systemverilog_type_targets(output);
    if (const auto error = vhdl_architecture_primary_profile_error(output);
        !error.empty()) {
        return { std::nullopt, error, "FSIM-FE-VHORDER-011" };
    }
    if (auto error = rebind_vhdl_declaration_anchors(output, AnchorRebind::link);
        !error.empty()) {
        return { std::nullopt, std::move(error), "FSIM-SEM-0003" };
    }
    resolve_linked_vhdl_architecture_names(output);
    resolve_linked_vhdl_type_marks(output);
    if (!normalize_compiled_design(output)) {
        return { std::nullopt,
            "linked compiled-HIR bundle is structurally invalid" };
    }
    if (const auto error = checked_structural_hir_error(output);
        !error.empty()) {
        return { std::nullopt,
            "linked compiled-HIR bundle is structurally invalid: "
                + error };
    }
    return { std::move(output), { } };
}

TrustedCompiledHirLoad::TrustedCompiledHirLoad() noexcept
    : previous_ { compiled_hir_trusted }
{
    compiled_hir_trusted = true;
}

TrustedCompiledHirLoad::~TrustedCompiledHirLoad()
{
    compiled_hir_trusted = previous_;
}

bool TrustedCompiledHirLoad::active() noexcept
{
    static const bool verify = [] {
        const char* text = std::getenv("FSIM_VERIFY_ARTIFACT");
        return text != nullptr && std::string_view { text } == "1";
    }();
    return compiled_hir_trusted && !verify;
}

CompiledLinkResult link_compiled_designs(
    std::vector<CompiledDesign> inputs)
{
    if (inputs.empty()) {
        return { CompiledDesign { }, { } };
    }
    for (const auto& input : inputs) {
        if (const auto error = checked_structural_hir_error(input);
            !error.empty()) {
            return { std::nullopt,
                "cannot link a structurally invalid compiled-HIR bundle: "
                    + error };
        }
    }
    if (inputs.size() == 1U) {
        return finalize_linked_design(std::move(inputs.front()));
    }
    {
        // One key per input (decorate, sort, undecorate), not two per
        // comparison; verify mode checks the order against the key rebuilt
        // per comparison.
        const auto order = semantic::checked_find(
            "compiled_design_linker.cpp:link_compiled_designs: input order",
            [&] {
                std::vector<CompiledInputOrderKey> keys;
                keys.reserve(inputs.size());
                for (const auto& input : inputs) {
                    keys.push_back(compiled_input_order_key(input));
                }
                std::vector<std::size_t> indexed(inputs.size());
                std::iota(indexed.begin(), indexed.end(), std::size_t { });
                std::stable_sort(indexed.begin(), indexed.end(),
                    [&](const std::size_t left, const std::size_t right) {
                        return keys[left] < keys[right];
                    });
                return indexed;
            },
            [&] {
                std::vector<std::size_t> scanned(inputs.size());
                std::iota(scanned.begin(), scanned.end(), std::size_t { });
                std::stable_sort(scanned.begin(), scanned.end(),
                    [&](const std::size_t left, const std::size_t right) {
                        return compiled_input_order_key(inputs[left])
                            < compiled_input_order_key(inputs[right]);
                    });
                return scanned;
            });
        std::vector<CompiledDesign> sorted;
        sorted.reserve(inputs.size());
        for (const auto index : order) {
            sorted.push_back(std::move(inputs[index]));
        }
        inputs = std::move(sorted);
    }
    CompiledDesign output = std::move(inputs.front());
    UnitDefinitions units;
    UnitDigests digests;
    std::set<std::string> classes;
    std::set<UdpKey> udps;
    std::string collision;
    if (!register_definitions(
            output, units, digests, classes, udps, collision)) {
        return { std::nullopt, std::move(collision) };
    }
    // The output's records move out of its model (rebuilt from them below)
    // instead of being copied, and the linked vectors are sized once for
    // all inputs (an upper bound: identical unit copies are left out), not
    // regrown per input (C4); a HIR table an input has room for is left to
    // that input to host (reserve_linked, append).
    auto records = std::move(output.semantics).take_records();
    reserve_linked(records, output,
        std::span<const CompiledDesign> { inputs }.subspan(1));
    LinkedSourceIndex source_index;
    index_linked_sources(records, source_index);
    for (std::size_t index = 1; index < inputs.size(); ++index) {
        auto input = std::move(inputs[index]);
        if (const auto copies = identical_unit_copies(input, units, digests);
            !copies.empty()) {
            std::unordered_set<std::uint32_t> copy_ids;
            for (const auto copy : copies) {
                copy_ids.insert(copy.value());
            }
            auto projected = project_compiled_design(input,
                [&](const Unit& unit) {
                    return !copy_ids.contains(unit.id.value());
                },
                [](const std::string_view) { return true; },
                "compiled-HIR projection without identical unit copies is "
                "structurally invalid");
            if (!projected.ok()) {
                return projected;
            }
            input = std::move(*projected.design);
            // The projection has no spare capacity: a table this input was
            // to host is reserved now for it and the inputs after it.
            reserve_linked(records, output,
                std::span<const CompiledDesign> { inputs }.subspan(index + 1U),
                &input);
        }
        if (!register_definitions(
                input, units, digests, classes, udps, collision)) {
            return { std::nullopt, std::move(collision) };
        }
        auto input_records = std::move(input.semantics).take_records();
        if (!relocation_fits(records, input_records)) {
            return { std::nullopt,
                "compiled-HIR ID relocation exceeds the 32-bit ID space" };
        }
        const auto relocation = relocation_for(records);
        relocate(input_records, relocation);
        relocate_hir(input.systemverilog_hir, relocation);
        relocate_hir(input.vhdl_hir, relocation);
        std::vector<CompiledReference> references;
        for (auto reference : input.references()) {
            if (!reference.systemverilog_package_member
                && !reference.systemverilog_type_target) {
                continue;
            }
            relocate(reference, relocation);
            references.push_back(std::move(reference));
        }
        merge_linked_sources(relocation, source_index, input_records,
            input.systemverilog_hir, input.vhdl_hir, references);
        for (auto& reference : references) {
            output.mutable_references().push_back(std::move(reference));
        }
        append_records(records, std::move(input_records));
        append_hir(
            output.systemverilog_hir,
            std::move(input.systemverilog_hir));
        append_hir(output.vhdl_hir, std::move(input.vhdl_hir));
    }
    auto model = Model::from_records(std::move(records));
    if (!model) {
        return { std::nullopt,
            "compiled-HIR ID relocation produced an invalid semantic model" };
    }
    output.semantics = std::move(*model);
    return finalize_linked_design(std::move(output));
}

} // namespace fsim::semantic
