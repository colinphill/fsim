// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/systemverilog_hir.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::semantic {

class CompiledDesignResolver;
class SpecializedHirUnit;

/// The resolved shape of a SystemVerilog data type in one specialization:
/// typedefs and type parameters are followed, and the use-site declarators
/// are kept. Two types match (IEEE 1800-2017 6.22.1) when their canonical
/// spellings are equal.
struct SystemVerilogTypeDescriptor {
    enum class Kind : std::uint8_t {
        integer_atom,
        integer_vector,
        real,
        shortreal,
        realtime,
        string,
        chandle,
        event,
        enumeration,
        structure,
        union_type,
        class_handle,
        interface,
        other,
    };

    struct Dimension {
        std::optional<std::int64_t> left;
        std::optional<std::int64_t> right;
        // A dynamic, queue or associative dimension has no bounds; the
        // maximum index of a bounded queue is `right`.
        std::string container;
        // An associative dimension's index type, described, unless the
        // index is a wildcard (IEEE 1800-2023 7.8.1).
        std::vector<SystemVerilogTypeDescriptor> index;
        bool wildcard_index { };
        // The form of a dynamic, queue or associative dimension.
        std::optional<sv::TypeForm> form;
    };

    Kind kind { Kind::other };
    // The built-in type of an integer atom or vector (`int`, `logic`).
    support::SystemVerilogBuiltinType builtin {
        support::SystemVerilogBuiltinType::none };
    bool is_signed { };
    bool four_state { };
    // Packed dimensions, outermost first.
    std::vector<Dimension> packed;
    // Unpacked dimensions, outermost first.
    std::vector<Dimension> unpacked;
    // The declaration of a nominal type: an enum, struct, union or class
    // matches only itself (6.22.1).
    std::optional<TypeId> nominal;
    std::string nominal_name;
    // The width of one element: the packed width without unpacked
    // dimensions.
    std::optional<std::uint64_t> bits;
    // A packed structure or union (IEEE 1800-2023 7.2.1, 7.3.1).
    bool packed_aggregate { };

    /// The bit-stream width (IEEE 1800-2017 20.6.2): the element width times
    /// every fixed unpacked dimension; nullopt for a variable-size dimension.
    [[nodiscard]] std::optional<std::uint64_t> total_bits() const;

    /// A deterministic spelling of the type's matching identity. A queue's
    /// bound is no part of it (6.22.1 f); `queue_bounds` adds it, for a use
    /// that still differs by it.
    [[nodiscard]] std::string canonical(bool queue_bounds = false) const;
};

/// How a context reads the parts of a resolved type: the type of an element
/// or an index, a dimension's bounds, and the name of an enumeration,
/// structure, union or class (`nominal`, `nominal_name`).
struct SystemVerilogTypeShapeContext {
    std::function<std::optional<SystemVerilogTypeDescriptor>(
        const sv::TypeReference&)>
        describe;
    std::function<SystemVerilogTypeDescriptor::Dimension(
        const sv::PackedRange&)>
        dimension;
    std::function<void(const sv::TypeReference&, SystemVerilogTypeDescriptor&)>
        name;
};

/// Describe a type whose typedefs are followed already; `bits` is set for
/// the types of predefined width only.
[[nodiscard]] std::optional<SystemVerilogTypeDescriptor>
describe_systemverilog_type_shape(const sv::TypeReference& resolved,
    const SystemVerilogTypeShapeContext& context);

/// Describe a type reference used in `scope` of a specialization; nullopt
/// when it does not resolve.
[[nodiscard]] std::optional<SystemVerilogTypeDescriptor>
describe_systemverilog_type(const SpecializedHirUnit& unit,
    const sv::TypeReference& type, ScopeId scope);

/// Describe the self-determined type of an expression (IEEE 1800-2017 6.23,
/// 11.6.1): a name gives its declared type and an operator its result type.
/// A `type(...)` operand that names a type gives that type.
[[nodiscard]] std::optional<SystemVerilogTypeDescriptor>
describe_systemverilog_expression_type(const SpecializedHirUnit& unit,
    ExpressionId expression);

/// The type reference denoting a described type, so that `type(expression)`
/// used as a data type resolves like an ordinary declaration type.
[[nodiscard]] std::optional<sv::TypeReference>
systemverilog_type_reference(const SystemVerilogTypeDescriptor& type);

/// The type of an element of a value of `type`: its outermost unpacked
/// dimension selected (IEEE 1800-2023 7.4.6, 7.5, 7.8, 7.10); nullopt when
/// the type has no unpacked dimension.
[[nodiscard]] std::optional<sv::TypeReference>
systemverilog_element_type(const sv::TypeReference& type);

/// Whether `record` selects one element or bit, `a[i]` (IEEE 1800-2023
/// 7.4.6, 11.5.1): operand 0 is `a`, operand 1 the index.
[[nodiscard]] bool systemverilog_element_select(
    const sv::Expression& record) noexcept;

/// The segments of a dotted name `a.b.c`, split at each '.' outside an
/// escaped identifier (IEEE 1800-2023 5.6.1, 23.6).
[[nodiscard]] std::vector<std::string_view>
systemverilog_dotted_segments(std::string_view text);

/// How a context resolves what the exact expression typer reads: an
/// expression record, a data object's declared type, a dotted name of a
/// structure member, a class property, and the self-determined type of any
/// other expression. Unset optional members type nothing.
struct SystemVerilogExpressionTypeContext {
    std::function<const sv::Expression*(ExpressionId)> expression;
    std::function<std::optional<sv::TypeReference>(DeclarationId)>
        declared_type;
    std::function<std::optional<sv::TypeReference>(const sv::Expression&)>
        dotted;
    std::function<std::optional<sv::TypeReference>(const sv::Expression&)>
        class_property;
    // The type of the class member `record` accesses (a property, a
    // method's result) as a value of the class type `receiver` sees it:
    // the member's declared type in the receiver's specialization (IEEE
    // 1800-2023 8.25); unset or none keeps the declared type.
    std::function<std::optional<sv::TypeReference>(
        const sv::TypeReference&, const sv::Expression&)>
        class_member;
    // The return type of the function a call names (IEEE 1800-2023
    // 13.4.1); none for a void function or a declaration of another kind.
    std::function<std::optional<sv::TypeReference>(DeclarationId)>
        callable_return;
    // The type of member `member` of a value of the structure or union
    // type `aggregate` (IEEE 1800-2023 7.2, 7.3); none for another type.
    std::function<std::optional<sv::TypeReference>(
        const sv::TypeReference&, std::string_view)>
        structure_member;
    std::function<std::optional<sv::TypeReference>(ExpressionId)> fallback;
    // The type a type reference denotes where it is used (a typedef
    // followed, a type parameter's actual); unset keeps it as written.
    std::function<sv::TypeReference(const sv::TypeReference&, ScopeId)>
        effective;
};

/// The exact type an expression denotes (6.23) in `context`: one typer for
/// every reader (a specialized unit, class specialization). The
/// sv_foreach_index node of a foreach position denotes its loop variable's
/// type (12.7.3): the index type of an associative position, int for any
/// other.
[[nodiscard]] std::optional<sv::TypeReference> systemverilog_expression_type(
    const SystemVerilogExpressionTypeContext& context, ExpressionId expression);

/// The type a name selected from a type parameter denotes in `unit`
/// (`T::t`; IEEE 1800-2023 6.20.3, 8.25.1), for the readers of an
/// expression that may name a type (`$bits(T::t)`, 20.6.2):
/// CompiledDesignResolver::systemverilog_dependent_type of its name. None
/// for any other expression, and when the member is not a type.
[[nodiscard]] std::optional<sv::TypeReference> systemverilog_dependent_type(
    const SpecializedHirUnit& unit, ExpressionId expression);

/// The class type whose static member `record` selects (IEEE 1800-2023
/// 8.9, 8.10, 8.25, 8.25.1), typed in `unit`: the class its scope names
/// (sv::class_owner_type), or the declared type of the handle it is
/// selected through (class_receiver). None when it names neither, or when
/// the handle has no class type here.
[[nodiscard]] std::optional<sv::TypeReference> systemverilog_selected_class(
    const SpecializedHirUnit& unit, const sv::Expression& record);

/// The record the dependent member selection `record` (marker
/// sv_dependent_select: member `marker_argument` of operand 0) denotes in
/// `unit`, where its receiver is typed (IEEE 1800-2023 8.25, 8.4, 7.2):
/// for a class handle, the access of the property of that name the class
/// declares or inherits (8.13), as a known class's property access is
/// written (its member identity; the receiver kept, none for a static
/// property); for a value of any other type, a member selection
/// (sv_select). None when the receiver is not typed in `unit`, or its
/// class has no such property visible where the selection is written
/// (8.18); `reason` (if given) then tells why.
[[nodiscard]] std::optional<sv::Expression>
bind_systemverilog_dependent_select(const SpecializedHirUnit& unit,
    const sv::Expression& record, std::string* reason = nullptr);

/// The task call the dependent method call statement `record` (task_marker
/// sv_dependent_method: method `task_marker_argument` of the receiver in
/// task argument 0, then the arguments as written) denotes in `unit`
/// (IEEE 1800-2023 8.25, 8.13, 13.4.1): the task form of a call of the task
/// or function of that name the receiver's class declares or inherits,
/// nearest first (sv_task; sv_static_task without the receiver, 8.10). The
/// built-in pre_randomize and post_randomize, when no class declares them,
/// are a null statement (18.6.2). None as bind_systemverilog_dependent_select.
[[nodiscard]] std::optional<sv::Statement>
bind_systemverilog_dependent_task(const SpecializedHirUnit& unit,
    const sv::Statement& record, std::string* reason = nullptr);

/// The declared type of the class property `record` accesses (8.4, 8.9): a
/// property access by its member identity, a container property node
/// (`h.m`, sv_container_property) and an element of one (`h.m[i]`,
/// sv_container_index) by the identity they carry, as `resolver` resolves
/// it; nothing for any other expression.
[[nodiscard]] std::optional<sv::TypeReference>
systemverilog_class_property_type(
    const CompiledDesignResolver& resolver, const sv::Expression& record);

/// The exact type an expression denotes in a specialization (6.23): a data
/// object's declared type, an element select's element type, a class
/// property's declared type, and otherwise the self-determined type of the
/// operators (describe_systemverilog_expression_type).
[[nodiscard]] std::optional<sv::TypeReference>
systemverilog_expression_type_reference(
    const SpecializedHirUnit& unit, ExpressionId expression);

/// How a kept foreach statement iterates one loop position (IEEE 1800-2023
/// 12.7.3): over the bounds of its element's first dimension ($left to
/// $right, 20.7), over the collection's dimension by number (a collection
/// whose dimensions all have fixed bounds, or a position after an omitted
/// one), with first() and next() over an
/// associative array's indices (7.9.4, 7.9.5), over a string's characters
/// (6.16), or not at all (an omitted loop variable, 12.7.3).
enum class SystemVerilogForeachForm : std::uint8_t {
    bounded,
    numbered,
    associative,
    string,
    skipped,
};

/// The one decision of how a foreach statement iterates, per position, in
/// a specialization; `rank` is the collection's number of dimensions when
/// its type determines it (unpacked, then packed), for the excess check.
struct SystemVerilogForeachPlan {
    std::vector<SystemVerilogForeachForm> positions;
    std::optional<std::size_t> rank;
    // An associative or string position after an omitted one: it iterates
    // an element no loop variable selects.
    std::optional<std::size_t> unselected_element;
};

/// The loop variables of a kept foreach statement's sv_foreach condition,
/// one per position, after its collection.
[[nodiscard]] std::size_t systemverilog_foreach_positions(
    const sv::Expression& condition) noexcept;

/// The query `query` of position `position` of a kept foreach statement's
/// sv_foreach condition (support::ForeachQuery).
[[nodiscard]] ExpressionId systemverilog_foreach_query(
    const sv::Expression& condition, std::size_t position,
    support::ForeachQuery query);

/// The plan of a kept foreach statement (its sv_foreach condition) in a
/// specialization; a position whose loop variable the frontend synthesized
/// (an omitted one) is skipped.
[[nodiscard]] std::optional<SystemVerilogForeachPlan>
systemverilog_foreach_plan(const SpecializedHirUnit& unit,
    const sv::Expression& condition);

/// The same plan in a typing context (a class specialization's); whether
/// the frontend synthesized a loop variable's declaration (an omitted
/// position) is `synthesized`'s answer.
[[nodiscard]] std::optional<SystemVerilogForeachPlan>
systemverilog_foreach_plan(const SystemVerilogExpressionTypeContext& context,
    const sv::Expression& condition,
    const std::function<bool(DeclarationId)>& synthesized);

/// Whether two types match (IEEE 1800-2017 6.22.1).
[[nodiscard]] bool systemverilog_types_match(
    const SystemVerilogTypeDescriptor& left,
    const SystemVerilogTypeDescriptor& right);

} // namespace fsim::semantic
