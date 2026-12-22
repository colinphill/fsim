// SPDX-License-Identifier: Apache-2.0
#include "systemverilog_class_constant_evaluator.hpp"

namespace fsim::semantic::sv {

std::optional<ClassInstanceActual> ClassConstantEvaluator::value(
    const ExpressionId expression,
    const std::span<const SpecializedHirActualIdentity> actuals,
    const TypeReference* const declared, const ScopeId within)
{
    if (design_ == nullptr) {
        made_ = std::make_unique<const CompiledDesign>(whole_());
        design_ = made_.get();
    }
    const auto* const record
        = design_->systemverilog_hir.find_expression(expression);
    const auto* const scope = within.valid() ? design_->find_scope(within)
        : record != nullptr ? design_->find_scope(record->scope)
                            : nullptr;
    if (scope == nullptr) {
        return std::nullopt;
    }
    const auto [unit, created] = units_.try_emplace(scope->unit);
    if (created) {
        unit->second = make_specialized_hir_unit(*design_, scope->unit,
            std::span<const SpecializedHirActualIdentity> { });
    }
    return unit->second
        ? class_scope_value(*unit->second, expression, actuals, declared)
        : std::nullopt;
}

} // namespace fsim::semantic::sv
