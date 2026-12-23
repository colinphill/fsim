// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/support/dpi_identity.hpp"
#include "fsim/support/builtin_method.hpp"
#include "fsim/support/expression_marker.hpp"
#include "fsim/support/gate_driver.hpp"
#include "fsim/support/rare_vector.hpp"
#include "fsim/support/scoped_name.hpp"
#include "fsim/support/sva_marker.hpp"
#include "fsim/support/systemverilog_builtin_type.hpp"
#include "fsim/support/vhdl_entity_class.hpp"
#include "fsim/support/uvm_role.hpp"
#include "fsim/support/vhdl_operator.hpp"
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace fsim::frontend {
enum class UnitKind {
    VhdlEntity,
    VhdlArchitecture,
    VhdlConfiguration,
    VhdlPackage,
    VhdlContext,
    SystemVerilogPackage,
    SystemVerilogInterface,
    VerilogModule,
    SystemVerilogProgram,
    VhdlPslVerificationUnit,
    SystemVerilogConfiguration,
    SystemVerilogBind,
};
enum class PortDirection {
    Unknown,
    Input,
    Output,
    Inout,
    Ref,
    Buffer,
};
enum class ValueDomain {
    Unknown,
    Bit2,
    Logic4,
    Logic9,
    Boolean,
    Integer,
    String,
};

struct PackedRange {
    std::int64_t left { };
    std::int64_t right { };
    bool descending { true };

    [[nodiscard]] std::uint64_t width() const noexcept;
};

/// A pattern of a `case ... matches` item or `matches` operator (IEEE
/// 1800-2023 12.6): `.*` (wildcard), `.v` (bind: text is v), `tagged m p`
/// (tagged: text is m, the nested pattern its operand), `'{...}`
/// (structure: aggregate choices and operands), `p &&& guard` (guard:
/// operands pattern and guard), or a malformed one (unsupported).
enum class SystemVerilogPatternKind : std::uint8_t {
    none,
    wildcard,
    bind,
    tagged,
    structure,
    guard,
    unsupported,
};

enum class ExpressionKind {
    Invalid,
    Identifier,
    IntegerLiteral,
    BooleanLiteral,
    LogicLiteral,
    StringLiteral,
    Unary,
    Update,
    Binary,
    Call,
    Index,
    Slice,
    Aggregate,
    Concatenation,
    Replication,
    // Source-spanned SystemVerilog assignment-pattern `default` choice. This
    // is association metadata, never an ordinary identifier expression.
    DefaultChoice,
    // VHDL-2019 `expression when condition else expression`. Operands are
    // condition, selected result, and remaining conditional/final result.
    Conditional,
    // A SystemVerilog case pattern (IEEE 1800-2023 12.6), of the form its
    // systemverilog_pattern names; a structure pattern is an Aggregate.
    Pattern,
};

// `text` contains the identifier/literal/operator/callee. Operands retain
// source order for language-independent lowering.
struct Type;
struct VhdlAliasSignature;

struct Expression;

// One identifier of a selected or scoped name as the parser read it
// (`a.b.c`, `p::c::f`; IEEE 1800-2023 8.23, 23.6, 23.7): `scoped` when `::`
// precedes it, rather than `.`. `indices` are the constant selects written
// after it (`a[1]` in `u.a[1].m`, 23.6), outermost first.
struct NameComponent {
    std::string name;
    bool scoped { };
    support::RareVector<Expression> indices { };
};

struct Expression {
    ExpressionKind kind { ExpressionKind::Invalid };
    std::string text;
    std::vector<Expression> operands;
    SourceSpan span;
    // One-based position in the preprocessed SystemVerilog token stream.
    // Zero means the node was synthesized or has no ordering provenance.
    std::uint64_t systemverilog_source_order { };
    // Aggregate choices parallel operands. Empty denotes positional; named,
    // `others`, `@array`, SystemVerilog `@key`, and `default` associations retain
    // their source choices in aggregate_choice_expressions. A SystemVerilog
    // default retains one source-spanned DefaultChoice node.
    support::RareVector<std::string> aggregate_choices { };
    // The synthesized kind of each choice (`key`, the inline-constraint
    // choices), parallel to aggregate_choices when not empty; read it through
    // aggregate_choice_marker.
    support::RareVector<support::ExpressionMarker> aggregate_choice_markers { };
    support::RareVector<std::vector<Expression>>
        aggregate_choice_expressions { };
    // Preserve contextual VHDL nominal typing when enumeration constants or
    // user-defined attribute values are substituted into expressions.
    std::string nominal_type;
    // `nominal_type` names a predefined type the tool supplies (see
    // Type::builtin_nominal).
    bool builtin_nominal { };
    // Verilog/SystemVerilog source string literals are decoded once by the
    // parser. The original token spelling remains in text for diagnostics and
    // cache/source provenance.
    support::RareOptional<std::string> decoded_string;
    support::RareOptional<SystemVerilogDecimalLiteral> systemverilog_decimal_literal;
    // An unbased unsized literal's value (5.7.1); none on every other node.
    support::UnbasedUnsizedLiteral unbased_unsized {
        support::UnbasedUnsizedLiteral::none };
    support::RareVector<std::string> call_argument_names;
    support::RareVector<PortDirection> call_argument_directions;
    // The identifiers of a selected or scoped name, in source order; empty
    // for a simple name and for any other node.
    support::RareVector<NameComponent> name_components;
    std::uint64_t call_result_width { };
    ValueDomain call_result_domain { ValueDomain::Unknown };
    bool call_result_signed { };
    SystemVerilogScalarKind systemverilog_scalar_kind {
        SystemVerilogScalarKind::None
    };
    // Preserve the selected package prefix for a VHDL operator-symbol call.
    // `text` remains the operator token consumed by expression lowering.
    support::RareOptional<std::string> selected_operator_prefix;
    // A VHDL operator symbol written as a function call (`"not"(s)`), which
    // may name a port conversion function (IEEE 1076-2008 6.5.7.1).
    bool vhdl_operator_symbol_call { };
    // The operator symbol a VHDL operator node was written with (IEEE
    // 1076-2019 9.2), assigned once by the parser from the token it read
    // (gate BD2 E7.0); none on every other node (a range or slice
    // direction, a SystemVerilog node). `text` keeps the symbol for
    // display.
    support::VhdlOperator vhdl_operator { support::VhdlOperator::none };
    // Exact token spelling for a VHDL selected name containing an extended
    // identifier. `text` remains the decoded lowering spelling.
    support::RareOptional<std::string> vhdl_selected_name_spelling;
    // A VHDL node the parser made that is not a name of the source though
    // its kind would say so: the conditional form `?:` (9.2.9 / 10.5.3), the
    // reserved word `open` as an actual (6.5.7). Its HIR carries no
    // referenced name.
    bool vhdl_not_a_name { };
    GeneratedTextKind generated_text { GeneratedTextKind::none };
    SystemVerilogPatternKind systemverilog_pattern {
        SystemVerilogPatternKind::none
    };
    // The target of a cast `target'(value)` (IEEE 1800-2023 6.24.1) and, for
    // a built-in data type target, its kind; `none` on every other node.
    support::SystemVerilogCastTarget systemverilog_cast_target {
        support::SystemVerilogCastTarget::none };
    support::SystemVerilogBuiltinType systemverilog_cast_builtin {
        support::SystemVerilogBuiltinType::none };
    // An identifier that is a built-in data type keyword (IEEE 1800-2023
    // 6.11), as a pattern key (`'{int: 0}`, 10.9.2) or a type operand
    // (`$typename(int)`, 20.6.1): the type it names; `none` otherwise.
    support::SystemVerilogBuiltinType systemverilog_keyword_type {
        support::SystemVerilogBuiltinType::none };
    // The kind of a node a parser or resolution pass synthesized (a class
    // property read, a container method, a streaming slice, a VHDL
    // dereference) and its payload (a member identity, a unit name, a
    // width); `none` and empty on a node written in the source. The text of
    // a marked node is empty.
    support::ExpressionMarker marker { support::ExpressionMarker::none };
    std::string marker_argument;
    // The built-in method (IEEE 1800-2023 6.16, 6.19.5, 7.5-7.12) a method
    // call `receiver.name(...)` names; `none` for any other node. Readers
    // take the method from here, never from the call's text.
    support::BuiltinMethod builtin_method { support::BuiltinMethod::none };
    // The identity of the class a class-member marker (sv_property,
    // sv_method, sv_new_constructor, ...) is bound to: the class declaring
    // the member, or the class itself for a constructor or $cast; empty for
    // every other marker and for a built-in or library intrinsic payload.
    std::string marker_owner;
    // The member's own identifier a class-member marker (sv_property,
    // sv_static_property, sv_container_property, sv_method,
    // sv_static_method, ...) names; marker_argument spells its identity for
    // display and lookup by identity. Readers take the member from here,
    // never by splitting marker_argument (gate BE R5). Empty otherwise.
    std::string marker_member;
    // The signature after the prefix of a VHDL attribute name
    // `f [t return r]'a` (IEEE 1076-2019 8.6): it selects one of the
    // overloaded subprograms or enumeration literals the prefix names.
    // Unset on every other node.
    std::shared_ptr<const VhdlAliasSignature> vhdl_attribute_signature;
    // The data type of `type(data_type)` (IEEE 1800-2017 6.23); a
    // `type(expression)` keeps its expression as the only operand.
    std::shared_ptr<const Type> systemverilog_type_operand;
    // The parameterized class a static member selection names
    // (`C#(int)::f()`, IEEE 1800-2017 8.25.1), with its actuals.
    std::shared_ptr<const Type> systemverilog_class_owner;
    // The actuals of a `C#(...)` selection as parsed, so they bind as
    // expressions and types rather than text (IEEE 1800-2017 8.25.1). The
    // type's spelling is the selection prefix of `text` they belong to.
    std::shared_ptr<const Type> systemverilog_class_selection;
    // Whether operand 0 of a static class member selection (sv_static_*) is
    // the handle it is selected through (`h.s`, `h.f()`, `h.t()`; IEEE
    // 1800-2023 8.9, 8.10): not an argument and not evaluated; the class
    // its declared type names is the one whose member is selected (8.25).
    bool systemverilog_static_receiver { false };
    Expression() = default;

    Expression(
        ExpressionKind expression_kind, std::string expression_text,
        std::vector<Expression> expression_operands, SourceSpan expression_span,
        std::vector<std::string> expression_aggregate_choices = { },
        std::vector<std::vector<Expression>>
            expression_aggregate_choice_expressions = { },
        std::string expression_nominal_type = { },
        std::optional<std::string> expression_decoded_string = std::nullopt)
        : kind(expression_kind)
        , text(std::move(expression_text))
        , operands(std::move(expression_operands))
        , span(std::move(expression_span))
        , aggregate_choices(std::move(expression_aggregate_choices))
        , aggregate_choice_expressions(
              std::move(expression_aggregate_choice_expressions))
        , nominal_type(std::move(expression_nominal_type))
        , decoded_string(std::move(expression_decoded_string))
    {
    }

    [[nodiscard]] bool valid() const noexcept
    {
        return kind != ExpressionKind::Invalid;
    }
};

// The part of a name written with `::` (`p::C::x` of `p::C::x.m`), as
// identifiers: every component up to the last one `::` precedes, or the
// first alone when none is scoped; the one identifier a simple name is
// (gate BE R5). Readers take the parts from here, never from text.
[[nodiscard]] inline support::ScopedName expression_scope_path(
    const Expression& expression)
{
    const auto& components = expression.name_components;
    if (components.empty()) {
        return expression.text.empty()
            ? support::ScopedName {}
            : support::scoped_name(expression.text);
    }
    std::size_t end = 1U;
    for (std::size_t position = 1U; position < components.size(); ++position) {
        if (components[position].scoped) {
            end = position + 1U;
        }
    }
    support::ScopedName result;
    result.components.reserve(end);
    for (std::size_t position = 0U; position < end; ++position) {
        result.components.push_back(components[position].name);
    }
    return result;
}

// Whether the name was written with `::`.
[[nodiscard]] inline bool expression_scoped(const Expression& expression)
{
    for (const auto& component : expression.name_components) {
        if (component.scoped) {
            return true;
        }
    }
    return false;
}

// Name an identifier expression `path` (`p::x`, or `x` alone): text spells
// it and name_components holds its identifiers (gate BE R5).
inline void set_expression_scoped_name(
    Expression& expression, const support::ScopedName& path)
{
    expression.text = support::spelled(path);
    expression.name_components.clear();
    if (path.scoped()) {
        for (std::size_t position = 0U; position < path.size(); ++position) {
            expression.name_components.push_back(
                { path.components[position], position != 0U });
        }
    }
}

/// The synthesized kind of aggregate choice `index`; `none` for a choice
/// written in the source.
[[nodiscard]] inline support::ExpressionMarker aggregate_choice_marker(
    const Expression& expression, const std::size_t index) noexcept
{
    return index < expression.aggregate_choice_markers.size()
        ? expression.aggregate_choice_markers[index]
        : support::ExpressionMarker::none;
}

/// Appends an aggregate choice spelling and the marker that goes with it,
/// keeping the marker list parallel (a missing entry reads as `none`).
inline void push_aggregate_choice(Expression& expression,
    std::string spelling, const support::ExpressionMarker marker)
{
    const auto index = expression.aggregate_choices.size();
    expression.aggregate_choices.push_back(std::move(spelling));
    if (marker != support::ExpressionMarker::none) {
        expression.aggregate_choice_markers.resize(index + 1U);
        expression.aggregate_choice_markers[index] = marker;
    }
}

/// A synthesized call node of kind `marker` with payload `argument`.
[[nodiscard]] inline Expression marked_expression(
    const support::ExpressionMarker marker, std::string argument,
    std::vector<Expression> operands, SourceSpan span)
{
    Expression expression { ExpressionKind::Call, { }, std::move(operands),
        std::move(span) };
    expression.marker = marker;
    expression.marker_argument = std::move(argument);
    return expression;
}

/// A cast of `operand` to the built-in data type `kind` (IEEE 1800-2023
/// 6.24.1), with its typed target.
[[nodiscard]] inline Expression systemverilog_builtin_cast(
    const support::SystemVerilogBuiltinType kind, Expression operand,
    SourceSpan span)
{
    auto cast = marked_expression(support::ExpressionMarker::sv_cast, { },
        { std::move(operand) }, std::move(span));
    cast.systemverilog_cast_target = support::SystemVerilogCastTarget::builtin;
    cast.systemverilog_cast_builtin = kind;
    return cast;
}

/// A cast of `operand` to the constant size `width` (IEEE 1800-2023 6.24.1),
/// with its typed target.
[[nodiscard]] inline Expression systemverilog_size_cast(
    const std::uint64_t width, Expression operand, SourceSpan span)
{
    auto cast = marked_expression(support::ExpressionMarker::sv_cast,
        std::to_string(width), { std::move(operand) }, std::move(span));
    cast.systemverilog_cast_target = support::SystemVerilogCastTarget::size;
    return cast;
}

/// The frontend represents a SystemVerilog expression-sized cast with its
/// constant size expression first and the value being cast second.
[[nodiscard]] inline const Expression* systemverilog_cast_value_operand(
    const Expression& expression) noexcept
{
    if (expression.kind != ExpressionKind::Call) {
        return nullptr;
    }
    if (expression.marker == support::ExpressionMarker::sv_size_cast
        && expression.operands.size() == 2U) {
        return &expression.operands[1U];
    }
    if (expression.marker == support::ExpressionMarker::sv_cast
        && expression.operands.size() == 1U) {
        return &expression.operands.front();
    }
    return nullptr;
}

[[nodiscard]] inline const Expression* systemverilog_cast_size_operand(
    const Expression& expression) noexcept
{
    return expression.kind == ExpressionKind::Call
            && expression.marker == support::ExpressionMarker::sv_size_cast
            && expression.operands.size() == 2U
        ? &expression.operands.front()
        : nullptr;
}

struct DelayAlternative {
    std::uint64_t magnitude { };
    std::uint64_t divisor { 1 };
    std::string unit;
    // A locally constant SystemVerilog delay expression. Literal delays keep
    // this empty. Before elaboration, `magnitude` is the physical-unit scale;
    // after project time normalization it is the tick scale applied to the
    // independently specialized expression value.
    std::optional<Expression> expression;
    SourceSpan span;
};

struct Delay {
    std::uint64_t magnitude { };
    // Exact decimal denominator retained until project time normalization.
    // Integer/VHDL delays use one.
    std::uint64_t divisor { 1 };
    // Empty when the source supplies no physical unit or active `timescale.
    std::string unit;
    // Present for a locally constant SystemVerilog delay expression or a VHDL
    // physical-time expression that is not the legacy integer/unit literal.
    // Language-specific semantic analysis resolves it into project ticks.
    std::optional<Expression> expression;
    // Present together only for a parenthesized min:typ:max delay triple.
    std::optional<DelayAlternative> minimum;
    std::optional<DelayAlternative> typical;
    std::optional<DelayAlternative> maximum;
    // Parenthesized transition-delay values after the first. Continuous
    // assignments accept fall and turnoff values; supported gate primitives
    // accept a fall value.
    std::vector<Delay> additional_values;
    SourceSpan span;
};

/// IEEE 1364 drive/charge strength rank, ordered from no drive to supply.
enum class VerilogStrength : std::uint8_t {
    HighZ,
    Small,
    Medium,
    Weak,
    Large,
    Pull,
    Strong,
    Supply,
};

/// Distinct strengths contributed when a Verilog driver produces zero or one.
struct VerilogDriveStrength {
    VerilogStrength zero { VerilogStrength::Strong };
    VerilogStrength one { VerilogStrength::Strong };
    SourceSpan span;

    friend bool operator==(const VerilogDriveStrength&,
        const VerilogDriveStrength&) = default;
};

/// Charge retained by a trireg after its active drivers disconnect.
struct VerilogChargeStrength {
    VerilogStrength rank { VerilogStrength::Medium };
    SourceSpan span;

    friend bool operator==(const VerilogChargeStrength&,
        const VerilogChargeStrength&) = default;
};

struct PackedRangeExpression {
    Expression left;
    Expression right;
    SourceSpan span;
    // VHDL ranges retain their explicit `downto`/`to` direction. Verilog and
    // SystemVerilog leave this empty and derive direction from evaluated bounds.
    std::optional<bool> descending;
    // The elements this dimension selects are of a signed named type, such as
    // `named_t [1:0]` with `typedef logic signed [2:0] named_t`; selecting
    // one keeps that type's signedness (IEEE 1800-2023 7.4.1).
    bool element_signed { };
};

/// A concrete scalar constraint for VHDL's bounded integer family.
///
/// This is deliberately separate from PackedRange: an integer always occupies
/// the runtime's signed 32-bit representation, regardless of the number of
/// values admitted by its subtype.
struct IntegerRange {
    std::int64_t left { };
    std::int64_t right { };
    bool descending { };

    [[nodiscard]] bool contains(const std::int64_t value) const noexcept
    {
        const auto lower = descending ? right : left;
        const auto upper = descending ? left : right;
        return value >= lower && value <= upper;
    }
};

struct IntegerRangeExpression {
    Expression left;
    Expression right;
    SourceSpan span;
    bool descending { };
    bool direction_from_bounds { };
};

/// A concrete constraint over declaration-order VHDL enumeration ordinals.
///
/// The base enumeration's literal table and nominal identity remain on Type.
/// Direction affects left/right adjacency and default initialization, while
/// membership is the inclusive interval between the two ordinals.
struct EnumerationRange {
    std::int64_t left { };
    std::int64_t right { };
    bool descending { };

    [[nodiscard]] bool contains(const std::int64_t value) const noexcept
    {
        const auto lower = descending ? right : left;
        const auto upper = descending ? left : right;
        return value >= lower && value <= upper;
    }
};

/// A not-yet-resolved scalar range on a named VHDL subtype indication.
///
/// Elaboration determines whether the named base is integer-family or an
/// enumeration, then moves the expression into the corresponding typed range.
struct DiscreteRangeExpression {
    Expression left;
    Expression right;
    SourceSpan span;
    bool descending { };
    // A VHDL range attribute or subtype name (`x'range`, `T`) whose bounds
    // are `'left`/`'right` expressions. Resolve direction from that source
    // range; endpoint order alone does not determine it, especially for
    // singleton or null ranges (IEEE 1076-2008 5.2.1, 16.2.3).
    bool direction_from_bounds { };
};

// A VHDL-2008 element constraint (IEEE 1076-2008 5.3.2.1, 5.3.3.1).  The
// path walks from the constrained subtype through array elements ("") and
// record elements (their simple names) to the constrained element.
struct VhdlElementConstraint {
    std::vector<std::string> path;
    std::vector<DiscreteRangeExpression> ranges;
};

struct Type;
struct VhdlProtectedInfo;

enum class VhdlUnspecifiedTypeClass : std::uint8_t {
    None,
    Private,
    Scalar,
    Discrete,
    Integer,
    Physical,
    Floating,
    Array,
    Access,
    File,
};

/// A VHDL-2019 unspecified type profile. Array profiles retain index types
/// followed by their element type; access and file profiles retain their one
/// designated or element type. The source-derived identity ties multiple
/// names from one interface declaration to one inferred actual type.
struct VhdlUnspecifiedTypeInfo {
    VhdlUnspecifiedTypeClass type_class { VhdlUnspecifiedTypeClass::None };
    std::vector<Type> component_types;
    std::size_t array_index_count { };
    // An array profile whose indexes are index subtype definitions
    // (`T range <>`, IEEE 1076-2019 6.5.3.2): an unconstrained array type.
    bool unconstrained { };
    std::string inference_identity;
    SourceSpan span;
};

struct PackedMember {
    std::string name;
    ValueDomain domain { ValueDomain::Unknown };
    std::string spelling;
    std::optional<PackedRange> packed_range;
    bool is_signed { };
    support::RareOptional<PackedRangeExpression> packed_range_expression;
    // Normalized offset from the least-significant bit of the containing
    // packed aggregate. Filled once every member width is concrete.
    std::uint64_t lsb_offset { };
    SourceSpan span;
    // Empty for an unconstrained scalar leaf and exactly one element for a
    // constrained scalar, nested packed aggregate, or enum member. Recursion
    // keeps Type value-copy semantics without embedding Type in every member.
    std::vector<Type> nested_types;
    // Optional SystemVerilog member default. Parameter substitution retains a
    // normalized contextual packed constant before runtime default construction.
    std::optional<Expression> initializer;
    // A member of an unpacked structure declared rand or randc (IEEE
    // 1800-2017 18.4).
    bool random { };
    // The SystemVerilog built-in type `spelling` names (Type's field of the
    // same name); `none` for VHDL record elements.
    support::SystemVerilogBuiltinType systemverilog_builtin {
        support::SystemVerilogBuiltinType::none };
    // The type mark of a VHDL record element's subtype indication as
    // written (Type::vhdl_written_type_mark; IEEE 1076-2019 5.3.3, 6.3),
    // kept for an element whose nested_types is empty.
    std::string vhdl_written_type_mark;
    SourceSpan vhdl_written_type_mark_span;
    // A VHDL record element written as an extended identifier (IEEE
    // 1076-2019 15.4.3): the identifier as written, backslashes included,
    // which `name` (its decoded spelling) cannot tell from a basic one;
    // empty for a basic identifier and for every other member.
    std::string vhdl_extended_identifier { };

    [[nodiscard]] std::optional<std::uint64_t> width() const noexcept;
};

/// One source-ordered index subtype and optional constraint from a VHDL array
/// type declaration. The complete dimension list remains frontend metadata
/// until elaboration constructs a concrete multidimensional layout.
struct VhdlArrayDimension {
    std::string index_subtype;
    SourceSpan index_span;
    // The dimension is a discrete range (`array (0 to 3)`): no index subtype
    // is written; index_subtype names INTEGER for the existing layout path,
    // while the index type is that of the range (IEEE 1076-2019 5.3.2.2).
    bool index_subtype_implied { };
    std::optional<IntegerRange> index_base_range;
    std::optional<DiscreteRangeExpression> constraint;
    // Concrete source-direction range after specialization. Null ranges remain
    // present so later semantics can distinguish them from unconstrained ones.
    std::optional<IntegerRange> range;
    bool null { };
    // Packed-bit distance between adjacent elements in this dimension. The
    // rightmost dimension varies fastest.
    std::uint64_t stride { };
    bool unconstrained { };
};

/// Source-level metadata for a VHDL array type.
///
/// The common runtime may store a supported scalar-element array in the same
/// packed representation as a built-in vector, but the frontend retains the
/// nominal array declaration, every index subtype, the complete element type,
/// and constraint state so legality and hierarchy checks never infer
/// compatibility from width alone. The scalar fields mirror the first
/// dimension and scalar element for the existing one-dimensional execution
/// path; new code should use dimensions and element_types.
struct VhdlArrayInfo {
    std::string index_subtype;
    SourceSpan index_span;
    std::optional<IntegerRange> index_base_range;
    std::string element_spelling;
    std::string element_named_type;
    SourceSpan element_span;
    ValueDomain element_domain { ValueDomain::Unknown };
    bool unconstrained { };
    // Concrete packed width across every dimension and the complete element
    // subtype. Zero denotes a concrete null array; empty denotes an indefinite
    // array whose layout still depends on an object or subtype constraint.
    std::optional<std::uint64_t> flat_width;
    std::vector<VhdlArrayDimension> dimensions;
    // Exactly one entry for a retained declaration. Vector-backed recursion
    // follows PackedMember::nested_types without embedding Type directly.
    std::vector<Type> element_types;
};

/// Source-level metadata for a VHDL access type declaration.
///
/// Vector-backed recursion follows VhdlArrayInfo::element_types: a retained
/// declaration has exactly one designated subtype, while malformed source may
/// leave the vector empty without inventing a usable pointee type.
struct VhdlAccessInfo {
    std::vector<Type> designated_types;
    SourceSpan designated_span;
    // Access values use a stable integer handle. Zero is null; positive values
    // are monotonically assigned object identities and never expose host
    // addresses. The frontend limit defaults to the full non-null 32-bit handle
    // domain; elaboration additionally applies the runtime owning-storage budget.
    std::uint32_t handle_width { 32 };
    std::uint32_t maximum_objects { std::numeric_limits<std::uint32_t>::max() };
    bool nullable { true };
    bool owns_designated_object { true };
    // Before VHDL-2019, DEALLOCATE releases the designated storage. In the
    // 2019 profile the legacy operation only nulls its inout access value and
    // storage becomes reclaimable after the final designating value is lost.
    bool deallocate_releases_storage { true };
    bool reclaim_when_unreachable { };
    // True when the profile has no automatic reachability reclamation.
    bool simulation_lifetime { true };
};

/// Source-level metadata for a VHDL file type declaration. The element
/// subtype remains vector-backed for the same value-copyable recursion used
/// by access and array types; a well-formed declaration has exactly one
/// entry.
struct VhdlFileInfo {
    std::vector<Type> element_types;
    SourceSpan element_span;
};

/// One source-ordered unit from a VHDL physical type declaration. The primary
/// unit has no scale expression. A secondary unit retains its complete
/// physical literal expression until semantic analysis resolves unit ratios.
struct VhdlPhysicalUnit {
    std::string name;
    std::optional<Expression> scale;
    // Primary-unit multiplier after semantic analysis. The primary unit is 1;
    // each secondary unit is expressed exactly in primary-unit ticks.
    std::optional<std::int64_t> scale_factor;
    SourceSpan span;
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

/// Source-level metadata for a VHDL physical type declaration.
struct VhdlPhysicalInfo {
    std::optional<DiscreteRangeExpression> range;
    std::vector<VhdlPhysicalUnit> units;
    std::optional<IntegerRange> resolved_range;
};

enum class SystemVerilogContainerKind {
    DynamicArray,
    Queue,
    AssociativeArray,
    StaticArray,
};

/// Source-level metadata for one bounded SystemVerilog unpacked container.
///
/// The surrounding Type continues to describe one packed integral element.
/// Keeping the container kind and optional queue maximum separate prevents an
/// unpacked object from being mistaken for a wider packed vector.
struct SystemVerilogContainerInfo {
    SystemVerilogContainerKind kind { SystemVerilogContainerKind::DynamicArray };
    // Present for `[$:N]`. The expression remains specialization-aware until
    // elaboration converts the maximum index to a maximum element count.
    std::optional<Expression> queue_maximum;
    // Present for `element_type object[index_type]`. A shared indirection keeps
    // the recursive Type representation value-copyable while retaining the
    // index width, state domain, signedness, and named-type provenance.
    std::shared_ptr<Type> associative_index_type;
    // Present for a static unpacked `[left:right]` dimension. Expressions remain
    // specialization-aware until elaboration produces a bounded dense layout.
    std::optional<PackedRange> static_range;
    // Declaration-ordered static unpacked dimensions. Vector-backed storage
    // preserves value-copy isolation without embedding expression trees in
    // every Type; nonstatic containers keep this empty.
    std::vector<PackedRangeExpression> static_range_expressions;
    // Exactly one retained element type. This permits scalar/string elements
    // and recursively nested unpacked containers without making Type directly
    // self-recursive. Older flat static-array views still retain every range
    // above while this entry describes the scalar leaf.
    std::vector<Type> element_types;
    SourceSpan span;
};

struct SystemVerilogClassTypeActual {
    std::optional<std::string> name;
    Expression value;
    std::shared_ptr<Type> type_actual;
    SourceSpan span;
};

enum class PackedAggregateKind {
    None,
    Struct,
    Union,
    UnpackedStruct,
    TaggedUnion,
    UnpackedUnion,
};

/// A VHDL predefined attribute whose result is itself a subtype.
///
/// Keeping this distinct from ordinary expression calls lets subtype
/// indications such as `matrix_t'index(2)` retain both their base type and
/// locally-static dimension until hierarchy type resolution.
enum class VhdlPredefinedSubtypeAttribute : std::uint8_t {
    None,
    Index,
    DesignatedSubtype,
    Element,
};

struct Type {
    ValueDomain domain { ValueDomain::Unknown };
    std::string spelling;
    // `type(expression)` used as a data type: the expression whose type this
    // is (IEEE 1800-2017 6.23).
    std::shared_ptr<const Expression> systemverilog_type_of;
    SystemVerilogScalarKind systemverilog_scalar { SystemVerilogScalarKind::None };
    std::string systemverilog_net_type;
    // The built-in net type `systemverilog_net_type` names (IEEE 1800-2023 6.7); `none` when it is empty or names a user-defined nettype (6.6.7).
    support::SystemVerilogNetKind systemverilog_net_type_kind { support::SystemVerilogNetKind::none };
    // An `interconnect` net, kept as a wire for simulation; the marker only
    // lets the VPI model publish a generic interconnect net or array
    // (IEEE 1800-2023 6.6.8, 37.24).
    bool systemverilog_interconnect { };
    // The SystemVerilog built-in data type (IEEE 1800-2023 6.11-6.17) and
    // net type (6.7) whose keyword `spelling` holds, set where the parser
    // reads the keyword; `none` for every other spelling and for VHDL.
    support::SystemVerilogBuiltinType systemverilog_builtin {
        support::SystemVerilogBuiltinType::none };
    support::SystemVerilogNetKind systemverilog_net_kind {
        support::SystemVerilogNetKind::none };
    // The std package class (IEEE 1800-2023 9.7, 15.3, 15.4, 8.30) this
    // type names, set where the parser resolves the name to the std
    // declaration; `none` for every other type.
    support::SystemVerilogStandardClass systemverilog_standard_class {
        support::SystemVerilogStandardClass::none };
    // Canonical selected function name from a SystemVerilog user-defined
    // nettype. Empty selects the ordinary net resolution for the base type.
    std::string systemverilog_resolution_function;
    std::optional<PackedRange> packed_range;
    bool is_signed { };
    // Retained until elaboration even when packed_range is already known, so a
    // parameterized unit can be specialized independently at every instance.
    support::RareOptional<PackedRangeExpression> packed_range_expression;
    // Source-ordered SystemVerilog packed dimensions. A single dimension keeps
    // using packed_range_expression for compatibility; two or more dimensions
    // are retained here while packed_range mirrors their flattened width once
    // every bound is concrete.
    std::vector<PackedRangeExpression> systemverilog_packed_dimensions;
    // Packed dimensions declared over a named type whose shape the parser
    // does not hold (`pkg::word_t [1:0]` with the package compiled apart,
    // IEEE 1800-2023 7.4.1), outermost first. The HIR builder applies them
    // to the shape the name selects.
    std::vector<PackedRangeExpression> systemverilog_named_type_dimensions;
    // The packed typedef the parser expanded packed dimensions over
    // (`nib_t [1:0]`, 7.4.1): the dimensions are already composed into this
    // type, and the name is kept for the VPI typespec chain (37.25); its
    // identifiers (`t`, `p::t`).
    support::ScopedName systemverilog_packed_over;
    // The unpacked dimensions of an interface port array (`a_if p [N]`),
    // whose elements bind to the connected interface array's elements.
    std::vector<PackedRangeExpression> systemverilog_interface_array_dimensions;
    // The identifier before the last `::` of a scoped type name (`A::q_t`,
    // `A#(4)::q_t`, IEEE 1800-2023 8.23, 8.25.1) as the parser read it: the
    // class or package the type is selected from. Empty for a type that is
    // not scoped.
    std::string systemverilog_type_scope;
    // Non-empty for a SystemVerilog user-defined type reference. Package
    // qualification is retained verbatim (for example `values::word_t`) until
    // elaboration resolves the alias in the owning specialization.
    std::string named_type;
    // The identifiers of named_type when it has more than one: written with
    // `::` (`p::t`, `C::D::t`; IEEE 1800-2023 8.23, 26.3) or an identity the
    // frontend composed (`lib::pkg::C::t`), in order. Empty for a type named
    // by one identifier. Readers take the parts from here, never by
    // splitting named_type; set both through set_named_type (gate BE R5).
    support::RareVector<std::string> named_type_path;
    SourceSpan named_type_span;
    // The type name of an enumeration's base (`enum T {...}`); the
    // enumeration itself stays anonymous (IEEE 1800-2017 6.19).
    // The identifiers of the enumeration's named base type (`t`, `p::t`;
    // IEEE 1800-2023 6.19), resolved where the type is used.
    support::ScopedName systemverilog_enum_base_type;
    // Non-empty for a nominal VHDL type declaration. The identity follows
    // copied/imported type views and is intentionally distinct from spelling,
    // so two equally sized enumeration types never become assignment
    // compatible by accident.
    std::string nominal_type;
    // The nominal type (and `vhdl_type_declaration`, when it is the same type)
    // is a predefined type the tool itself supplies, such as STD.STANDARD
    // TIME or a STD.ENV record, so `nominal_type` holds its plain lower-case
    // name rather than a declaration identity.
    bool builtin_nominal { };
    // Identity of the VHDL type or subtype declaration selected by this view.
    // Unlike nominal_type, this changes when a non-nominal subtype declaration
    // is selected and is used for source/cache provenance rather than type
    // compatibility.
    std::string vhdl_type_declaration;
    // The type mark of a VHDL subtype indication as written (IEEE 1076-2019
    // 6.3: a simple or expanded name; the prefix of 'BASE or 'SUBTYPE), each
    // identifier canonical, with its span; empty for an unspecified interface
    // type. Name analysis resolves it by visibility (12.3, 12.4).
    std::string vhdl_written_type_mark;
    SourceSpan vhdl_written_type_mark_span;
    // `vhdl_type_declaration` names a predefined type the tool supplies and
    // holds its plain name.
    bool builtin_declaration { };
    // Canonical selected function name from a VHDL subtype resolution
    // indication. Empty denotes an unresolved subtype.
    std::string vhdl_resolution_function;
    // Declaration-order spelling of a VHDL enumeration's literals. Identifier
    // literals are canonicalized case-insensitively; character literals retain
    // their quoted spelling. The ordinal is the vector index.
    std::vector<std::string> enumeration_literals;
    // SystemVerilog enums retain each explicit or inferred source value in
    // declaration order. This also gives anonymous enum objects a complete
    // contextual default without synthesizing a nominal typedef.
    std::vector<Expression> systemverilog_enumeration_values;
    // Concrete or specialization-dependent constraint over the declaration
    // ordinals above. A base enumeration covers its complete ascending range;
    // derived subtypes retain their own direction and inclusive bounds.
    std::optional<EnumerationRange> enumeration_range;
    support::RareOptional<DiscreteRangeExpression> enumeration_range_expression;
    // A derived enumeration constraint retains its resolved base independently
    // so specialization can prove containment after folding bound constants.
    std::optional<EnumerationRange> enumeration_base_range;
    support::RareOptional<DiscreteRangeExpression> enumeration_base_range_expression;
    // Non-empty for a bounded packed struct or union. A member may retain one
    // nested aggregate or enum type in PackedMember::nested_types.
    std::vector<PackedMember> packed_members;
    PackedAggregateKind packed_aggregate { PackedAggregateKind::None };
    // Concrete or specialization-dependent VHDL scalar constraint. This never
    // determines representation width by itself: integer subtypes retain the
    // storage width of their base type even when their constraint is narrow.
    std::optional<IntegerRange> integer_range;
    // Zero for non-VHDL integer-like values. VHDL INTEGER-family types use an
    // explicit 32- or 64-bit representation selected by their source profile.
    // Keeping this independent from the constraint prevents a narrow subtype
    // of VHDL-2019 INTEGER from accidentally reverting to 32-bit storage.
    std::uint8_t vhdl_integer_storage_width { };
    support::RareOptional<IntegerRangeExpression> integer_range_expression;
    // When a derived VHDL subtype adds an integer range, retain the resolved
    // base subtype's range independently so specialization can prove that the
    // derived constraint remains inside it.
    std::optional<IntegerRange> integer_base_range;
    support::RareOptional<IntegerRangeExpression> integer_base_range_expression;
    // A range parsed on an unresolved named VHDL type. Type resolution moves
    // this to integer_range_expression or enumeration_range_expression.
    support::RareOptional<DiscreteRangeExpression> discrete_range_expression;
    // Present only for a source-level VHDL array declaration or resolved view.
    support::RareOptional<VhdlArrayInfo> vhdl_array;
    // Present only for a source-level VHDL access declaration or a resolved
    // view of one. Allocation and ownership semantics are added during
    // elaboration; the frontend never loses the designated subtype.
    support::RareOptional<VhdlAccessInfo> vhdl_access;
    // Present only for a source-level VHDL file type declaration or a resolved
    // view of one. Runtime lifetime and services are semantic concerns; the
    // frontend retains the exact element subtype.
    support::RareOptional<VhdlFileInfo> vhdl_file;
    // Present only for a source-level VHDL physical type declaration or a
    // resolved view of one. Source units and exact scale expressions remain
    // declaration ordered.
    support::RareOptional<VhdlPhysicalInfo> vhdl_physical;
    // VHDL-2019 subtype-valued predefined attribute applied to named_type.
    // INDEX optionally carries one locally-static dimension expression;
    // DESIGNATED_SUBTYPE never does.
    VhdlPredefinedSubtypeAttribute vhdl_predefined_subtype_attribute {
        VhdlPredefinedSubtypeAttribute::None
    };
    support::RareOptional<Expression>
        vhdl_predefined_subtype_attribute_dimension;
    // Present on a VHDL protected declaration or body. A shared indirection is
    // required because protected method profiles contain Type values.
    std::shared_ptr<VhdlProtectedInfo> vhdl_protected;
    // Present on a VHDL-2019 unspecified generic or interface type. Nested
    // array/access/file categories use vector-backed Type components.
    std::shared_ptr<VhdlUnspecifiedTypeInfo> vhdl_unspecified;
    // Source-ordered constraints on a named VHDL array subtype indication.
    // One-dimensional executable views also mirror their sole entry through
    // packed_range_expression for compatibility with the existing packed path.
    std::vector<DiscreteRangeExpression> vhdl_array_constraints;
    // Element constraints of a named composite subtype indication.
    std::vector<VhdlElementConstraint> vhdl_element_constraints;
    // The object whose subtype a VHDL-2008 `obj'subtype` indication denotes.
    std::string vhdl_object_subtype;
    // Present only for a SystemVerilog dynamic array, queue, or associative
    // array. All scalar fields above describe one element, not the container.
    support::RareOptional<SystemVerilogContainerInfo> systemverilog_container;
    // Resolved SystemVerilog class handles are nullable and never host pointers.
    std::string systemverilog_class_name;
    std::string systemverilog_class_declaration;
    // systemverilog_class_declaration's identifiers (library, unit or
    // package, enclosing classes, class); set both through
    // set_class_declaration (gate BE R5).
    support::RareVector<std::string> systemverilog_class_declaration_path;
    // A class written through a typedef (`c_t h;`, `D #(c_t)`, `c_t::f()`,
    // `p::c_t::f()`; IEEE 1800-2023 6.18): the name is that typedef's
    // (sv::TypeReference::through_typedef), whose declaration alone holds
    // the class's actuals; the type carries none.
    bool systemverilog_through_typedef { };
    // A type selected from a class written with an empty actual list
    // (`C#()::t`, IEEE 1800-2023 8.25.1:
    // sv::TypeReference::default_specialization).
    bool systemverilog_default_specialization { };
    // A virtual-interface variable is a nullable handle to one interface
    // instance, optionally restricted to a named modport view.
    bool systemverilog_virtual_interface { };
    std::string systemverilog_interface_type;
    std::string systemverilog_interface_modport;
    std::vector<SystemVerilogClassTypeActual>
        systemverilog_class_parameter_actuals;
    // For a specialization selection in a scope chain (`O#(1)::I#(2)`), the
    // selection of the chain's earlier specialization (IEEE 1800-2023 8.25.1).
    std::shared_ptr<const Type> systemverilog_class_enclosing_selection;
    // One-based parser-token ordinal of this type-name use; zero is unknown.
    std::uint64_t systemverilog_source_order { };
    // No data type was written (IEEE 1800-2023 6.8, 13.3, 23.2.2): the
    // spelling "implicit" is then only a placeholder, since `implicit` is
    // not a keyword and can name a user type.
    bool implicit_type { };
    // `signed` or `unsigned` was written without a type or range (6.20.2;
    // sv::TypeReference::signing_written).
    bool signing_written { };

    Type() = default;
    Type(ValueDomain domain_value, std::string spelling_value,
        std::optional<PackedRange> range_value, bool signed_value,
        std::optional<PackedRangeExpression> range_expression = { })
        : domain(domain_value)
        , spelling(std::move(spelling_value))
        , packed_range(std::move(range_value))
        , is_signed(signed_value)
        , packed_range_expression(std::move(range_expression))
    {
    }

    [[nodiscard]] std::optional<std::uint64_t> width() const noexcept;
};

// The name of a named type as its identifiers (gate BE R5): named_type_path,
// else the one identifier named_type is. Empty for a type with no name.
[[nodiscard]] inline support::ScopedName named_type_name(const Type& type)
{
    if (!type.named_type_path.empty()) {
        return { { type.named_type_path.begin(), type.named_type_path.end() } };
    }
    if (type.named_type.empty()) {
        return { };
    }
    return support::scoped_name(type.named_type);
}

// Name a type: named_type spells `name`, named_type_path holds its
// identifiers when it has more than one (gate BE R5).
inline void set_named_type(Type& type, const support::ScopedName& name)
{
    type.named_type = support::spelled(name);
    if (name.scoped()) {
        type.named_type_path = support::RareVector<std::string> {
            std::vector<std::string> { name.components } };
    } else {
        type.named_type_path.clear();
    }
}

// The callable's own identifier: the last of a class-qualified name
// (`f` of `C::f`), else its name.
template <typename Callable>
[[nodiscard]] const std::string& callable_own_name(const Callable& callable)
{
    return callable.name_path.empty() ? callable.name
                                      : callable.name_path.last();
}

// The identity of the class a handle type names, as identifiers; empty for
// a type that names no class (gate BE R5).
[[nodiscard]] inline support::ScopedName class_declaration_path(
    const Type& type)
{
    return { { type.systemverilog_class_declaration_path.begin(),
        type.systemverilog_class_declaration_path.end() } };
}

// Record the class a handle type names (its identity as identifiers).
inline void set_class_declaration(
    Type& type, const support::ScopedName& identity)
{
    type.systemverilog_class_declaration = support::spelled(identity);
    if (identity.empty()) {
        type.systemverilog_class_declaration_path.clear();
    } else {
        type.systemverilog_class_declaration_path
            = support::RareVector<std::string> {
                  std::vector<std::string> { identity.components } };
    }
}

// Whether a named type was written with `::` or names one through an
// identity (more than one identifier).
[[nodiscard]] inline bool named_type_scoped(const Type& type) noexcept
{
    return !type.named_type_path.empty();
}

// Makes `type` the SystemVerilog built-in data type `kind` (IEEE 1800-2023
// 6.11-6.17): the keyword spelling and the kind together.
inline void set_systemverilog_builtin_type(
    Type& type, const support::SystemVerilogBuiltinType kind)
{
    type.spelling = std::string { support::systemverilog_builtin_type_name(kind) };
    type.systemverilog_builtin = kind;
    type.systemverilog_net_kind = support::SystemVerilogNetKind::none;
}

// The parser's keyword recognition (IEEE 1800-2023 5.6.2): `keyword` is the
// source token that names the data or net type.
inline void set_systemverilog_type_keyword(
    Type& type, const std::string_view keyword)
{
    type.spelling = std::string { keyword };
    type.systemverilog_builtin
        = support::systemverilog_builtin_type_keyword(keyword);
    type.systemverilog_net_kind = support::systemverilog_net_kind_keyword(keyword);
}

// Gives `type` a spelling that names no built-in type (a type name, a
// placeholder).
inline void set_systemverilog_type_name(Type& type, std::string spelling)
{
    type.spelling = std::move(spelling);
    type.systemverilog_builtin = support::SystemVerilogBuiltinType::none;
    type.systemverilog_net_kind = support::SystemVerilogNetKind::none;
}

// Names the built-in net type `kind` as the net type of `type` (IEEE 1800-2023 6.7).
inline void set_systemverilog_net_type(
    Type& type, const support::SystemVerilogNetKind kind)
{
    type.systemverilog_net_type
        = std::string { support::systemverilog_net_kind_name(kind) };
    type.systemverilog_net_type_kind = kind;
}

// Names the user-defined nettype `name` as the net type of `type`
// (IEEE 1800-2023 6.6.7); it has no built-in kind.
inline void set_systemverilog_user_net_type(Type& type, std::string name)
{
    type.systemverilog_net_type = std::move(name);
    type.systemverilog_net_type_kind = support::SystemVerilogNetKind::none;
}

// Gives `type` no net type.
inline void clear_systemverilog_net_type(Type& type)
{
    type.systemverilog_net_type.clear();
    type.systemverilog_net_type_kind = support::SystemVerilogNetKind::none;
}

// A SystemVerilog built-in data type `kind` of the given shape.
[[nodiscard]] inline Type systemverilog_builtin_type(const ValueDomain domain,
    const support::SystemVerilogBuiltinType kind,
    std::optional<PackedRange> range, const bool is_signed)
{
    Type type { domain, { }, std::move(range), is_signed };
    set_systemverilog_builtin_type(type, kind);
    return type;
}

// A SystemVerilog net of the built-in net type `kind` (IEEE 1800-2023 6.7)
// with an implicit logic data type.
[[nodiscard]] inline Type systemverilog_net_type(
    const support::SystemVerilogNetKind kind)
{
    Type type { ValueDomain::Logic4,
        std::string { support::systemverilog_net_kind_name(kind) },
        std::nullopt, false };
    type.systemverilog_net_kind = kind;
    return type;
}

/// Canonical representation defaults for a built-in SystemVerilog integral
/// type. Flexible-width types accept a following packed range; fixed-width
/// types always retain the width listed here.
struct SystemVerilogIntegralTypeDescriptor {
    ValueDomain domain { ValueDomain::Unknown };
    std::uint8_t default_width { };
    bool fixed_width { };
    bool default_signed { };
    SystemVerilogScalarKind scalar_kind { SystemVerilogScalarKind::None };
};

[[nodiscard]] std::optional<SystemVerilogIntegralTypeDescriptor>
systemverilog_integral_type_descriptor(
    support::SystemVerilogBuiltinType kind) noexcept;
// The parser's keyword token (IEEE 1800-2023 5.6.2) read as its kind.
[[nodiscard]] std::optional<SystemVerilogIntegralTypeDescriptor>
systemverilog_integral_type_descriptor(std::string_view spelling) noexcept;

/// Apply one built-in integral type to an otherwise unqualified Type. Returns
/// false without modifying type when kind is not a built-in integral type.
[[nodiscard]] bool apply_systemverilog_integral_type(
    Type& type, support::SystemVerilogBuiltinType kind);
// The same for the parser's keyword token.
[[nodiscard]] bool apply_systemverilog_integral_type(
    Type& type, std::string_view spelling);

/// True only for a resolved, non-nominal SystemVerilog integral bit-vector.
/// Enums, packed aggregates, containers, handles, and unresolved aliases are
/// deliberately excluded.
[[nodiscard]] bool is_systemverilog_simple_integral_type(
    const Type& type) noexcept;

/// Compare the representation-relevant shape of two simple integral types.
/// Source spelling and packed-range direction do not affect equivalence.
[[nodiscard]] bool systemverilog_integral_types_equivalent(
    const Type& left, const Type& right) noexcept;

/// Compare resolved SystemVerilog type shapes using the language's nominal
/// boundaries for typedef aggregates and enums and structural rules for
/// anonymous packed/unpacked aggregates and containers. Source spelling,
/// locations, and initializers do not participate.
[[nodiscard]] bool systemverilog_types_equivalent(
    const Type& left, const Type& right) noexcept;

/// Return whether a virtual-interface source can be assigned to a virtual-
/// interface target before hierarchy specialization is considered. Interface
/// identity and parameter syntax must match. A source without a selected
/// modport may narrow to any target view; a selected source may only retain
/// that same selected view.
[[nodiscard]] bool systemverilog_virtual_interface_assignment_compatible(
    const Type& target, const Type& source) noexcept;

[[nodiscard]] constexpr std::uint8_t vhdl_predefined_integer_storage_width(
    const VhdlStandard standard) noexcept
{
    return standard >= VhdlStandard::Vhdl2019 ? 64U : 32U;
}

[[nodiscard]] IntegerRange vhdl_predefined_integer_range(
    VhdlStandard standard,
    std::string_view subtype);

[[nodiscard]] Type vhdl_predefined_integer_type(
    VhdlStandard standard,
    std::string_view subtype);

/// Compare two VHDL subtype indications for declaration/body conformance.
/// Source locations and resolved cache provenance do not participate; the
/// selected type mark, scalar domain, direction, and retained constraints do.
[[nodiscard]] bool vhdl_subtype_indications_conform(const Type& left,
    const Type& right);

/// Compare the base types used by VHDL subprogram result profiles. Scalar
/// constraints, array bounds, resolution indications, and spelling aliases do
/// not participate once a nominal base identity is available.
[[nodiscard]] bool vhdl_base_type_profiles_match(const Type& left,
    const Type& right);

/// Compare VHDL formal parameter type profiles. VHDL-2019 specifies that an
/// unspecified subtype indication matches any corresponding parameter base
/// type for homograph, overload, and conforming-profile decisions.
[[nodiscard]] bool vhdl_parameter_type_profiles_match(const Type& left,
    const Type& right);

[[nodiscard]] bool vhdl_unspecified_type_accepts(const Type& formal,
    const Type& actual);

[[nodiscard]] std::string vhdl_inferred_type_identity(const Type& type);

struct EnumLiteralDeclaration {
    std::string name;
    Expression value;
    SourceSpan span;
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

enum class TypeDeclarationKind {
    Alias,
    VhdlEnumeration,
    VhdlArray,
    VhdlAccess,
    VhdlFile,
    VhdlProtected,
    VhdlProtectedBody,
    VhdlPhysical,
    VhdlRecord,
    VhdlSubtype,
    SystemVerilogTypedef,
    VhdlIncomplete,
    SystemVerilogNettype,
    // Appended so retained durable declaration-kind values remain stable.
    VhdlModeView,
};

enum class VhdlModeViewElementKind : std::uint8_t {
    direction,
    record_view,
    array_view,
};

struct VhdlModeViewElement {
    std::string name;
    VhdlModeViewElementKind kind { VhdlModeViewElementKind::direction };
    PortDirection direction { PortDirection::Unknown };
    std::string referenced_view;
    SourceSpan span;
};

enum class VhdlModeViewIndicationKind : std::uint8_t {
    record,
    array,
};

/// A VHDL-2019 mode-view indication retained on an interface object.
///
/// `elements` is populated during elaboration in declaration order. Paths are
/// relative to the interface object; `(<>)` denotes the element selected by an
/// array-view indication without inventing a source index before subtype
/// specialization.
struct VhdlModeViewPortElement {
    std::string path;
    PortDirection direction { PortDirection::Unknown };
    SourceSpan span;
};

struct VhdlModeViewIndication {
    VhdlModeViewIndicationKind kind { VhdlModeViewIndicationKind::record };
    std::string view;
    bool explicit_subtype { };
    std::vector<VhdlModeViewPortElement> elements;
    SourceSpan span;
    // `view V'CONVERSE`: the view with each mode reversed (6.5.2, 16.2.6).
    bool converse { };
};

/// The hidden typedef that gives an anonymous SystemVerilog enumeration a
/// type definition, keyed by its first literal (unique in its scope).
[[nodiscard]] inline std::string anonymous_enumeration_type_name(
    const std::string_view first_literal)
{
    return "$enum:" + std::string { first_literal };
}

struct TypeAliasDeclaration {
    std::string name;
    Type type;
    SourceSpan span;
    // Non-empty for SystemVerilog enums and VHDL enumerations. Values retain
    // declaration order and source spans. SystemVerilog matching immutable
    // local parameters carry explicit values through specialization; VHDL
    // literals remain contextual and use declaration-order ordinals.
    std::vector<EnumLiteralDeclaration> enum_literals;
    TypeDeclarationKind declaration_kind { TypeDeclarationKind::Alias };
    std::string systemverilog_resolution_function;
    // Present only for VhdlModeView. The declaration's `type` is the
    // unresolved record subtype named after `of`; grouped element names are
    // expanded into one explicit directional/reference node per subelement.
    std::vector<VhdlModeViewElement> vhdl_mode_view_elements;
    // Present only for a VHDL-2019 alias of M'CONVERSE. The declaration is a
    // mode view, not an object alias; composition resolves and reverses the
    // referenced view without duplicating its source element list.
    std::string vhdl_mode_view_converse_of;
    // Resolved parity of a possibly chained CONVERSE alias. Ordinary view
    // declarations are false; each converse alias toggles its source parity.
    bool vhdl_mode_view_converse_parity { };
    // A VHDL integer or floating type definition (`type T is range ...`).
    // It is kept as a subtype of INTEGER or REAL for execution but declares
    // a distinct type (IEEE 1076-2008 5.2.3).
    bool vhdl_scalar_type { };
    // The implicit range record type the parser declares for `R'RECORD`
    // (IEEE 1076-2019 5.3.3.2).
    bool vhdl_range_record { };
    // A VHDL full type declaration completing an incomplete one (5.4.2):
    // the incomplete declaration's span (the type is declared from there).
    std::optional<SourceSpan> vhdl_incomplete_span { };
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
    // SystemVerilog nettype: the identifiers of the resolution function
    // (`f`, `p::f`; a package's own `f` is `p::f`), which
    // systemverilog_resolution_function spells (gate BE R5).
    support::ScopedName systemverilog_resolution_function_path { };
};

// The signature of a subprogram alias, `[t1, t2 return r]` (IEEE
// 1076-2008 4.5.3): the type marks of the parameters and of the result.
struct VhdlAliasSignature {
    std::vector<Type> parameters;
    std::optional<Type> result;
};

struct VhdlAttributeDeclaration {
    std::string name;
    Type type;
    bool specification { };
    // The entity designators of a specification; empty for `all` and
    // `others`, which name_list records (IEEE 1076-2019 7.2).
    std::vector<std::string> entity_names;
    std::string entity_class;
    Expression value;
    SourceSpan span;
    support::VhdlEntityClass entity_class_kind { support::VhdlEntityClass::none };
    support::VhdlEntityNameList name_list {
        support::VhdlEntityNameList::designators };
    // The signature of each entity designator (IEEE 1076-2019 7.2), parallel
    // to entity_names; none for a designator written without one.
    std::vector<std::optional<VhdlAliasSignature>> entity_signatures { };
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

struct VhdlGroupDeclaration {
    std::string name;
    bool template_declaration { };
    std::string template_name;
    std::vector<std::string> entries;
    SourceSpan span;
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

struct SignalDeclaration {
    std::string name;
    Type type;
    PortDirection direction { PortDirection::Unknown };
    bool is_port { };
    SourceSpan span;
    // A SystemVerilog net-declaration propagation delay. Elaboration applies
    // it to every continuous driver targeting this net after specialization.
    std::optional<Delay> net_delay;
    // Verilog net-declaration drive strength and trireg charge strength.
    std::optional<VerilogDriveStrength> drive_strength;
    std::optional<VerilogChargeStrength> charge_strength;
    std::optional<Delay> charge_decay;
    // Non-empty only for a SystemVerilog interface port. The optional modport
    // names the view selected after `interface_type.`; these declarations are
    // hierarchy bundles rather than independently allocated packed signals.
    std::string interface_type;
    std::string modport;
    // VHDL input-port defaults and declarative signal initializers. Other
    // languages may also retain declaration defaults for executable HIR.
    std::optional<Expression> default_value;
    // Present only for a VHDL-2019 view-based interface declaration. The
    // scalar direction remains Unknown because each leaf owns its direction.
    std::optional<VhdlModeViewIndication> vhdl_mode_view;
    // A VHDL port of mode linkage, which connects like inout but is never
    // read or updated (IEEE 1076-2008 6.5.2).
    bool vhdl_linkage { };
    // A VHDL-2019 variable port, a reference to a shared variable (IEEE
    // 1076-2019 6.5.6.3).
    bool vhdl_variable_port { };

    SignalDeclaration() = default;
    SignalDeclaration(
        std::string signal_name, Type signal_type, PortDirection signal_direction,
        bool signal_is_port, SourceSpan signal_span,
        std::optional<Delay> signal_net_delay = std::nullopt,
        std::string signal_interface_type = { }, std::string signal_modport = { },
        std::optional<Expression> signal_default_value = std::nullopt,
        std::optional<VhdlModeViewIndication> signal_vhdl_mode_view = std::nullopt)
        : name(std::move(signal_name))
        , type(std::move(signal_type))
        , direction(signal_direction)
        , is_port(signal_is_port)
        , span(std::move(signal_span))
        , net_delay(std::move(signal_net_delay))
        , interface_type(std::move(signal_interface_type))
        , modport(std::move(signal_modport))
        , default_value(std::move(signal_default_value))
        , vhdl_mode_view(std::move(signal_vhdl_mode_view))
    {
    }
    // A VHDL guarded signal's kind (IEEE 1076-2008 6.4.2.3): 1 for bus, 2
    // for register, 0 for an ordinary signal.
    std::uint8_t vhdl_guarded_kind { };
    // A net or variable the frontend generated for an assertion construct
    // (IEEE 1800-2023 16): no declaration of the source, so no VPI object.
    bool synthesized { };
    // SystemVerilog: the one-based parser-token ordinal from which on the name
    // is declared (IEEE 1800-2023 6.21, 23.9); zero is unknown.
    std::uint64_t systemverilog_declared_order { };
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

struct VariableDeclaration {
    std::string name;
    Type type;
    std::optional<Expression> initializer;
    SourceSpan span;
    // True only for a VHDL `shared variable` object. Ordinary process and
    // callable variables, and SystemVerilog module variables, leave this false.
    bool vhdl_shared { };
    // VHDL file objects reuse `type` for the named file subtype and
    // `initializer` for the optional external logical-name expression.
    bool vhdl_file { };
    std::optional<Expression> vhdl_file_open_kind;
    // True only for a SystemVerilog const variable declaration. Class const
    // properties retain the same qualifier on SystemVerilogClassProperty.
    bool systemverilog_const { };
    // True for a SystemVerilog local declared `static`, which keeps its value
    // across calls of an automatic callable (IEEE 1800-2017 6.21).
    bool systemverilog_static { };
    // An explicit automatic lifetime must survive projection to HIR even
    // when the enclosing block or callable has static lifetime.
    bool systemverilog_automatic { };
    // True for an unpacked array value parameter or local parameter (IEEE
    // 1800-2017 6.20.2); it is kept as a constant container object
    // initialized by its value. Only a non-local one may be overridden.
    bool systemverilog_parameter { };
    bool systemverilog_local_parameter { };
    // The parameter's named type is an unpacked type of another unit's
    // package, so it is a constant container like an inline one.
    bool systemverilog_named_container { };
    // True for a VHDL protected-type state object that is not publicly
    // selectable. Legacy body variables are implicitly private; VHDL-2019
    // declaration members can carry the explicit `private` qualifier.
    bool vhdl_private { };

    VariableDeclaration() = default;
    VariableDeclaration(
        std::string variable_name, Type variable_type,
        std::optional<Expression> variable_initializer, SourceSpan variable_span,
        bool variable_vhdl_shared = false, bool variable_vhdl_file = false,
        std::optional<Expression> variable_file_open_kind = std::nullopt,
        bool variable_vhdl_private = false)
        : name(std::move(variable_name))
        , type(std::move(variable_type))
        , initializer(std::move(variable_initializer))
        , span(std::move(variable_span))
        , vhdl_shared(variable_vhdl_shared)
        , vhdl_file(variable_vhdl_file)
        , vhdl_file_open_kind(std::move(variable_file_open_kind))
        , vhdl_private(variable_vhdl_private)
    {
    }
    // A variable the frontend generated for an assertion construct (IEEE
    // 1800-2023 16): no declaration of the source, so no VPI object.
    bool synthesized { };
    // SystemVerilog: the one-based parser-token ordinal from which on the name
    // is declared (IEEE 1800-2023 6.21, 23.9); zero is unknown.
    std::uint64_t systemverilog_declared_order { };
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

struct FunctionArgument {
    std::string name;
    Type type;
    PortDirection direction { PortDirection::Input };
    SourceSpan span;
    bool reference { };
    // A const reference aliases its actual for reads without copy-out. A
    // static reference additionally requires an actual whose storage outlives
    // the current automatic activation (SystemVerilog-2023).
    bool const_reference { };
    bool static_reference { };
    std::optional<Expression> default_value;
    bool vhdl_file { };
    // A VHDL function formal of class signal (IEEE 1076-1993 2.1.1.2).
    bool vhdl_signal { };

    FunctionArgument() = default;
    FunctionArgument(std::string argument_name, Type argument_type,
        PortDirection argument_direction, SourceSpan argument_span,
        bool argument_reference = false,
        std::optional<Expression> argument_default = std::nullopt,
        bool argument_vhdl_file = false,
        bool argument_const_reference = false,
        bool argument_static_reference = false)
        : name(std::move(argument_name))
        , type(std::move(argument_type))
        , direction(argument_direction)
        , span(std::move(argument_span))
        , reference(argument_reference)
        , const_reference(argument_const_reference)
        , static_reference(argument_static_reference)
        , default_value(std::move(argument_default))
        , vhdl_file(argument_vhdl_file)
    {
    }
    // SystemVerilog: the one-based parser-token ordinal from which on the name
    // is declared (IEEE 1800-2023 6.21, 23.9); zero is unknown.
    std::uint64_t systemverilog_declared_order { };
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

enum class InterfaceObjectClass {
    Constant,
    Variable,
    File,
    Signal,
};

struct ProcedureArgument {
    std::string name;
    Type type;
    PortDirection direction { PortDirection::Input };
    InterfaceObjectClass object_class { InterfaceObjectClass::Constant };
    SourceSpan span;
    std::optional<Expression> default_value;
    // A signal formal of mode view (IEEE 1076-2019 6.5.2).
    std::optional<VhdlModeViewIndication> vhdl_mode_view;
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

// A lexical VHDL block-port alias created during generate expansion. The
// alias name is scope-qualified while `actual` names the enclosing signal.
struct SignalAliasDeclaration {
    std::string name;
    std::string actual;
    Type type;
    PortDirection direction { PortDirection::Unknown };
    SourceSpan span;
    // The whole target when it is an indexed or slice name (`s(1 to 4)`);
    // `actual` then names its prefix.
    std::optional<Expression> actual_expression;
    // Present for a nonobject alias of a subprogram (6.6.3).
    std::optional<VhdlAliasSignature> signature;
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

// An IEEE 1800 alias statement joins already-declared lvalues. Unlike a VHDL
// object alias, every terminal remains an independently named declaration and
// the connection is bidirectional.
struct SystemVerilogAliasDeclaration {
    std::vector<Expression> terminals;
    SourceSpan span;
};

struct SystemVerilogLetPort {
    std::string name;
    std::optional<Type> type;
    std::optional<Expression> default_value;
    SourceSpan span;
};

struct SystemVerilogLetDeclaration {
    std::string name;
    std::vector<SystemVerilogLetPort> ports;
    Expression expression;
    SourceSpan span;
};

struct InterfaceFunctionProfile {
    Type return_type;
    std::vector<FunctionArgument> arguments;
    bool pure { true };
    std::optional<std::string> default_name;
    bool default_box { };
    SourceSpan span;
};

struct InterfaceProcedureProfile {
    std::vector<ProcedureArgument> arguments;
    std::optional<std::string> default_name;
    bool default_box { };
    SourceSpan span;
};

struct ParameterOverride {
    // Empty for a positional parameter override or VHDL generic actual.
    std::optional<std::string> name;
    Expression value;
    SourceSpan span;
    // An unambiguously parsed data-type or subtype-indication actual. Identifier
    // type marks and syntactically ambiguous parenthesized VHDL constraints
    // remain in value until formal-aware elaboration disambiguates them.
    std::optional<Type> type_value;
    // VHDL box association (`<>`) requests the corresponding template
    // generic's default rather than supplying an expression or subtype.
    bool default_box { };

    ParameterOverride() = default;

    ParameterOverride(std::optional<std::string> parameter_name,
        Expression parameter_value, SourceSpan parameter_span,
        std::optional<Type> parameter_type_value = std::nullopt,
        const bool parameter_default_box = false)
        : name(std::move(parameter_name))
        , value(std::move(parameter_value))
        , span(std::move(parameter_span))
        , type_value(std::move(parameter_type_value))
        , default_box(parameter_default_box)
    {
    }
};

/// A declarative VHDL-2008 generic subprogram instantiation.
///
/// Function and procedure instances use separate DesignUnit collections so
/// their kind remains explicit even before template lookup succeeds. The
/// parser also derives one from a VHDL-2019 call's generic map (IEEE
/// 1076-2019 9.3.4), which is an implicit instance of the named template.
struct GenericSubprogramInstantiation {
    std::string name;
    std::string template_name;
    // The signature that selects one of overloaded templates (IEEE
    // 1076-2019 4.4).
    std::optional<VhdlAliasSignature> template_signature;
    std::vector<ParameterOverride> generic_map;
    bool generic_map_box { };
    SourceSpan span;
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

struct InterfacePackageProfile {
    // Canonical VHDL selected name of the generic package template.
    std::string template_name;
    // Explicit template-generic associations retained in declaration order.
    std::vector<ParameterOverride> generic_map;
    // `generic map (<>)` leaves the complete template map open for the
    // package-instance actual selected at the enclosing generic association.
    bool generic_map_box { };
    SourceSpan span;
};

struct PackageInstantiation {
    std::string name;
    std::string template_name;
    std::vector<ParameterOverride> generic_map;
    bool generic_map_box { };
    SourceSpan span;
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

enum class PortActualKind {
    Expression,
    Default,
    Open,
};

struct PortConnection {
    // Empty for a positional connection.
    std::optional<std::string> port;
    Expression value;
    // VHDL `open` is retained independently from an invalid or unsupported
    // expression. Omitted formals remain absent until elaboration normalizes
    // them against the selected component profile.
    PortActualKind kind { PortActualKind::Expression };
    SourceSpan span;
};

enum class VhdlInstantiationSelectionKind {
    Labels,
    All,
    Others,
};

enum class VhdlBindingAspectKind {
    Entity,
    Configuration,
    Open,
};

/// A bounded VHDL binding indication retained by either an architecture
/// configuration specification or a component configuration.
struct VhdlBindingIndication {
    VhdlBindingAspectKind kind { VhdlBindingAspectKind::Entity };
    // Canonical selected entity name, normally `library.entity`.
    std::string entity_name;
    // Original selected-name spelling retains extended-identifier delimiters.
    std::string entity_reference_spelling;
    bool entity_name_extended { };
    std::string architecture_name;
    std::string architecture_name_spelling;
    bool architecture_name_extended { };
    // Canonical selected configuration name, normally `library.configuration`.
    std::string configuration_name;
    std::string configuration_reference_spelling;
    bool configuration_name_extended { };
    std::vector<ParameterOverride> generic_map;
    std::vector<PortConnection> port_map;
    SourceSpan span;
};

/// The bounded block configuration admitted by the v1 configuration slice.
struct VhdlComponentConfiguration;

struct VhdlBlockConfiguration {
    std::string block_name;
    bool block_name_extended { };
    // An explicitly selected one-dimensional generate occurrence.
    std::optional<Expression> generate_index;
    std::vector<VhdlComponentConfiguration> component_configurations;
    std::vector<VhdlBlockConfiguration> block_configurations;
    SourceSpan span;
};

/// A component instantiation-list, its binding indication, and an optional
/// configuration of the selected architecture body.
struct VhdlComponentConfiguration {
    VhdlInstantiationSelectionKind selection {
        VhdlInstantiationSelectionKind::Labels
    };
    std::vector<std::string> labels;
    std::string component_name;
    VhdlBindingIndication binding;
    std::optional<VhdlBlockConfiguration> block_configuration;
    SourceSpan span;
};

/// Payload of a VHDL configuration declaration DesignUnit.
struct VhdlConfigurationDeclaration {
    VhdlBlockConfiguration block;
    SourceSpan span;
};

/// One port formal retained by a VHDL component declaration. A default is
/// resolved in the declaration's visibility and is materialized only when an
/// input formal is omitted or explicitly associated with `open`.
struct VhdlComponentPort {
    std::string name;
    Type type;
    PortDirection direction { PortDirection::Unknown };
    std::optional<Expression> default_value;
    SourceSpan span;
    std::optional<VhdlModeViewIndication> vhdl_mode_view;
    // A port of mode linkage; its direction is inout.
    bool vhdl_linkage { };
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

enum class ParameterKind {
    Value,
    Type,
    Function,
    Procedure,
    Package,
};

struct ParameterDeclaration {
    std::string name;
    Type type;
    // Invalid denotes a VHDL generic without a default. SystemVerilog value
    // parameters currently require a parsed default.
    Expression default_value;
    bool local { };
    SourceSpan span;
    // VHDL-2008 interface type generics are type formals rather than
    // constant/value formals. SystemVerilog type parameters use the same
    // language-neutral distinction.
    ParameterKind kind { ParameterKind::Value };
    // SystemVerilog type parameters retain a data-type default separately from
    // value expressions. Empty denotes a required type actual.
    support::RareOptional<Type> default_type;
    // VHDL-2008 interface function generics retain their complete supported
    // profile and optional named/box default independently from value/type
    // defaults.
    support::RareOptional<InterfaceFunctionProfile> function_profile;
    // VHDL-2008 interface procedure generics retain formal object classes,
    // modes, types, and optional named/box defaults separately from functions.
    std::optional<InterfaceProcedureProfile> procedure_profile;
    // VHDL-2008 interface package generics retain the selected template and
    // template-generic compatibility map independently from every other
    // generic family.
    std::optional<InterfacePackageProfile> package_profile;
    // VHDL value generics normalize implicit and explicit interface object
    // syntax to constant class and input mode.
    InterfaceObjectClass object_class { InterfaceObjectClass::Constant };
    PortDirection direction { PortDirection::Input };
    // A constant declaration without an initializer in a package declaration.
    // Its full declaration must appear in the corresponding package body.
    bool vhdl_deferred { };
    std::optional<SourceSpan> vhdl_completion_span;
    // A VHDL package constant: the lexical elements of its subtype
    // indication (IEEE 1076-2019 4.10; see vhdl_lexical_elements).
    std::string vhdl_subtype_lexemes;
    // A hidden parameter that carries a parameter of the interface connected
    // to an interface port (IEEE 1800-2023 25.5): the port (with the nested
    // instance names that lead to the interface) and the parameter's name in
    // the interface. Empty on every other parameter.
    std::string interface_port;
    std::string interface_member;
    ParameterDeclaration() = default;

    ParameterDeclaration(std::string parameter_name, Type parameter_type,
        Expression parameter_default, bool parameter_local,
        SourceSpan parameter_span)
        : name(std::move(parameter_name))
        , type(std::move(parameter_type))
        , default_value(std::move(parameter_default))
        , local(parameter_local)
        , span(std::move(parameter_span))
    {
    }

    ParameterDeclaration(std::string parameter_name, Type parameter_type,
        Expression parameter_default, bool parameter_local,
        SourceSpan parameter_span, ParameterKind parameter_kind,
        std::optional<Type> parameter_default_type)
        : name(std::move(parameter_name))
        , type(std::move(parameter_type))
        , default_value(std::move(parameter_default))
        , local(parameter_local)
        , span(std::move(parameter_span))
        , kind(parameter_kind)
        , default_type(std::move(parameter_default_type))
    {
    }

    ParameterDeclaration(std::string parameter_name, Type parameter_type,
        Expression parameter_default, bool parameter_local,
        SourceSpan parameter_span, ParameterKind parameter_kind,
        std::optional<Type> parameter_default_type,
        InterfaceObjectClass parameter_object_class,
        PortDirection parameter_direction)
        : name(std::move(parameter_name))
        , type(std::move(parameter_type))
        , default_value(std::move(parameter_default))
        , local(parameter_local)
        , span(std::move(parameter_span))
        , kind(parameter_kind)
        , default_type(std::move(parameter_default_type))
        , object_class(parameter_object_class)
        , direction(parameter_direction)
    {
    }
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

enum class VhdlComponentDeclarationRegion {
    Architecture,
    Entity,
    Package,
    Block,
    Generate,
};

/// A VHDL component declaration retained in declaration and lexical order.
///
/// Generic formals reuse ParameterDeclaration so value types and defaults have
/// the same representation as entity generics. The optional end name is
/// retained even though a mismatched name is diagnosed by the frontend.
struct VhdlComponentDeclaration {
    std::string name;
    std::vector<ParameterDeclaration> generics;
    std::vector<VhdlComponentPort> ports;
    std::optional<std::string> end_name;
    VhdlComponentDeclarationRegion region {
        VhdlComponentDeclarationRegion::Architecture
    };
    // Empty for a design-unit declarative region. Generated/block declarations
    // use the canonical elaborated scope (`block.loop[1]`, for example).
    std::string scope_path;
    // Canonical library/unit owner, populated for entity/package declarations
    // and retained through direct package visibility.
    std::string owner_library;
    std::string owner_name;
    std::size_t declaration_order { };
    SourceSpan span;
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

enum class VerilogUnconnectedDrive {
    None,
    Pull0,
    Pull1,
};

struct Instance {
    // The source-language unit name is retained even when an explicit
    // cross-language manifest binding overrides it.
    std::string unit_name;
    std::string vhdl_unit_name_spelling;
    std::string vhdl_architecture_name_spelling;
    // The final direct entity/configuration designator, if this is a direct
    // VHDL instantiation. Component names do not use these metadata flags.
    bool vhdl_extended_unit_name { };
    bool vhdl_extended_architecture_name { };
    std::string name;
    // VHDL: the written label when it is not `name`, else empty (15.4).
    std::string vhdl_name_spelling { };
    // Verilog UDPs permit an omitted instance name. The parser assigns a
    // deterministic internal hierarchy name while retaining this distinction;
    // ordinary module instances reject the form after target resolution.
    bool anonymous { };
    // True when compilation-unit declaration lookup identifies unit_name as a
    // user-defined primitive. Cross-file project resolution revalidates the
    // canonical declaration before elaboration.
    bool udp_instance { };
    // Empty for a scalar instance. A bounded SystemVerilog instance array is
    // expanded in this exact declared order after specialization.
    std::vector<std::int64_t> array_indices;
    // Instance-array bounds that are not literals; the array expands during
    // elaboration once parameters are known.
    std::optional<Expression> array_left;
    std::optional<Expression> array_right;
    // The leading dimensions of a multidimensional instance array, outermost
    // first; array_left/array_right or array_indices give the last one.
    std::vector<std::pair<Expression, Expression>> outer_array_ranges;
    std::vector<ParameterOverride> parameter_overrides;
    // Populated for UDP propagation-delay syntax after declaration-aware
    // frontend normalization. Module parameter overrides remain separate.
    std::optional<Delay> udp_delay;
    std::optional<VerilogDriveStrength> drive_strength;
    std::vector<PortConnection> connections;
    // True for `label: component_name ...`; false for direct entity/module
    // instantiation. VHDL configuration specifications apply only to the
    // component form.
    bool vhdl_component_instance { };
    // True for `label: configuration library.name`; the selected declaration
    // is resolved before specialization and supplies nested binding rules.
    bool vhdl_configuration_instance { };
    // Compilation-directive state at the instance declaration. Pull values
    // apply only to omitted input ports.
    VerilogUnconnectedDrive unconnected_drive { VerilogUnconnectedDrive::None };
    SourceSpan span;
};

enum class AssignmentKind {
    VhdlSignal,
    Blocking,
    NonBlocking,
    Continuous,
};

enum class ProceduralAssignmentControl {
    None,
    Delay,
    Event,
};

enum class ProceduralUpdateKind {
    None,
    Compound,
    Prefix,
    Postfix,
};

enum class VhdlDelayMechanism {
    ImplicitInertial,
    Inertial,
    Transport,
};

struct VhdlWaveformElement {
    Expression value;
    std::optional<Delay> delay;
    bool disconnect { };
    SourceSpan span;
};

struct VhdlDisconnectionSpecification {
    std::vector<std::string> signals;
    std::string type_mark;
    Delay delay;
    bool all { };
    bool others { };
    SourceSpan span;
};

enum class StatementKind {
    Assignment,
    Force,
    Release,
    If,
    Case,
    Loop,
    Break,
    Continue,
    Return,
    TaskCall,
    ProcedureCall,
    Assert,
    Delay,
    WaitOn,
    WaitUntil,
    EventTrigger,
    Fork,
    WaitFork,
    DisableFork,
    Disable,
    Display,
    FileClose,
    FileFlush,
    FileDisplay,
    MemoryLoad,
    ContainerMethod,
    MonitorControl,
    Report,
    Pause,
    Finish,
    Exit,
    Block,
    Null,
    ProceduralAssign,
    Deassign,
    WaitOrder,
    // A point of a concurrent assertion's generated monitor
    // (Statement::sva_marker).
    SvaMarker,
    // The sampling of the PSL directives of one clock of a VHDL unit
    // (Statement::vhdl_psl_sample), which PSL analysis makes.
    PslSample,
};

enum class ForkJoinKind {
    All,
    Any,
    None,
};

struct SubprogramAssociation {
    // Empty for a positional association.
    std::optional<std::string> formal;
    Expression value;
    SourceSpan span;
};

enum class CaseMatchKind {
    Exact,
    WildcardZ,
    WildcardXZ,
    Inside,
    Matches,
    VhdlMatching,
};

enum class CaseQualifier {
    None,
    Unique,
    Unique0,
    Priority,
};

enum class AssertionSeverity {
    Note,
    Warning,
    Error,
    Failure,
};

enum class OutputFormat {
    Binary,
    Hexadecimal,
    Octal,
    Decimal,
    Character,
    String,
    RealScientific,
    RealFixed,
    RealGeneral,
    Hierarchy,
    Time,
    Unformatted2,
    Unformatted4,
    // `%p`: an assignment pattern (IEEE 1800-2017 21.2.1.7).
    Pattern,
    // `%v`: a net's strength (IEEE 1800-2017 21.2.1.5).
    Strength,
    // `%l`: the library binding of the module, `library.cell` (IEEE
    // 1800-2017 21.2.1.1).
    Library,
};

struct OutputValue {
    Expression value;
    OutputFormat format { OutputFormat::Decimal };
    std::string prefix;
    bool suppress_leading_zero { };
    std::uint32_t minimum_width { };
    bool left_justify { };
    bool zero_pad { };
    std::uint32_t precision { std::numeric_limits<std::uint32_t>::max() };
};

enum class EdgeKind {
    Any,
    Positive,
    Negative,
};

struct Sensitivity {
    EdgeKind edge { EdgeKind::Any };
    std::string signal;
    SourceSpan span;
    // General packed event expressions retain their exact value graph. Direct
    // signal and wildcard controls keep the compact `signal` representation.
    Expression expression;
    // One-based parser-token ordinal for a direct identifier sensitivity.
    std::uint64_t systemverilog_source_order { };
    // The `iff` guard of one event among several in an event control (IEEE
    // 1800-2023 9.4.2.3): the event triggers only while it holds. A control
    // with one event keeps its guard on the statement or process instead.
    std::optional<Expression> guard { };
    // A VHDL direct signal entry's simple name as written (an extended
    // identifier keeps its backslashes and case, IEEE 1076-2019 15.4.3).
    std::string vhdl_spelling { };
    // Its canonical name text, as an expression name holds it.
    std::string vhdl_name_text { };
    // A SystemVerilog direct identifier's components as the parser read
    // them (`dif.clk`; IEEE 1800-2023 23.6, gate BE H3).
    support::RareVector<NameComponent> signal_components { };
};

struct CaseAlternative;
struct FunctionDeclaration;
struct DesignUnit;
struct SystemVerilogConcurrentAssertion;
struct ProcedureDeclaration;

struct SystemVerilogImport {
    std::string package;
    // Empty means wildcard import.
    std::string name;
    SourceSpan span;
    // One-based preprocessed-token ordinal of the import declaration.
    std::uint64_t systemverilog_source_order { };
    // The import of the compilation-unit package of the design file (IEEE
    // 1800-2023 3.12.1).
    bool compilation_unit_package { };
    // An import of the compilation-unit scope: written outside every design
    // element, or the compilation-unit package's. A unit's list starts with
    // them; the unit's own imports (header and body, 26.4) follow. The
    // compilation-unit scope is searched after the unit's (26.3).
    bool compilation_unit_scope { };
};

enum class SystemVerilogAssertionControlKind {
    None,
    Control,
    On,
    Off,
    Kill,
    PassOn,
    PassOff,
    FailOn,
    FailOff,
    NonvacuousOn,
    VacuousOff,
};

/// A display or report action a concurrent assertion replays when the end
/// of simulation resolves one of its attempts (IEEE 1800-2023 16.12.2).
struct SvaReplayedAction {
    bool report { };
    AssertionSeverity severity { AssertionSeverity::Error };
    bool newline { true };
    std::string text;
    SourceSpan span;
    GeneratedTextKind generated_text { GeneratedTextKind::none };
};

/// A point of a concurrent assertion's generated monitor
/// (support::SvaMarkerKind).
struct SvaMarker {
    support::SvaMarkerKind kind { support::SvaMarkerKind::outcome };
    support::SvaOutcome outcome { support::SvaOutcome::pass };
    support::SvaDirective directive { support::SvaDirective::assertion };
    // The directive's index in its unit (the coverage slot).
    std::uint32_t slot { };
    // The monitor process's name.
    std::string name;
    // A pending marker's replayed actions, in order.
    std::vector<SvaReplayedAction> actions;
};

/// StatementKind::PslSample (gate BD2 F-K-V123): the statement of a process
/// PSL analysis synthesizes for the directives of one clock of a VHDL unit
/// (IEEE 1850-2010 5.3, 6.1.1.1; 1076-2019 9.2.9). It runs the wait
/// statement it holds (`wait until clock;`, or the condition of an
/// asynchronous abort, 1850 6.2.1.5.1) forever; each time the wait
/// returns it evaluates its `leaf_count` leaves (the directives' maximal HDL
/// Booleans, 5.1.2, as conditions) and the report Strings (5.1.5) after
/// them, which are its procedure_arguments, and hands the values to the
/// directives' monitors. `leaf_base` is the position of the first leaf
/// among the group's leaves (an asynchronous abort samples one leaf).
/// A `check_only` statement (DesignUnit::vhdl_psl_checks) is never run:
/// it holds the PSL Booleans of declarations no directive uses, `leaf_count`
/// conditions then names, so that analysis checks them in their declaring
/// region (1076-2019 12, 13; 1850 5.1.2).
struct VhdlPslSampleControl {
    std::uint32_t group { };
    std::uint32_t leaf_base { };
    std::uint32_t leaf_count { };
    bool asynchronous { };
    bool check_only { };
};

struct Statement {
    StatementKind kind { StatementKind::Null };
    SourceSpan span;
    // Canonical source label when the language permits a labeled statement.
    // Concurrent VHDL assertions use this for stable process/debug naming.
    std::string label;

    AssignmentKind assignment_kind { AssignmentKind::Blocking };
    Expression target;
    Expression value;
    Expression condition;
    // SystemVerilog user-task invocation. Kept separate from expression calls
    // because task formals have direction and copy-out semantics.
    std::string task_name;
    // The identifiers of a selected task name (`u.t`, `a.b.t`), in source
    // order; empty for a simple name and for a name with an index.
    support::RareVector<NameComponent> task_name_components;
    // A synthesized callee (a class method or static task, a covergroup
    // sample or control, a container push) and its payload; `task_name` is
    // empty then.
    support::ExpressionMarker task_marker { support::ExpressionMarker::none };
    std::string task_marker_argument;
    support::RareVector<Expression> task_arguments;
    // Procedural assertion-control system tasks retain their exact policy while
    // sharing the ordinary task-call argument representation.
    SystemVerilogAssertionControlKind assertion_control {
        SystemVerilogAssertionControlKind::None
    };
    // Empty entries are positional; nonempty entries retain named task actuals.
    support::RareVector<std::string> task_argument_names;
    // The actuals of a `C#(...)::m` task name as parsed, so a class of another
    // library selects its specialization (IEEE 1800-2017 8.25.1).
    std::shared_ptr<const Type> systemverilog_task_class_selection;
    support::RareVector<FunctionArgument> class_method_arguments;
    // VHDL procedure calls retain positional or named association spans.
    std::string procedure_name;
    support::RareVector<SubprogramAssociation> procedure_arguments;
    // A VHDL sequential for-loop retains its implicit constant name and
    // locally-static discrete range until elaboration unrolls the body.
    std::string loop_variable;
    // VHDL: `loop_variable` is an extended identifier (15.4.3); its written
    // form is encode_vhdl_identifier(loop_variable, true).
    bool vhdl_loop_variable_extended { };
    // SystemVerilog procedural for-loop variable declared in its initializer.
    bool loop_variable_declared { };
    // The data type of a declared for-loop variable (IEEE 1800-2017 12.7.1).
    support::RareOptional<Type> loop_variable_type;
    // Canonical VHDL opening label for a loop, and the optional label selected
    // by exit/next on a loop-control statement.
    std::string loop_label;
    std::string loop_control_label;
    support::RareValue<Expression> loop_initial;
    support::RareValue<Expression> loop_limit;
    // The type mark of a VHDL for-loop's discrete range written as a
    // subtype indication `T range L to R` (IEEE 1076-2019 10.10, 5.3.2.2):
    // the loop parameter's type; absent for `L to R` and attribute ranges.
    support::RareOptional<Expression> vhdl_loop_range_type;
    // Runtime SystemVerilog for loops may initialize and update different
    // objects. Canonical bounded loops retain the same identifier in both.
    support::RareValue<Expression> loop_update_target;
    // Additional comma-separated SystemVerilog for-loop updates execute in
    // source order after the legacy primary target/value pair.
    support::RareVector<Statement> loop_updates;
    // Further for-loop initializations (`for (int i = 0, j = i; ...)`),
    // run in source order after `loop_initial`, once, before the first
    // condition test; a declared one's variable is in `declarations`, all
    // in the loop's one implicit scope (IEEE 1800-2023 12.7.1).
    support::RareVector<Statement> loop_initializations;
    bool loop_descending { };
    // SystemVerilog `<`/`>` loop conditions exclude the retained limit;
    // VHDL discrete ranges and SV `<=`/`>=` include it.
    bool loop_limit_exclusive { };
    // Verilog/SystemVerilog repeat statements use an anonymous ascending loop
    // from zero to the exclusive, locally-static repeat count.
    bool loop_repeat { };
    // Runtime loop forms lower to an executable SimIR backedge instead of
    // elaboration-time unrolling. Their condition is stored in `condition`.
    bool loop_runtime { };
    // SystemVerilog do-while evaluates its condition after the body. Other
    // runtime loops use the default pre-test form.
    bool loop_post_test { };
    // A parallel procedural block stores one child statement per branch.
    // Declarations and label belong to the lexical fork scope.
    ForkJoinKind fork_join_kind { ForkJoinKind::All };
    // A fork that schedules a pending update (`cb.v <= ##n e`) rather than
    // creating subprocesses; disable fork and wait fork ignore its children
    // (IEEE 1800-2017 9.6.1, 9.6.3, 14.16).
    bool fork_detached { };
    // True only for an If node synthesized from a VHDL conditional signal
    // assignment, preserving its distinct legality diagnostic.
    bool vhdl_conditional_assignment { };
    // True only for a Case node synthesized from a VHDL selected
    // assignment, whose alternatives are parts of one assignment.
    bool vhdl_selected_assignment { };
    // True only for the If node of an `elsif` branch, which the parser nests
    // in the else part of the if statement it continues (IEEE 1076-2019
    // 10.8); an `else if` is a separate statement without it.
    bool vhdl_elsif { };
    // A concurrent guarded assignment retains the keyword plus the implicit
    // block GUARD expression attached during generated-scope expansion.
    bool vhdl_guarded_assignment { };
    // A postponed concurrent assertion or procedure call executes in the same
    // read-only region as a postponed process.
    bool vhdl_postponed { };
    // Delay selected by a declarative VHDL disconnection specification. This
    // is independent of the guarded assignment's ordinary waveform delay.
    support::RareOptional<Delay> vhdl_disconnection_delay;
    support::RareValue<Expression> vhdl_guard;
    // Verilog/SystemVerilog intra-assignment timing. The associated `delay` or
    // `sensitivities` payload is distinct from statement-level timing controls.
    ProceduralAssignmentControl procedural_assignment_control {
        ProceduralAssignmentControl::None
    };
    // A repeated intra-assignment event control stores its single-evaluation
    // count in loop_limit and otherwise shares ordinary event metadata.
    bool procedural_assignment_repeat { };
    // SystemVerilog update syntax remains explicit even though `value` retains
    // the normalized binary expression used by older consumers. Elaboration
    // uses this metadata to capture the lvalue once for read-modify-write.
    ProceduralUpdateKind procedural_update_kind { ProceduralUpdateKind::None };
    std::string procedural_update_operator;
    support::RareOptional<Delay> delay;
    // A SystemVerilog ## control counts occurrences of the enclosing/default
    // clocking event rather than project-time ticks. It remains a WaitOn node
    // so existing suspension and callable-legality checks stay conservative.
    bool clocking_cycle_delay { };
    support::RareValue<Expression> clocking_cycle_count;
    // Static strength for a Verilog continuous/gate/UDP driver. Empty denotes
    // the language default strong0/strong1 contribution.
    std::optional<VerilogDriveStrength> verilog_drive_strength;
    // One directional half of a bidirectional Verilog transmission device.
    // The source expression is retained separately so elaboration/runtime can
    // break feedback cycles and propagate resistive strength without exposing
    // an artificial hierarchy object.
    bool verilog_switch_driver { };
    bool verilog_switch_bidirectional { };
    bool verilog_switch_resistive { };
    support::RareValue<Expression> verilog_switch_source;
    support::RareValue<Expression> verilog_switch_control;
    bool verilog_switch_active_high { true };
    // The gate type of a gate primitive instance's continuous assignment,
    // such as "and" or "bufif0" (IEEE 1800-2023 28.3, 37.7); empty for
    // every other statement.
    std::string gate_primitive;
    // The driver of a primitive instance this assignment is: the label of
    // the instance (`g`, `g[1]`), which of its drivers (the single output,
    // the value-one half of a bufif or notif, output `gate_driver_output`,
    // the control of a switch), and the output index. `none` and empty for
    // every other statement and for an unnamed instance.
    support::GateDriverSlot gate_driver_slot { support::GateDriverSlot::none };
    std::uint32_t gate_driver_output { };
    std::string gate_driver_instance;
    // Present only on VHDL signal assignments. VHDL variable assignments and
    // assignments from the Verilog/SystemVerilog frontends leave this empty.
    std::optional<VhdlDelayMechanism> vhdl_delay_mechanism;
    support::RareOptional<Delay> vhdl_rejection_limit;
    // VHDL force/release `out` mode targets this process-owned driver rather
    // than the signal's effective value. Default and `in` leave this false.
    bool vhdl_force_driving_value { };
    // VHDL signal-assignment leaves preserve their complete ordered waveform.
    // `value` and `delay` mirror the first element for source compatibility
    // with consumers that have not yet opted into the multi-element form.
    support::RareVector<VhdlWaveformElement> vhdl_waveform;
    bool vhdl_unaffected { };
    support::RareVector<Sensitivity> sensitivities;
    // Exact VHDL report and severity expressions. Literal text and predefined
    // severity literals also mirror into the compact legacy fields below.
    support::RareValue<Expression> vhdl_report_expression;
    support::RareValue<Expression> vhdl_severity_expression;
    std::string assertion_message;
    AssertionSeverity assertion_severity { AssertionSeverity::Error };
    // SystemVerilog immediate assertions retain explicit action-block
    // presence separately from their statement vectors because a null action
    // is semantically different from an omitted failure action. For an Assert
    // statement, `delay` denotes the grammar's exact observed-deferred `#0`
    // qualifier and `output_postponed` denotes the final-deferred qualifier;
    // neither field changes the assertion condition's procedural sampling.
    bool assertion_has_pass_action { };
    bool assertion_has_failure_action { };
    // The directive of a SystemVerilog immediate assertion and whether it
    // is deferred (`#0`) or final (IEEE 1800-2023 16.3, 37.55); an immediate
    // cover is lowered to a conditional, so its directive is kept here.
    enum class ImmediateDirective : std::uint8_t {
        None,
        Assert,
        Assume,
        Cover
    };
    ImmediateDirective immediate_directive { ImmediateDirective::None };
    bool immediate_deferred { };
    bool immediate_final { };
    // The label of a labelled immediate assertion (`a: assert (c);`), which
    // names it (IEEE 1800-2023 16.3, 37.49 vpiName).
    std::string immediate_label;
    // A foreach statement (IEEE 1800-2023 12.7.3) keeps its collection, its
    // loop variables left to right (an invalid expression for a skipped one)
    // and the span of its body's first token (37.51).
    support::RareValue<Expression> foreach_collection;
    std::vector<Expression> foreach_variables;
    SourceSpan foreach_body_span;
    // Bounded literal language output used by Verilog/SystemVerilog output
    // tasks and VHDL report statements. Formatting operands are added
    // separately.
    std::string output_text;
    bool output_newline { true };
    bool output_postponed { };
    std::optional<OutputFormat> output_format;
    std::string output_prefix;
    std::string output_suffix;
    bool output_suppress_leading_zero { };
    std::uint32_t output_minimum_width { };
    std::uint32_t output_precision { std::numeric_limits<std::uint32_t>::max() };
    bool output_left_justify { };
    bool output_zero_pad { };
    bool output_monitor { };
    bool monitor_enabled { };
    // Bounded SystemVerilog file tasks keep the integral handle separate from
    // ordinary output values. FileDisplay reuses the output formatting fields;
    // FileClose uses only this expression.
    support::RareValue<Expression> file_handle;
    // MemoryLoad reuses value for the file-name expression, target for the
    // static-array object, and the first two task_arguments for optional start
    // and finish bounds. The flags distinguish radix and read/write direction.
    // Keeping those operands in common slots avoids inflating this recursive
    // node for one task family.
    bool memory_hex { };
    bool memory_write { };
    // Multi-conversion and additional unformatted arguments retain source
    // order here. The legacy singular fields above remain the compact form for
    // one conversion and one value.
    support::RareVector<OutputValue> output_values;
    std::string output_trailing_text;
    // VPI-only source form of a Display/FileDisplay task (IEEE 1800-2023
    // 37.62): [0] the task name as written ($displayh keeps its radix),
    // [1] the leading format string literal, when the call had one.
    support::RareVector<std::string> output_source;
    // VPI-only: every argument of a Display task in source order, format
    // literals included, before the frontend folds literals into text
    // (IEEE 1800-2023 37.62 vpiArgument).
    support::RareVector<Expression> output_arguments;
    GeneratedTextKind output_generated_text { GeneratedTextKind::none };
    // StatementKind::SvaMarker.
    support::RareOptional<SvaMarker> sva_marker;
    // StatementKind::PslSample.
    support::RareOptional<VhdlPslSampleControl> vhdl_psl_sample;
    // A statement generated for an assertion construct (IEEE 1800-2023
    // 37.60, 37.73).
    support::GeneratedStatementRole generated_role {
        support::GeneratedStatementRole::none
    };
    // GeneratedStatementRole::expect: the index of the inline property
    // declaration, among the assertion declarations of the scope that holds
    // the statement's procedure or task, that is the expect statement's
    // property spec (37.73 vpiPropertySpec).
    support::RareOptional<std::uint32_t> expect_property;

    // Block contents or the true branch/delayed statement.
    support::RareVector<Statement> statements;
    // The false branch of an If statement.
    support::RareVector<Statement> else_statements;
    // Ordered alternatives and matching policy of a Verilog/SystemVerilog case
    // statement. VHDL sequential case retains the exact default.
    CaseMatchKind case_match_kind { CaseMatchKind::Exact };
    // `casez`/`casex ... matches`: how constant patterns compare (IEEE
    // 1800-2017 12.6.1).
    CaseMatchKind case_matches_wildcard { CaseMatchKind::Exact };
    CaseQualifier case_qualifier { CaseQualifier::None };
    support::RareVector<CaseAlternative> case_alternatives;
    // A concurrent assertion statement in a procedure (IEEE 1800-2017
    // 16.14.6); assertion resolution moves it to its design unit and leaves
    // the statement that enables its attempts.
    std::shared_ptr<SystemVerilogConcurrentAssertion>
        procedural_concurrent_assertion;
    // Declarations directly owned by a procedural block. VHDL-2019
    // sequential blocks admit the complete process-declarative surface;
    // RareVector keeps the added region pointer-dormant on ordinary
    // statements.
    support::RareVector<ParameterDeclaration> constants;
    support::RareVector<TypeAliasDeclaration> type_aliases;
    support::RareVector<SignalAliasDeclaration> signal_aliases;
    support::RareVector<PackageInstantiation> package_instances;
    support::RareVector<FunctionDeclaration> functions;
    support::RareVector<ProcedureDeclaration> procedures;
    support::RareVector<VariableDeclaration> declarations;
    support::RareVector<VhdlAttributeDeclaration> vhdl_attributes;
    support::RareVector<VhdlGroupDeclaration> vhdl_groups;
    // Package declarations and bodies of a VHDL-2019 sequential block
    // (10.15: its declarative part is that of a process, 11.3), each with
    // its own nested declarative region (4.7, 4.8).
    support::RareVector<DesignUnit> vhdl_local_packages;
    // Package imports declared in this statement's block scope. Import
    // visibility is lexical and must survive syntax disposal in compiled HIR.
    support::RareVector<SystemVerilogImport> systemverilog_imports;
    // One-based preprocessed-token ordinal for references such as task calls.
    // Generated statements use zero and retain legacy resolution behavior.
    std::uint64_t systemverilog_source_order { };
};

struct CaseAlternative {
    std::vector<Expression> choices;
    std::vector<Statement> statements;
    bool is_default { };
    SourceSpan span;
};

enum class ProcessKind {
    VhdlProcess,
    VerilogAlways,
    SystemVerilogAlwaysFF,
    SystemVerilogAlwaysComb,
    SystemVerilogAlwaysLatch,
    Initial,
    Final,
};

/// One event expression of the event control of a procedure that holds
/// concurrent assertions, kept for the inferred clock (IEEE 1800-2023
/// 16.14.6): `edge_identifier expression1 [iff expression2]`, or a lone
/// event variable or clocking block identifier.
struct SystemVerilogProcedureClockCandidate {
    std::vector<Token> tokens;
    bool edge { };
    // The identifier of an expression without an edge identifier.
    std::string name;
    // A term of expression1 (or the identifier) appears in the body of the
    // procedure outside its assertion statements (16.14.6 c) 2).
    bool used_in_body { };
};

struct Process {
    ProcessKind kind { ProcessKind::VhdlProcess };
    bool vhdl_postponed { };
    // VHDL: the written label when it is not its decoded name, else empty
    // (15.4).
    std::string vhdl_label_spelling { };
    // Resolver-generated concurrent assertions sample through the pre-slot
    // signal snapshot and execute their property automata in Observed.
    bool systemverilog_concurrent_assertion { };
    // The concurrent assertion statement such a process was built from: its
    // index in the concurrent assertions of the unit or generate block that
    // holds the process (IEEE 1800-2023 37.49).
    std::optional<std::size_t> systemverilog_assertion_directive;
    // A process the frontend generated for an assertion construct (a
    // monitor's clock or enable process, 16.12, 16.17): no process of the
    // source, so no VPI object (37.63).
    bool synthesized { };
    // A process the frontend generated to run one static variable's
    // declaration initializer (IEEE 1800-2023 6.8): it runs before every
    // initial or always procedure.
    bool declaration_initializer { };
    // One-based preprocessed-token ordinal of the procedure or declaration
    // the process was made from: its place in the declaration order of its
    // design element, which orders the draws of the element's
    // initialization random number generator (IEEE 1800-2023 18.14.1).
    // Zero for a process the frontend generated.
    std::uint64_t systemverilog_source_order { };
    std::string name;
    std::vector<ParameterDeclaration> constants;
    std::vector<TypeAliasDeclaration> type_aliases;
    std::vector<SignalAliasDeclaration> signal_aliases;
    std::vector<PackageInstantiation> package_instances;
    // VHDL-2008 package declarations and package bodies of this declarative
    // part (IEEE 1076-2008 4.7, 4.8, 11.3; 4.3 for a subprogram body): each
    // a declaration of the region with its own nested declarative region.
    std::vector<DesignUnit> vhdl_local_packages;
    std::vector<FunctionDeclaration> functions;
    std::vector<ProcedureDeclaration> procedures;
    std::vector<VariableDeclaration> variables;
    std::vector<Sensitivity> sensitivities;
    std::vector<Statement> statements;
    SourceSpan span;
    // Clock inference of a procedure with concurrent assertion statements
    // (16.14.6): the event expressions of its one event control, and why no
    // clock can be inferred when there is a blocking timing control or not
    // exactly one event control (a, b).
    std::vector<SystemVerilogProcedureClockCandidate>
        systemverilog_clock_candidates;
    std::string systemverilog_clock_blocker;
    std::vector<VhdlAttributeDeclaration> vhdl_attributes;
    std::vector<VhdlGroupDeclaration> vhdl_groups;
    // Implicit instances of generic subprograms named by a call's generic
    // map inside this process (IEEE 1076-2019 9.3.4).
    std::vector<GenericSubprogramInstantiation> generic_function_instances;
    std::vector<GenericSubprogramInstantiation> generic_procedure_instances;
    // The process's statement was an unnamed begin-end whose declarations
    // and statements the parser moved into the process: the block's span.
    // The block is still the procedure's statement (IEEE 1800-2023 37.44),
    // and a scope when it declares items (9.3.5, 37.12 detail 1).
    std::optional<SourceSpan> body_block;
};

/// Typed source-level HDL function.
///
/// Supported SystemVerilog functions retain explicit or implicit lifetime,
/// typed formal association metadata, and a time-free body. Frontends retain
/// the declaration separately from processes so elaboration can use eligible
/// bodies for constant evaluation and executable SimIR subroutines.
struct FunctionDeclaration {
    std::string name;
    // The identifiers of a class-qualified name (`C::f`, `C::D::new`, IEEE
    // 1800-2023 8.24), which name spells; empty for an unqualified name.
    // Readers take the parts from here (gate BE R5).
    support::ScopedName name_path;
    Type return_type;
    // VHDL-2019 permits `return identifier of type_mark`. The identifier
    // denotes an implicit subtype whose constraint comes from each call
    // context and is visible throughout the function declarative part/body.
    std::string vhdl_return_identifier;
    SourceSpan vhdl_return_identifier_span;
    std::vector<FunctionArgument> arguments;
    std::vector<ParameterDeclaration> constants;
    std::vector<TypeAliasDeclaration> type_aliases;
    std::vector<SignalAliasDeclaration> signal_aliases;
    std::vector<PackageInstantiation> package_instances;
    // VHDL-2008 package declarations and package bodies of this declarative
    // part (IEEE 1076-2008 4.7, 4.8, 11.3; 4.3 for a subprogram body): each
    // a declaration of the region with its own nested declarative region.
    std::vector<DesignUnit> vhdl_local_packages;
    std::vector<FunctionDeclaration> functions;
    std::vector<ProcedureDeclaration> procedures;
    std::vector<VariableDeclaration> variables;
    std::vector<Statement> statements;
    bool automatic { };
    bool lifetime_explicit { };
    // `extern function` prototype of an interface (IEEE 1800-2023 25.7.3).
    bool extern_prototype { };
    // The role of a function the parser generates for a unit's DPI export
    // service.
    support::DpiExportCallableRole dpi_export_role {
        support::DpiExportCallableRole::none };
    Language language { Language::SystemVerilog2017 };
    bool pure { };
    bool defined { true };
    // The lexical elements of a VHDL subprogram specification from its
    // designator, case-folded, for conformance (IEEE 1076-1993 2.7).
    std::string vhdl_specification_lexemes;
    // Nonempty only for an elaborated generic-subprogram instance.
    std::string specialization_identity;
    SourceSpan span;
    // Package/body/context sources required to specialize this callable.
    std::vector<std::string> source_dependencies;
    // Nonempty on an elaboration copy made visible through a package. Used to
    // distinguish use-visible homographs from duplicates in one local region.
    std::string visibility_owner;
    std::vector<VhdlAttributeDeclaration> vhdl_attributes;
    std::vector<VhdlGroupDeclaration> vhdl_groups;
    // SystemVerilog: the one-based parser-token ordinal from which on the name
    // is declared (IEEE 1800-2023 6.21, 23.9); zero is unknown.
    std::uint64_t systemverilog_declared_order { };
    // VHDL: the written identifier of the declaration when it is not its
    // decoded name `name` (an extended identifier with its backslashes, a
    // basic identifier in its written case), else empty; the parser sets it
    // from the declaration's own name token (IEEE 1076-2019 15.4).
    std::string vhdl_spelling { };
};

struct TaskArgument {
    std::string name;
    Type type;
    PortDirection direction { PortDirection::Input };
    SourceSpan span;
    bool reference { };
    bool const_reference { };
    bool static_reference { };
    std::optional<Expression> default_value;

    TaskArgument() = default;
    TaskArgument(std::string argument_name, Type argument_type,
        PortDirection argument_direction, SourceSpan argument_span,
        bool argument_reference = false,
        std::optional<Expression> argument_default = std::nullopt,
        bool argument_const_reference = false,
        bool argument_static_reference = false)
        : name(std::move(argument_name))
        , type(std::move(argument_type))
        , direction(argument_direction)
        , span(std::move(argument_span))
        , reference(argument_reference)
        , const_reference(argument_const_reference)
        , static_reference(argument_static_reference)
        , default_value(std::move(argument_default))
    {
    }
    // SystemVerilog: the one-based parser-token ordinal from which on the name
    // is declared (IEEE 1800-2023 6.21, 23.9); zero is unknown.
    std::uint64_t systemverilog_declared_order { };
};

/// Typed source-level SystemVerilog task.
///
/// Tasks are retained independently from functions because they have no
/// result object and their output/inout formals require copy-out semantics.
/// The current bounded subset admits automatic tasks with supported scheduler
/// controls and nonsuspending static or implicit-lifetime task bodies.
struct TaskDeclaration {
    std::string name;
    // The identifiers of a class-qualified name (`C::f`, `C::D::new`, IEEE
    // 1800-2023 8.24), which name spells; empty for an unqualified name.
    // Readers take the parts from here (gate BE R5).
    support::ScopedName name_path;
    std::vector<TaskArgument> arguments;
    std::vector<TypeAliasDeclaration> type_aliases;
    std::vector<VariableDeclaration> variables;
    std::vector<Statement> statements;
    bool automatic { };
    bool lifetime_explicit { };
    // `extern task` prototype of an interface (IEEE 1800-2023 25.7.3) and
    // its `forkjoin` form, which several modules may export.
    bool extern_prototype { };
    bool extern_forkjoin { };
    // The role of a task the parser generates for a unit's DPI export
    // service.
    support::DpiExportCallableRole dpi_export_role {
        support::DpiExportCallableRole::none };
    SourceSpan span;
};

enum class SystemVerilogClassLifetime : std::uint8_t {
    Inherited,
    Static,
    Automatic,
};

enum class SystemVerilogClassVisibility : std::uint8_t {
    Public,
    Protected,
    Local,
};

enum class SystemVerilogClassMethodKind : std::uint8_t {
    Constructor,
    Function,
    Task,
};

/// One value or type actual in a parameterized class base selection.
///
/// Exactly one of value/type_actual is populated after successful parsing.
/// Keeping type actuals separate prevents a type spelling from being folded
/// through the value-expression machinery.
struct SystemVerilogClassParameterActual {
    std::string name;
    Expression value;
    std::optional<Type> type_actual;
    SourceSpan span;
};

struct SystemVerilogClassBase {
    std::string name;
    // name as its identifiers (`p::B`, `C::N`), and declaration_identity's
    // once resolved (gate BE R5).
    support::ScopedName name_path;
    support::ScopedName declaration_path;
    // The typedef the clause was written with (`extends c_t`); name is then
    // the class it names.
    support::ScopedName typedef_path;
    std::vector<SystemVerilogClassParameterActual> parameter_actuals;
    // The arguments of `extends B(args)`, passed to the base constructor
    // (IEEE 1800-2023 8.17), in source order; the VPI extends object lists
    // them (37.32 vpiArgument). A named argument `.x(e)` keeps its name in
    // the parallel list ("" for a positional one).
    std::vector<Expression> constructor_arguments;
    std::vector<std::string> constructor_argument_names;
    SourceSpan span;
    // Populated by class-name resolution. This is a canonical declaration
    // identity, not a source-level selected-name spelling.
    std::string declaration_identity;
};

// The written name of a base class as identifiers (gate BE R5).
[[nodiscard]] inline support::ScopedName class_base_name(
    const SystemVerilogClassBase& base)
{
    if (!base.name_path.empty() || base.name.empty()) {
        return base.name_path;
    }
    return support::scoped_name(base.name);
}

// Name a base class (`B`, `p::B`): name spells `path`.
inline void set_class_base_name(
    SystemVerilogClassBase& base, support::ScopedName path)
{
    base.name = support::spelled(path);
    base.name_path = std::move(path);
}

// The class a base names, once resolved: declaration_identity spells it.
inline void set_class_base_declaration(
    SystemVerilogClassBase& base, support::ScopedName identity)
{
    base.declaration_identity = support::spelled(identity);
    base.declaration_path = std::move(identity);
}

struct SystemVerilogClassProperty {
    VariableDeclaration declaration;
    SystemVerilogClassVisibility visibility { SystemVerilogClassVisibility::Public };
    bool is_static { };
    bool is_const { };
    bool is_parameter { };
    bool is_rand { };
    bool is_randc { };
    SourceSpan span;
    // The property's role in the governed UVM library (none outside it).
    support::UvmRole uvm_role { };
};

/// A source-level class method or prototype.
///
/// Constructors have kind Constructor and an Unknown return type. Tasks and
/// functions share the same argument representation so default values and
/// reference directions remain source ordered. Extern declarations retain no
/// body; an out-of-block definition is linked by canonical_identity during
/// semantic analysis.
struct SystemVerilogClassMethod {
    std::string name;
    // The identifiers of a class-qualified name (`C::f`, `C::D::new`, IEEE
    // 1800-2023 8.24), which name spells; empty for an unqualified name.
    // Readers take the parts from here (gate BE R5).
    support::ScopedName name_path;
    std::string canonical_identity;
    // canonical_identity as identifiers: the class's, then the method's
    // name (gate BE R5).
    support::ScopedName identity_path;
    std::string library;
    std::string compilation_unit_identity;
    StandardRevision standard_revision {
        StandardRevision::SystemVerilog2017
    };
    std::string verilog_compatibility_profile { "none" };
    SystemVerilogClassMethodKind kind { SystemVerilogClassMethodKind::Function };
    Type return_type;
    std::vector<FunctionArgument> arguments;
    std::vector<TypeAliasDeclaration> type_aliases;
    std::vector<VariableDeclaration> variables;
    std::vector<Statement> statements;
    SystemVerilogClassVisibility visibility { SystemVerilogClassVisibility::Public };
    SystemVerilogClassLifetime lifetime { SystemVerilogClassLifetime::Inherited };
    bool is_static { };
    bool is_virtual { };
    bool is_pure { };
    bool is_final { };
    bool is_extern { };
    bool out_of_block_definition { };
    bool defined { true };
    SourceSpan span;
    // The method's role in the governed UVM library (none outside it).
    support::UvmRole uvm_role { };
};

struct SystemVerilogClassConstraint {
    std::string name;
    std::string canonical_identity;
    // canonical_identity as identifiers (gate BE R5).
    support::ScopedName identity_path;
    std::vector<Expression> expressions;
    SystemVerilogClassVisibility visibility { SystemVerilogClassVisibility::Public };
    bool is_static { };
    bool is_pure { };
    bool is_extern { };
    bool defined { true };
    SourceSpan span;
};

} // namespace fsim::frontend
