// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::elaboration::vhdl_configuration_detail {

std::string configuration_canonical_name(std::string_view);
bool configuration_name_equal(std::string_view, std::string_view);
std::vector<std::string> configuration_name_parts(std::string_view);

std::string configuration_expression_identity(
    const semantic::CompiledDesign&, semantic::ExpressionId);
std::optional<std::int64_t> configuration_static_integer(
    const semantic::CompiledDesign&, semantic::ExpressionId);

// The generate scopes a block configuration selects: the block itself, one
// generate parameter value, or every value of a static discrete range.
std::optional<std::vector<std::string>> configuration_block_scopes(
    const semantic::CompiledDesign&,
    const semantic::vhdl::BlockConfiguration&);

// The region of the alternative an if or case generate statement's block
// configuration names by its alternative label (IEEE 1076-2008 3.4.2), none
// for any other block configuration.
std::optional<semantic::ScopeId> configuration_alternative_scope(
    const semantic::CompiledDesign&,
    const semantic::vhdl::BlockConfiguration&);

// Whether `scope` lies in the body of the alternative whose region is
// `alternative`: the block configuration naming it applies there (3.4.2).
bool configuration_alternative_holds(
    const semantic::CompiledDesign&, semantic::ScopeId alternative,
    semantic::ScopeId scope);

std::optional<std::vector<std::string>> configuration_occurrence_parts(
    const semantic::CompiledDesign&,
    const semantic::vhdl::Unit&,
    const semantic::vhdl::Instance&,
    std::string_view occurrence_path);

} // namespace fsim::elaboration::vhdl_configuration_detail
