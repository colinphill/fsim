// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/systemverilog_hir.hpp"

#include <functional>
#include <map>

namespace fsim::semantic {

class CompiledDesign;
class SpecializedHirUnit;

/// The SystemVerilog type definitions of `design`, those `effective`
/// specializes among them.
[[nodiscard]] std::function<const sv::TypeDefinition*(TypeId)>
type_definitions_of(
    const CompiledDesign& design, const SpecializedHirUnit* effective);
/// Those of the table `types`.
[[nodiscard]] std::function<const sv::TypeDefinition*(TypeId)>
type_definitions_of(const std::map<TypeId, const sv::TypeDefinition*>& types);

/// The type `use` denotes when the type name it writes stands for
/// `replacement`: that type under the packed and unpacked dimensions, the
/// container form and the class specialization the use adds (IEEE 1800-2023
/// 6.18, 7.4). `types` finds a type's definition: the replacement can itself
/// be dimensions over a name.
[[nodiscard]] sv::TypeReference retain_systemverilog_declarator(
    sv::TypeReference replacement, const sv::TypeReference& use,
    const std::function<const sv::TypeDefinition*(TypeId)>& types,
    bool packed_element = false);

} // namespace fsim::semantic
