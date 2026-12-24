// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "hierarchy_sv_constant_operands.hpp"

#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/systemverilog_scalar_folding.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::elaboration {

inline constexpr std::uint32_t hir_systemverilog_maximum_constant_width
    = 16U * 1024U * 1024U;

/// An owning, syntax-free SystemVerilog integral constant used while a HIR
/// specialization is being constructed.  The packed value is authoritative;
/// the remaining fields retain the IEEE 1800 self-determined expression
/// profile needed by parent expressions.
struct HirSystemVerilogConstant {
    runtime::PackedLogic4 packed;
    std::uint32_t width { 1U };
    bool signed_value { };
    bool unsized { };
    bool unbounded { };
    frontend::ValueDomain domain { frontend::ValueDomain::Logic4 };
    std::string nominal_type;
    std::optional<semantic::sv::PackedRange> packed_range;
    // A real-family or chandle value (IEEE 1800-2017 6.12, 6.14). The
    // packed value then holds its conversion to an integer (6.12.2), which
    // is what an integral context reads.
    std::optional<frontend::SystemVerilogScalarConstant> scalar;
    // A value of type string (6.16); the packed value then holds its
    // characters as a string literal's does (5.9).
    std::optional<std::string> text;

    [[nodiscard]] bool known() const noexcept;
    [[nodiscard]] std::optional<std::int64_t>
    integer_value() const noexcept;
    [[nodiscard]] std::string display() const;
    [[nodiscard]] std::string canonical() const;
    /// canonical() and every field of the packed range: a select of the
    /// value reads them.
    [[nodiscard]] std::string canonical_with_range() const;
};

/// The states the bits of an integral type hold: `integer` (Integer) and the
/// other four-state types, or two states (IEEE 1800-2023 6.11).
[[nodiscard]] frontend::ValueDomain hir_systemverilog_type_domain(
    const semantic::sv::TypeReference& type) noexcept;

[[nodiscard]] bool hir_systemverilog_explicit_integral_type(
    const semantic::sv::TypeReference& type) noexcept;

/// Decode the deterministic syntax-free identity used by specialization
/// keys.  This is used for second-phase conversion after all sibling actuals
/// are available in the child specialization context.
[[nodiscard]] std::optional<HirSystemVerilogConstant>
decode_hir_systemverilog_constant(std::string_view identity);

/// Return whether an expression uses only SystemVerilog constant-expression
/// forms. This is separate from evaluation: a variable with a constant
/// initializer is still not a constant expression.
[[nodiscard]] bool hir_systemverilog_constant_expression(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);

/// Decode the deterministic scalar identity used by specialization keys.
[[nodiscard]] std::optional<frontend::SystemVerilogScalarConstant>
decode_hir_systemverilog_scalar_constant(std::string_view identity);

/// Evaluate an integral expression exclusively from specialized HIR.  No
/// parser or syntax object is consulted or retained.
[[nodiscard]] std::optional<HirSystemVerilogConstant>
evaluate_hir_systemverilog_constant(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression,
    std::string& error);

/// The value of an expression only the caller can give: a name bound while a
/// callable, a loop or a let expression is expanded, or a query of a run-time
/// object. None leaves the expression to the evaluator.
using HirSystemVerilogOperandValue
    = std::function<std::optional<HirSystemVerilogConstant>(
        semantic::ExpressionId)>;

/// evaluate_hir_systemverilog_constant with `operand` asked first for the
/// expression and each operand outside a constant function's body. The value
/// is not kept: it holds for the caller's bindings only.
[[nodiscard]] std::optional<HirSystemVerilogConstant>
evaluate_hir_systemverilog_constant(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression, std::string& error,
    const HirSystemVerilogOperandValue& operand);

/// The integral value of an expression assigned to `width` bits: its operands
/// take that width where it is the wider one (IEEE 1800-2023 10.7, 11.6.1).
/// The value keeps its own width where that is wider. In an unsigned context
/// the operands are extended and computed as unsigned (11.8.2).
[[nodiscard]] std::optional<HirSystemVerilogConstant>
evaluate_hir_systemverilog_assigned_constant(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression, std::size_t width,
    bool unsigned_context, std::string& error);

/// Evaluate a constant expression of any value kind: packed, real-family
/// or chandle (IEEE 1800-2017 11.2.1). evaluate_hir_systemverilog_constant
/// accepts only an integral result.
[[nodiscard]] std::optional<HirSystemVerilogConstant>
evaluate_hir_systemverilog_value(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression,
    std::string& error);

/// The value of a constant expression of real type (shortreal, real or
/// realtime, IEEE 1800-2023 6.12), nothing for any other kind.
[[nodiscard]] std::optional<double> evaluate_hir_systemverilog_real(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);

/// The declaration a constant name selects. The result depends only on the
/// specialization and the expression, so it is kept per specialization.
[[nodiscard]] std::optional<semantic::DeclarationId>
systemverilog_constant_name_declaration(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& expression);

/// Give the semantic layer, which has no typed evaluator of its own, this one
/// (hierarchy_sv_semantic_constants.cpp). Returns true.
bool register_semantic_constant_evaluators();

/// The value of an expression assigned to a declared type: evaluated in the
/// context of the type and converted to it (IEEE 1800-2023 10.8), a keyed
/// assignment pattern in its aggregate layout.
[[nodiscard]] std::optional<HirSystemVerilogConstant>
evaluate_hir_systemverilog_typed_constant(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression,
    const semantic::sv::TypeReference& type,
    std::string& error);

/// The value a parameter takes from `expression`, an expression of
/// `specialization`: its initializer, or the actual of an instance. `type` is
/// the parameter's declared type (null when it is written without one), read
/// in `scope` of `declaring`, the unit that declares the parameter. A
/// parameter without a type takes the value's type; any other converts the
/// value, evaluated in the context of the type (IEEE 1800-2023 6.20.2, 10.8).
/// Every value of a parameter comes from here.
[[nodiscard]] std::optional<HirSystemVerilogConstant>
evaluate_hir_systemverilog_parameter(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression,
    const semantic::sv::TypeReference* type,
    const semantic::SpecializedHirUnit& declaring, semantic::ScopeId scope,
    std::string& error);

/// Whether an integral constant condition holds: x and z are false (IEEE
/// 1800-2023 12.4, 27.5).
[[nodiscard]] std::optional<bool> evaluate_hir_systemverilog_condition(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId condition);

/// The values of a case expression and its items in the type they are
/// compared in: the widest width, signed when all are (12.5).
[[nodiscard]] std::optional<std::vector<HirSystemVerilogConstant>>
evaluate_hir_systemverilog_case_values(
    const semantic::SpecializedHirUnit& specialization,
    std::span<const semantic::ExpressionId> expressions);

/// Evaluate one element of a container of type `container`, so an assignment
/// pattern takes the element type's layout (IEEE 1800-2023 10.9).
[[nodiscard]] std::optional<HirSystemVerilogConstant>
evaluate_hir_systemverilog_element_constant(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression,
    const semantic::sv::TypeReference& container,
    std::string& error);

/// The value of a fixed one-dimensional unpacked array constant: its bounds
/// and its elements from the left bound (IEEE 1800-2017 7.4).
struct HirSystemVerilogArrayConstant {
    std::int64_t left { };
    std::int64_t right { };
    std::vector<HirSystemVerilogConstant> elements;
};

/// Evaluate an unpacked array expression: an array parameter, an
/// array-valued constant function call, or a slice of one (IEEE 1800-2017
/// 7.4, 13.4).
[[nodiscard]] std::optional<HirSystemVerilogArrayConstant>
evaluate_hir_systemverilog_array_constant(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression,
    std::string& error);

/// The bits a member and element path selects in the bit stream of an
/// unpacked or packed aggregate value (IEEE 1800-2017 6.24.3).
struct HirSystemVerilogAggregateSlice {
    std::uint64_t offset { };
    std::uint64_t width { };
    std::uint64_t whole_width { };
    bool signed_value { };
    bool four_state { };
};

/// The slice `path` (`.m`, `[n]`, ...) selects in a value of `type`, laid
/// out in `owner`.
[[nodiscard]] std::optional<HirSystemVerilogAggregateSlice>
hir_systemverilog_aggregate_slice(
    const semantic::SpecializedHirUnit& owner,
    const semantic::sv::TypeReference& type,
    std::string_view path);

/// True for an unpacked structure or fixed-size unpacked array type whose
/// value is held as its bit stream.
[[nodiscard]] bool hir_systemverilog_unpacked_aggregate_type(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::TypeReference& type);

/// The bit width of a type in a specialization, or nullopt when it is not a
/// fixed-width type.
[[nodiscard]] std::optional<std::uint64_t> hir_systemverilog_type_bits(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::TypeReference& type);

/// Evaluate a real-family, time, chandle, or scalar-dependent expression
/// exclusively from compiled HIR.
[[nodiscard]] std::optional<frontend::SystemVerilogScalarConstant>
evaluate_hir_systemverilog_scalar_constant(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression,
    std::string& error);

/// The value of a constant declaration in its declared type: packed,
/// real-family or chandle (IEEE 1800-2017 6.20.2).
[[nodiscard]] std::optional<HirSystemVerilogConstant>
evaluate_hir_systemverilog_declaration_value(
    const semantic::SpecializedHirUnit& specialization,
    semantic::DeclarationId declaration,
    std::string& error);

/// The characters of a string constant: an expression of type string, or one
/// made of string literals; none for any other expression.
[[nodiscard]] std::optional<std::string> evaluate_hir_systemverilog_string(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);

/// The characters of a constant of type string or initialized with string
/// literals; none for any other declaration.
[[nodiscard]] std::optional<std::string>
evaluate_hir_systemverilog_string_declaration(
    const semantic::SpecializedHirUnit& specialization,
    semantic::DeclarationId declaration);

/// The severity tasks (IEEE 1800-2023 20.10) that the constant functions an
/// expression calls execute (13.4.3), or that `statements` are; none when a
/// statement is no constant severity task.
[[nodiscard]] std::vector<semantic::SpecializedHirConstantEffect>
evaluate_hir_systemverilog_effects(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);
[[nodiscard]] std::optional<std::vector<semantic::SpecializedHirConstantEffect>>
evaluate_hir_systemverilog_statement_effects(
    const semantic::SpecializedHirUnit& specialization,
    std::span<const semantic::StatementId> statements);

/// How deep class specializations that select each other (`F#(N - 1)::X` in
/// F) are evaluated.
inline constexpr std::ptrdiff_t maximum_class_specialization_nesting { 1024 };

/// The type of a constant declared with `declared`: that type, or the type of
/// the constant's value for one declared without a type (IEEE 1800-2023
/// 6.20.2).
[[nodiscard]] semantic::sv::TypeReference hir_systemverilog_constant_type(
    const semantic::SpecializedHirUnit& specialization,
    semantic::DeclarationId declaration,
    const semantic::sv::TypeReference& declared);

/// The scalar kind a declared type has, following a typedef or type
/// parameter to the built-in type it names, so that `typedef real real_t;
/// localparam real_t P = 2.5;` is a real parameter (IEEE 1800-2023 6.18,
/// 6.20.2); None for an aggregate or packed type.
[[nodiscard]] frontend::SystemVerilogScalarKind
hir_systemverilog_declared_scalar_kind(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::TypeReference& type, semantic::ScopeId scope);

/// Convert a constant to a real-family or chandle kind; any other kind
/// leaves an integral value unchanged.
[[nodiscard]] std::optional<HirSystemVerilogConstant>
convert_hir_systemverilog_value_kind(HirSystemVerilogConstant value,
    frontend::SystemVerilogScalarKind kind, std::string& error);

/// Evaluate a declaration as a scalar.
[[nodiscard]] std::optional<frontend::SystemVerilogScalarConstant>
evaluate_hir_systemverilog_scalar_declaration(
    const semantic::SpecializedHirUnit& specialization,
    semantic::DeclarationId declaration,
    std::string& error);

/// Apply a declaration's resolved packed profile to a self-determined value.
[[nodiscard]] std::optional<HirSystemVerilogConstant>
convert_hir_systemverilog_constant(
    HirSystemVerilogConstant value,
    const semantic::sv::TypeReference& type,
    std::string& error,
    const semantic::SpecializedHirUnit* specialization = nullptr);

} // namespace fsim::elaboration
