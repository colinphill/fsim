// SPDX-License-Identifier: Apache-2.0
//
// Strings in constant expressions (IEEE 1800-2023 6.16, 11.2.1): which
// expressions are strings, and their operators, methods and formatting. The
// methods and the formatting are the run-time ones, so a constant and the
// same expression in a simulation have one value.
#pragma once

#include "hierarchy_sv_constant_evaluator.hpp"

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::elaboration {

/// What the string and enumeration operators ask the constant evaluator for.
class SystemVerilogConstantValues {
public:
    /// The value of an operand.
    [[nodiscard]] virtual std::optional<HirSystemVerilogConstant>
    operand(semantic::ExpressionId expression) = 0;
    /// The value of a constant or an enumeration literal.
    [[nodiscard]] virtual std::optional<HirSystemVerilogConstant>
    constant(semantic::DeclarationId declaration) = 0;
    /// The value an object has now: a variable of the running function, or a
    /// constant; none for any other object.
    [[nodiscard]] virtual std::optional<HirSystemVerilogConstant>
    object(semantic::DeclarationId declaration) = 0;

protected:
    SystemVerilogConstantValues() = default;
    SystemVerilogConstantValues(const SystemVerilogConstantValues&) = default;
    SystemVerilogConstantValues& operator=(const SystemVerilogConstantValues&)
        = default;
    ~SystemVerilogConstantValues() = default;
};

/// Whether a type is string (6.16), also through a typedef.
[[nodiscard]] bool hir_systemverilog_string_type(
    const semantic::sv::TypeReference& type) noexcept;

/// Whether an expression has type string by its declarations. A string
/// literal has not: it is a packed value that converts to one (5.9).
[[nodiscard]] bool hir_systemverilog_string_expression(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);

/// Whether an expression has type string or is made of string literals, so
/// that it can only be meant as text.
[[nodiscard]] bool hir_systemverilog_text_expression(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression);

/// The constant that holds a string.
[[nodiscard]] HirSystemVerilogConstant string_constant(std::string text);

/// The value of a string literal: an unsigned packed value of eight bits per
/// character (5.9, 11.10); "" is one NUL byte.
[[nodiscard]] std::optional<HirSystemVerilogConstant> string_literal_constant(
    std::string_view characters, std::string& error);

/// A value converted to type string: an integral value has the characters of
/// its bytes, without the zero ones (6.16).
[[nodiscard]] std::string constant_text(const HirSystemVerilogConstant& value);

/// Whether `record` is an operation evaluate_string_operation performs: a
/// string method, $sformatf, or a selection, concatenation, replication,
/// cast, conditional or relation of strings.
[[nodiscard]] bool string_operation(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record);

[[nodiscard]] std::optional<HirSystemVerilogConstant> evaluate_string_operation(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::sv::Expression& record,
    SystemVerilogConstantValues& values, std::string& error);

/// `s[i] = c`, which is putc (6.16): no change for an index outside the
/// string or a zero character.
void assign_character(std::string& target,
    const HirSystemVerilogConstant& index,
    const HirSystemVerilogConstant& character);

/// A method that changes the string it is called on: putc and the methods
/// that write a number (6.16.3, 6.16.10).
[[nodiscard]] bool execute_string_method_call(
    const semantic::sv::Expression& call, std::string& target,
    SystemVerilogConstantValues& values, std::string& error);

/// The text a format and its values give (21.2.1, 21.3.3). %m, %l and %t name
/// the place and time of a simulation and are refused.
[[nodiscard]] std::optional<std::string> format_constant_text(
    const semantic::SpecializedHirUnit& specialization,
    std::string_view format, std::span<const semantic::ExpressionId> arguments,
    SystemVerilogConstantValues& values, std::string& error);

/// The severity tasks (20.10) an evaluation runs, as elaboration messages.
struct SeverityTaskRecord {
    std::string_view code;
    std::string_view context;
    std::vector<semantic::SpecializedHirConstantEffect> effects { };

    /// False when the task's text is no constant or there are too many.
    [[nodiscard]] bool record(
        const semantic::SpecializedHirUnit& specialization,
        const semantic::sv::Statement& task,
        SystemVerilogConstantValues& values, std::string& error);
};

} // namespace fsim::elaboration
