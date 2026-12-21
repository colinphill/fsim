// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace fsim::app::application_detail {

// A declared type, with the class specialization its class parameters are
// read in (IEEE 1800-2023 8.25); empty for a type outside a class.
struct ClassDeclaredType {
    semantic::sv::TypeReference type;
    std::string specialization;
};

// What class_declared_type reads of the design and the running classes.
struct ClassDeclaredTypeSource {
    std::function<const semantic::sv::Expression*(semantic::ExpressionId)>
        expression;
    std::function<const semantic::sv::Declaration*(semantic::DeclarationId)>
        declaration;
    std::function<const semantic::sv::ClassSpecialization*(std::string_view)>
        specialization;
    // The specialization a class type names, its actuals read in the given
    // one; empty when it names none.
    std::function<std::string(
        const semantic::sv::TypeReference&, std::string_view)>
        type_specialization;
    // The type of the static property an access selects (8.9), and of the
    // result of the static method a call selects (8.10).
    std::function<std::optional<ClassDeclaredType>(
        const semantic::sv::Expression&)>
        static_property;
    std::function<std::optional<ClassDeclaredType>(
        const semantic::sv::Expression&)>
        static_result;
};

// The declared type of the variable, property, element or method result
// `id` in code of the specialization `running` (IEEE 1800-2023 6.23, 8.25);
// nothing is evaluated. None for any other expression.
[[nodiscard]] std::optional<ClassDeclaredType> class_declared_type(
    const ClassDeclaredTypeSource& source, semantic::ExpressionId id,
    std::string_view running);

} // namespace fsim::app::application_detail
