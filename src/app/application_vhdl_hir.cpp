// SPDX-License-Identifier: Apache-2.0
#include "application_vhdl_hir_internal.hpp"
#include "application_internal.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/vhdl_hir.hpp"


namespace fsim::app::application_detail {
namespace vh = semantic::vhdl;

[[nodiscard]] vh::UnitKind vhdl_unit_kind(
    const frontend::UnitKind kind) noexcept
{
    switch (kind) {
    case frontend::UnitKind::VhdlEntity:
        return vh::UnitKind::entity;
    case frontend::UnitKind::VhdlArchitecture:
        return vh::UnitKind::architecture;
    case frontend::UnitKind::VhdlConfiguration:
        return vh::UnitKind::configuration;
    case frontend::UnitKind::VhdlPackage:
        return vh::UnitKind::package;
    case frontend::UnitKind::VhdlContext:
        return vh::UnitKind::context;
    case frontend::UnitKind::VhdlPslVerificationUnit:
        return vh::UnitKind::psl_verification_unit;
    default:
        return vh::UnitKind::entity;
    }
}

[[nodiscard]] vh::Direction vhdl_direction(
    const frontend::PortDirection direction) noexcept
{
    switch (direction) {
    case frontend::PortDirection::Input:
        return vh::Direction::input;
    case frontend::PortDirection::Output:
        return vh::Direction::output;
    case frontend::PortDirection::Inout:
        return vh::Direction::inout;
    case frontend::PortDirection::Buffer:
        return vh::Direction::buffer;
    default:
        return vh::Direction::unknown;
    }
}

[[nodiscard]] vh::ObjectClass vhdl_object_class(
    const frontend::InterfaceObjectClass object_class) noexcept
{
    switch (object_class) {
    case frontend::InterfaceObjectClass::Constant:
        return vh::ObjectClass::constant;
    case frontend::InterfaceObjectClass::Variable:
        return vh::ObjectClass::variable;
    case frontend::InterfaceObjectClass::File:
        return vh::ObjectClass::file;
    case frontend::InterfaceObjectClass::Signal:
        return vh::ObjectClass::signal;
    }
    return vh::ObjectClass::constant;
}

semantic::vhdl::Hir build_vhdl_hir(
    const frontend::ParsedDesign& parsed,
    semantic::Model& semantics)
{
    semantic::vhdl::Hir result;
    VhdlHirBuilder builder { semantics, result };
    builder.add_design(parsed);
    complete_vhdl_executable_hir(parsed, semantics, result);
    vh::intern_names(result);
    return result;
}

semantic::vhdl::Hir build_vhdl_hir_releasing_syntax(
    frontend::ParsedDesign& parsed,
    semantic::Model& semantics)
{
    semantic::vhdl::Hir result;
    // The tables are sized once from the tokens written (analysis plan C2):
    // regrown, each doubling held the old table beside the new one, and the
    // link then copied the whole design into a third (uvvm_util: a 38 MB
    // expression table, 79 MB at its last doubling). The reserve is an
    // upper bound in practice (the UVVM libraries write 3.2 to 4.7 tokens
    // per expression, 15 to 34 per statement, 13 to 27 per declaration),
    // so the link appends its environment and analysis adds its records in
    // the room left (compiled_design_linker.cpp append); capacity never
    // written to is never paged in.
    const auto tokens = parsed.vhdl_token_count;
    reserve_hint(result.mutable_expressions(), tokens / 2U);
    reserve_hint(result.mutable_statements(), tokens / 8U);
    reserve_hint(result.mutable_declarations(), tokens / 6U);
    VhdlHirBuilder builder { semantics, result };
    builder.add_design(parsed);
    complete_vhdl_executable_hir(parsed, semantics, result, &parsed);
    vh::intern_names(result);
    return result;
}

} // namespace fsim::app::application_detail
