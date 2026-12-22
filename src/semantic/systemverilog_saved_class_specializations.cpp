// SPDX-License-Identifier: Apache-2.0
// What a saved design keeps of its class specializations' constants: ids in
// the constant pool are one process's, so they are left out of the artifact
// and made again when it is loaded.
#include "fsim/semantic/systemverilog_class_specialization.hpp"

#include <algorithm>
#include <span>
#include <vector>

namespace fsim::semantic::sv {

std::vector<ClassSpecialization> portable_class_specializations(
    const std::span<const ClassSpecialization> specializations)
{
    std::vector<ClassSpecialization> result(
        specializations.begin(), specializations.end());
    const auto pooled = [](const ExpressionId id) {
        return id.valid() && id.value() >= interned_constant_base;
    };
    for (auto& specialization : result) {
        for (auto& parameter : specialization.parameters) {
            if (parameter.expression && pooled(*parameter.expression)) {
                parameter.expression.reset();
            }
            std::erase_if(parameter.context_bindings,
                [&](const auto& binding) { return pooled(binding.second); });
        }
    }
    return result;
}

void reintern_class_constants(
    const std::span<ClassSpecialization> specializations, const Hir& hir)
{
    for (auto& specialization : specializations) {
        for (auto& parameter : specialization.parameters) {
            if (parameter.constant_kind != ExpressionKind::invalid) {
                parameter.expression = hir.intern_constant(
                    parameter.constant_kind, parameter.constant_text);
            }
        }
    }
}

} // namespace fsim::semantic::sv
