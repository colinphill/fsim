// SPDX-License-Identifier: Apache-2.0
// STD.ENV's TIME_RECORD (IEEE 1076-2019 16.5.5), found in the analyzed HIR.
// Both analysis checks (vhdl_hir_type_validation.cpp) and the lowerer use it,
// so it is outside the elaborator: compiling VHDL does not load it.
#include "lowerer_internal.hpp"

#include "fsim/semantic/vhdl_native_intrinsics.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_set>

namespace fsim::elaboration {

// The STD.ENV TIME_RECORD type `owner` denotes (a subtype chain ends at
// it); invalid when `owner` is not that record.
semantic::TypeId vhdl_environment_time_record_type(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::SubtypeIndication& owner)
{
    // TIME_RECORD is the ordinary record type STD.ENV declares (IEEE
    // 1076-2019 16.5.5); it is known as the result type of that package's
    // native parameterless LOCALTIME, by declaration identity.
    // The design's LOCALTIME declarations come from its native index.
    const auto localtimes = semantic::vhdl_native_declarations(
        specialization.design(), semantic::VhdlNativePackage::std_env,
        semantic::VhdlNativeName::localtime);
    const auto time_record = [&](const semantic::TypeId target) {
        return std::ranges::any_of(localtimes, [&](const auto id) {
            const auto item = specialization.find_declaration(id);
            return item && item->vhdl != nullptr && item->vhdl->callable
                && item->vhdl->callable->formals.empty()
                && item->vhdl->callable->return_type
                && item->vhdl->callable->return_type->type_mark.target == target;
        });
    };
    auto type = owner;
    std::unordered_set<std::uint32_t> visiting;
    while (type.type_mark.target.valid()) {
        if (time_record(type.type_mark.target)) {
            return type.type_mark.target;
        }
        if (!visiting.insert(type.type_mark.target.value()).second) {
            return semantic::TypeId { };
        }
        const auto definition = specialization.find_type(
            type.type_mark.target);
        if (!definition || definition->vhdl == nullptr
            || (definition->vhdl->form
                    != semantic::vhdl::TypeForm::subtype
                && definition->vhdl->form
                    != semantic::vhdl::TypeForm::alias)) {
            return semantic::TypeId { };
        }
        type = definition->vhdl->base;
    }
    return semantic::TypeId { };
}

bool vhdl_environment_time_record_subtype(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::SubtypeIndication& owner,
    const semantic::ScopeId use_scope)
{
    (void)use_scope;
    return vhdl_environment_time_record_type(specialization, owner).valid();
}

} // namespace fsim::elaboration
