// SPDX-License-Identifier: Apache-2.0
//
// The value of a constant expression a class specialization reads outside
// any design element instance: a parameter default, an actual or a local
// parameter of a class of a package or compilation unit (IEEE 1800-2023
// 8.25, 11.2.1). The design's constant evaluator computes it in the unit
// that writes it.
#pragma once

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"

#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace fsim::semantic::sv {

class ClassConstantEvaluator final {
public:
    /// `design` outlives the evaluator.
    explicit ClassConstantEvaluator(const CompiledDesign& design)
        : design_(&design)
    {
    }
    /// For a loaded design, which keeps its records apart: `whole` puts them
    /// together, when the first value is asked.
    explicit ClassConstantEvaluator(WholeDesign whole)
        : whole_(std::move(whole))
    {
    }

    /// The value of `expression` (of `scope`, when it is one of the constant
    /// pool), its class parameters bound to `actuals`, for a parameter of type
    /// `declared`; none where it does not fold.
    [[nodiscard]] std::optional<ClassInstanceActual> value(
        ExpressionId expression,
        std::span<const SpecializedHirActualIdentity> actuals,
        const TypeReference* declared, ScopeId scope);

private:
    const CompiledDesign* design_ { };
    WholeDesign whole_;
    std::unique_ptr<const CompiledDesign> made_;
    // The unit each design unit's expressions are read in, once asked.
    std::map<UnitId, std::optional<SpecializedHirUnit>> units_;
};

} // namespace fsim::semantic::sv
