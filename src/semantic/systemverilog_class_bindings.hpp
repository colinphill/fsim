// SPDX-License-Identifier: Apache-2.0
//
// What a class specialization binds its parameters to (IEEE 1800-2023 8.25):
// the values and types, the constants of the design's pool that hold them,
// and the actuals a design unit reads them through.
#pragma once

#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::semantic::sv {

struct ValueBinding {
    std::string display;
    std::string canonical;
    std::optional<std::int64_t> integer;
    std::optional<ClassIntegralValue> integral;
    // The literal of `integral`, with its width and sign.
    std::string literal;
    std::optional<bool> boolean;
    // A real value (IEEE 1800-2023 6.12, 6.20.2).
    std::optional<double> real;
    std::optional<ExpressionId> expression;
    // The bindings `expression` reads that only the evaluating
    // specialization provides: its parameters and localparams.
    std::vector<std::pair<DeclarationId, ExpressionId>> context;
};

struct TypeBinding {
    TypeReference type;
    std::string canonical;
    // The type parameter bound, in an Environment.
    DeclarationId parameter { };
};

struct Environment {
    std::map<DeclarationId, ValueBinding> values;
    // Type actuals named through a type parameter of the design element
    // instance being lowered
    // (ClassInstanceActual::type), by the expression of the actual.
    std::map<ExpressionId, TypeBinding> instance_types;
    std::map<TypeId, TypeBinding> types;

    /// Binds the parameters `other` binds as it does.
    void take(const Environment& other);
    /// What a unit binds to read an expression here.
    [[nodiscard]] std::vector<SpecializedHirActualIdentity> unit_actuals() const;
    /// The type `parameter` takes from the integral value bound to it here
    /// (6.20.2); none for a parameter with a type of its own.
    [[nodiscard]] std::optional<TypeReference> type_of_value(
        const Declaration& parameter) const;
};

/// ConstraintBinding::constant_value: the 64-bit pattern of the value.
[[nodiscard]] std::string constraint_constant_text(std::int64_t value);

/// The value of a plain decimal literal in 64 bits.
[[nodiscard]] std::optional<std::int64_t> integer_literal(
    std::string_view text);

/// The identity of a real value: its IEEE 754 binary64 bit pattern, so equal
/// values are one specialization however they are spelled (IEEE 1800-2023
/// 6.22.1, 8.25).
[[nodiscard]] std::string real_canonical(double value);

/// Binds a computed value to the pool's literal for it: it has no literal of
/// its own, and the binding reads the same in every unit (IEEE 1800-2023
/// 8.25).
[[nodiscard]] ValueBinding constant_binding(
    const Hir& hir, const ClassInstanceActual& actual);
[[nodiscard]] ValueBinding constant_binding(const Hir& hir, std::int64_t value);
[[nodiscard]] ValueBinding constant_binding(const Hir& hir, double value);

} // namespace fsim::semantic::sv
