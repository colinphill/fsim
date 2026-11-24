// SPDX-License-Identifier: Apache-2.0
#include "elaborator_test_support.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/token.hpp"
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <iostream>
#include <string_view>

namespace fsim::tests::elaboration {
namespace {

frontend::Instance& association_instance(
    frontend::ParsedDesign& design) {
    const auto architecture = std::ranges::find_if(
        design.units,
        [](const auto& unit) {
          return unit.kind == frontend::UnitKind::VhdlArchitecture
              && unit.primary_name == "association_top";
        });
    assert(architecture != design.units.end());
    assert(architecture->instances.size() == 1);
    return architecture->instances.front();
}

const fsim::elaboration::SpecializationInfo& specialization(
    const fsim::elaboration::ElaborationResult& result) {
    const auto found = std::ranges::find(
        result.design->specializations(),
        "association_top.child",
        &fsim::elaboration::SpecializationInfo::instance);
    assert(found != result.design->specializations().end());
    return *found;
}

bool has_parameter(
    const fsim::elaboration::SpecializationInfo& selected,
    const std::string_view name,
    const std::string_view value) {
    return std::ranges::any_of(
        selected.parameter_values,
        [&](const auto& item) {
          return item.first == name && item.second == value;
        });
}

}  // namespace

void test_vhdl_generic_associations() {
    const auto based_default = frontend::parse_text(
        "generic_based_default.vhd",
        R"(
entity based_default is
  generic (item_count : integer := 16#2A#);
end entity;
architecture rtl of based_default is
  type row_array is array (natural range <>) of
    bit_vector(item_count - 40 downto 0);
  signal rows : row_array(0 to 1);
begin
end architecture;
)",
        frontend::Language::Vhdl2008);
    assert(based_default.ok());
    const auto based_result = compile_and_elaborate(
        based_default.design, "vhdl:work.based_default(rtl)");
    assert(based_result.ok());
    assert(has_parameter(
        based_result.design->specializations().front(),
        "item_count", "42"));

    auto fixture = frontend::parse_text(
        "generic_association_matrix.vhd",
        R"(
entity association_leaf is
  generic (
    first_value : integer;
    second_value : integer := 2);
end entity;
architecture rtl of association_leaf is
begin
end architecture;
entity association_top is
end entity;
architecture rtl of association_top is
begin
  child: entity work.association_leaf(rtl)
    generic map (1);
end architecture;
)",
        frontend::Language::Vhdl2008);
    assert(fixture.ok());

    const auto positive = compile_and_elaborate(
        fixture.design, "vhdl:work.association_top(rtl)");
    assert(positive.ok());
    assert(has_parameter(
        specialization(positive), "first_value", "1"));
    assert(has_parameter(
        specialization(positive), "second_value", "2"));

    auto unknown = fixture.design;
    association_instance(unknown)
        .parameter_overrides.front().name = "unknown_value";
    const auto unknown_result = compile_and_elaborate(
        unknown, "vhdl:work.association_top(rtl)");
    assert(!unknown_result.ok());
    assert(has_diagnostic(
        unknown_result, "FSIM-ELAB-GENERIC-001"));

    auto excessive = fixture.design;
    auto& excessive_actuals =
        association_instance(excessive).parameter_overrides;
    excessive_actuals.push_back(excessive_actuals.front());
    excessive_actuals.push_back(excessive_actuals.front());
    const auto excessive_result = compile_and_elaborate(
        excessive, "vhdl:work.association_top(rtl)");
    assert(!excessive_result.ok());
    assert(has_diagnostic(
        excessive_result, "FSIM-ELAB-GENERIC-001"));

    auto duplicate = fixture.design;
    auto& duplicate_actuals =
        association_instance(duplicate).parameter_overrides;
    duplicate_actuals.front().name = "first_value";
    duplicate_actuals.push_back(duplicate_actuals.front());
    const auto duplicate_result = compile_and_elaborate(
        duplicate, "vhdl:work.association_top(rtl)");
    assert(!duplicate_result.ok());
    assert(has_diagnostic(
        duplicate_result, "FSIM-ELAB-GENERIC-002"));

    auto ordered = fixture.design;
    auto& ordered_actuals =
        association_instance(ordered).parameter_overrides;
    ordered_actuals.front().name = "first_value";
    ordered_actuals.push_back(ordered_actuals.front());
    ordered_actuals.back().name.reset();
    const auto ordered_result = compile_and_elaborate(
        ordered, "vhdl:work.association_top(rtl)");
    assert(!ordered_result.ok());
    assert(has_diagnostic(
        ordered_result, "FSIM-ELAB-GENERIC-003"));

    auto dynamic = fixture.design;
    auto& dynamic_actual = association_instance(dynamic)
        .parameter_overrides.front().value;
    dynamic_actual.kind = frontend::ExpressionKind::Identifier;
    dynamic_actual.text = "runtime_signal";
    const auto dynamic_result = compile_and_elaborate(
        dynamic, "vhdl:work.association_top(rtl)");
    assert(!dynamic_result.ok());
    // The analysis rejects the undeclared name before elaboration
    // (IEEE 1076-2019 12.3).
    assert(has_diagnostic(
        dynamic_result, "FSIM-VHDL-NAME-001"));

    const auto packed_fixture = frontend::parse_text(
        "packed_generic_function_actual.vhd",
        R"(
library ieee;
use ieee.std_logic_1164.all;
entity packed_generic_leaf is
  generic (init : std_logic_vector(7 downto 0));
end entity;
architecture rtl of packed_generic_leaf is
begin
end architecture;
entity packed_generic_top is
end entity;
library ieee;
use ieee.std_logic_1164.all;
architecture rtl of packed_generic_top is
  function make_init return std_logic_vector is
  begin
    return "10100101";
  end function;
  function make_narrow_init return std_logic_vector is
  begin
    return "0100101";
  end function;
  constant packed_init : std_logic_vector(7 downto 0) := make_init;
  constant narrow_init : std_logic_vector(6 downto 0) := make_narrow_init;
begin
  child: entity work.packed_generic_leaf(rtl)
    generic map (init => packed_init);
end architecture;
)",
        frontend::Language::Vhdl2008);
    assert(packed_fixture.ok());
    const auto packed_actual = compile_and_elaborate(
        packed_fixture.design,
        "vhdl:work.packed_generic_top(rtl)");
    if (!packed_actual.ok()) {
        std::size_t printed_diagnostics { };
        for (const auto& diagnostic : packed_actual.diagnostics) {
            if (printed_diagnostics++ == 8U) {
                std::cerr << "... additional diagnostics omitted\n";
                break;
            }
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message.substr(0U, 240U) << '\n';
        }
    }
    assert(packed_actual.ok());

    auto mismatched_packed_fixture = packed_fixture.design;
    const auto packed_architecture = std::ranges::find_if(
        mismatched_packed_fixture.units,
        [](const auto& unit) {
            return unit.kind == frontend::UnitKind::VhdlArchitecture
                && unit.primary_name == "packed_generic_top";
        });
    assert(packed_architecture != mismatched_packed_fixture.units.end());
    assert(packed_architecture->instances.size() == 1U);
    packed_architecture->instances.front().parameter_overrides.front()
        .value.text = "narrow_init";
    const auto mismatched_packed_actual = compile_and_elaborate(
        mismatched_packed_fixture,
        "vhdl:work.packed_generic_top(rtl)");
    // A constant of another length does not convert to the formal's
    // constrained subtype (IEEE 1076-2019 14.3.3.2).
    assert(!mismatched_packed_actual.ok());
    assert(has_diagnostic(
        mismatched_packed_actual, "FSIM-ELAB-GENERIC-008"));

    const auto invalid_boundaries = frontend::parse_text(
        "invalid_dependent_boundaries.vhd",
        R"(
entity dependent_boundary_leaf is
  generic (width : positive := 4);
  port (input_value : in bit_vector(width - 1 downto 0));
end entity;
architecture rtl of dependent_boundary_leaf is
begin
end architecture;
entity dependent_boundary_top is
end entity;
architecture rtl of dependent_boundary_top is
  signal ascending_value : bit_vector(0 to 3);
  signal narrow_value : bit_vector(2 downto 0);
begin
  direction_child: entity work.dependent_boundary_leaf(rtl)
    generic map (width => 4)
    port map (input_value => ascending_value);
  width_child: entity work.dependent_boundary_leaf(rtl)
    generic map (width => 4)
    port map (input_value => narrow_value);
end architecture;
)",
        frontend::Language::Vhdl2008);
    assert(invalid_boundaries.ok());
    const auto invalid_boundary_result =
        compile_and_elaborate(
            invalid_boundaries.design,
            "vhdl:work.dependent_boundary_top(rtl)");
    if (!invalid_boundary_result.ok()) {
        for (const auto& diagnostic : invalid_boundary_result.diagnostics) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(!invalid_boundary_result.ok());
    assert(has_diagnostic(
        invalid_boundary_result, "FSIM-ELAB-BIND-031"));
}

}  // namespace fsim::tests::elaboration
