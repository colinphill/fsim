// SPDX-License-Identifier: Apache-2.0
#include "elaborator_test_support.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::tests::elaboration {

void test_vhdl_interface_package_generics()
{
    auto parsed = fsim::frontend::parse_text(
        "vhdl-package-generics.vhd",
        R"(
package math_template is
  generic (bias : integer := 1);
  constant selected_value : integer := bias + 1;
  function adjust(value : integer) return integer;
end package;

package body math_template is
  function adjust(value : integer) return integer is
  begin
    return value + selected_value;
  end function;
end package body;

package service_template is
  generic (
    type item_type;
    function transform(value : item_type) return item_type;
    procedure observe(value : item_type));
  subtype exported_type is item_type;
  function apply(value : item_type) return item_type;
  procedure publish(value : item_type);
end package;

package body service_template is
  function apply(value : item_type) return item_type is
  begin
    return transform(value);
  end function;
  procedure publish(value : item_type) is
  begin
    observe(value);
  end procedure;
end package body;

entity package_leaf is
  generic (
    package api is new work.math_template
      generic map (<>));
end entity;
architecture rtl of package_leaf is
  signal input_value : integer;
begin
  process(input_value)
    variable result : integer;
  begin
    result := api.adjust(input_value) + api.selected_value;
  end process;
end architecture;

entity package_wrapper is
  generic (
    package forwarded is new work.math_template
      generic map (<>));
end entity;
architecture rtl of package_wrapper is
begin
  nested: entity work.package_leaf(rtl)
    generic map (api => forwarded)
    port map ();
end architecture;

entity fixed_package_leaf is
  generic (
    package api is new work.math_template
      generic map (bias => 4));
end entity;
architecture rtl of fixed_package_leaf is
begin
end architecture;

entity default_package_leaf is
  generic (
    package api is new work.math_template
      generic map (bias => <>));
end entity;
architecture rtl of default_package_leaf is
begin
end architecture;

entity service_leaf is
  generic (
    package api is new work.service_template
      generic map (<>));
end entity;
architecture rtl of service_leaf is
  signal input_value : api.exported_type;
begin
  process(input_value)
    variable result : api.exported_type;
  begin
    result := api.apply(input_value);
    api.publish(result);
  end process;
end architecture;

entity dependent_service_leaf is
  generic (
    type bound_type;
    function bound_transform(value : bound_type)
      return bound_type;
    procedure bound_observe(value : bound_type);
    package api is new work.service_template
      generic map (
        item_type => bound_type,
        transform => bound_transform,
        observe => bound_observe));
end entity;
architecture rtl of dependent_service_leaf is
begin
end architecture;

entity package_top is
end entity;
architecture rtl of package_top is
  package selected is new work.math_template
    generic map (bias => 4);
  package default_selected is new work.math_template
    generic map (<>);
  function increment(value : integer) return integer is
  begin
    return value + 1;
  end function;
  procedure sink(value : integer) is
  begin
    null;
  end procedure;
  package service is new work.service_template
    generic map (
      item_type => integer,
      transform => increment,
      observe => sink);
  signal source_value : integer;
begin
  local_use: process(source_value)
    variable result : service.exported_type;
  begin
    result :=
      service.apply(source_value)
      + selected.selected_value;
    service.publish(result);
  end process;
  direct_instance: entity work.package_leaf(rtl)
    generic map (selected)
    port map ();
  nested_instance: entity work.package_wrapper(rtl)
    generic map (forwarded => selected)
    port map ();
  fixed_instance: entity work.fixed_package_leaf(rtl)
    generic map (api => selected)
    port map ();
  default_instance: entity work.default_package_leaf(rtl)
    generic map (api => default_selected)
    port map ();
  service_instance: entity work.service_leaf(rtl)
    generic map (api => service)
    port map ();
  dependent_instance: entity work.dependent_service_leaf(rtl)
    generic map (
      bound_type => integer,
      bound_transform => increment,
      bound_observe => sink,
      api => service)
    port map ();
end architecture;
)",
        fsim::frontend::Language::Vhdl2008);
    if (!parsed.ok()) {
        for (const auto& diagnostic : parsed.diagnostics) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(parsed.ok());
    const auto elaborated = compile_and_elaborate(
        parsed.design, "vhdl:work.package_top(rtl)");
    if (!elaborated.ok()) {
        for (const auto& diagnostic : elaborated.diagnostics) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(elaborated.ok());
    assert(elaborated.design->specializations().size() == 8);
    const auto direct = std::ranges::find_if(
        elaborated.design->specializations(),
        [](const auto& specialization) {
            return specialization.instance
                == "package_top.direct_instance";
        });
    const auto nested = std::ranges::find_if(
        elaborated.design->specializations(),
        [](const auto& specialization) {
            return specialization.instance
                == "package_top.nested_instance.nested";
        });
    assert(direct != elaborated.design->specializations().end());
    assert(nested != elaborated.design->specializations().end());
    assert(std::ranges::any_of(
        direct->parameter_identity_values,
        [](const auto& value) {
            return value.first == "api"
                && value.second.find("work.math_template")
                != std::string::npos;
        }));
    assert(std::ranges::any_of(
        nested->parameter_identity_values,
        [](const auto& value) {
            return value.first == "api"
                && value.second.find("bias=4")
                != std::string::npos;
        }));

    const auto missing = fsim::frontend::parse_text(
        "missing-package-actual.vhd",
        R"(
package template is
  generic (value : integer := 1);
  constant item : integer := value;
end package;
entity missing is
  generic (
    package required is new work.template generic map (<>));
end entity;
architecture rtl of missing is
begin
end architecture;
)",
        fsim::frontend::Language::Vhdl2008);
    assert(missing.ok());
    const auto missing_result = compile_and_elaborate(
        missing.design, "vhdl:work.missing(rtl)");
    assert(!missing_result.ok());
    assert(has_diagnostic(
        missing_result, "FSIM-ELAB-VHPKG-004"));

    const auto invalid = fsim::frontend::parse_text(
        "invalid-package-actuals.vhd",
        R"(
package first_template is
  generic (value : integer := 1);
  constant item : integer := value;
end package;
package second_template is
  generic (value : integer := 1);
  constant item : integer := value;
end package;
package nongeneric is
  constant item : integer := 1;
end package;
package incomplete_template is
  generic (value : integer := 1);
  function missing(value : integer) return integer;
end package;
entity package_target is
  generic (
    package required is new work.first_template
      generic map (<>));
end entity;
architecture rtl of package_target is
begin
end architecture;
entity fixed_target is
  generic (
    package required is new work.first_template
      generic map (value => 3));
end entity;
architecture rtl of fixed_target is
begin
end architecture;
entity invalid_top is
end entity;
architecture rtl of invalid_top is
  package wrong_template is new work.second_template
    generic map (value => 2);
  package wrong_map is new work.first_template
    generic map (value => 2);
  package incomplete is new work.incomplete_template
    generic map (<>);
  function wrong_kind(value : integer) return integer is
  begin
    return value;
  end function;
begin
  wrong_template_instance: entity work.package_target(rtl)
    generic map (wrong_template)
    port map ();
  wrong_kind_instance: entity work.package_target(rtl)
    generic map (wrong_kind)
    port map ();
  expression_instance: entity work.package_target(rtl)
    generic map (1)
    port map ();
  incompatible_instance: entity work.fixed_target(rtl)
    generic map (required => wrong_map)
    port map ();
end architecture;
)",
        fsim::frontend::Language::Vhdl2008);
    assert(invalid.ok());
    const auto invalid_result = compile_and_elaborate(
        invalid.design, "vhdl:work.invalid_top(rtl)");
    assert(!invalid_result.ok());
    assert(has_diagnostic(
        invalid_result, "FSIM-ELAB-VHPKG-003"));
    assert(has_diagnostic(
        invalid_result, "FSIM-ELAB-VHPKG-006"));
    assert(has_diagnostic(
        invalid_result, "FSIM-ELAB-VHPKG-007"));
    assert(has_diagnostic(
        invalid_result, "FSIM-ELAB-VHPKG-008"));
    assert(has_diagnostic(
        invalid_result, "FSIM-ELAB-VHPKG-010"));

    // IEEE 1076-2019 12.4: the prefix of a selected name in a use clause
    // shall not denote an uninstantiated package; `use work.cycle_template
    // .all` (a package with a generic clause, 4.7) is rejected when the
    // unit is analyzed, before any package visibility cycle is formed.
    const auto cyclic_uninstantiated = fsim::frontend::parse_text(
        "invalid-package-cyclic-uninstantiated.vhd",
        R"(
use work.cycle_helper.all;
package cycle_template is
  generic (value : integer := 1);
  constant item : integer := value;
end package;
use work.cycle_template.all;
package cycle_helper is
  constant helper : integer := 1;
end package;
entity cyclic_top is
end entity;
architecture rtl of cyclic_top is
  package cyclic is new work.cycle_template
    generic map (value => 1);
begin
end architecture;
)",
        fsim::frontend::Language::Vhdl2008);
    assert(cyclic_uninstantiated.ok());
    const auto cyclic_uninstantiated_result = compile_and_elaborate(
        cyclic_uninstantiated.design, "vhdl:work.cyclic_top(rtl)");
    assert(!cyclic_uninstantiated_result.ok());
    assert(has_diagnostic(
        cyclic_uninstantiated_result, "FSIM-VHDL-NAME-005"));

    const auto nongeneric_template = fsim::frontend::parse_text(
        "invalid-package-nongeneric-template.vhd",
        R"(
package nongeneric is
  constant item : integer := 1;
end package;
entity invalid_top is
end entity;
architecture rtl of invalid_top is
  package unspecialized is new work.nongeneric;
begin
end architecture;
)",
        fsim::frontend::Language::Vhdl2008);
    assert(nongeneric_template.ok());
    const auto nongeneric_template_result = compile_and_elaborate(
        nongeneric_template.design, "vhdl:work.invalid_top(rtl)");
    assert(!nongeneric_template_result.ok());
    assert(std::ranges::any_of(
        nongeneric_template_result.diagnostics,
        [](const auto& diagnostic) {
            return diagnostic.code == "FSIM-VHDL-NAME-001"
                && diagnostic.message.find("'work.nongeneric'")
                    != std::string::npos;
        }));

    // An actual that is not visible (absent), a name through an undeclared
    // prefix (generated.actual) and a template name that only an expanded
    // name denotes (first_template, 12.4: `work.first_template` is not made
    // directly visible) denote nothing: analysis rejects them (12.3).
    const auto unresolved_actuals = fsim::frontend::parse_text(
        "invalid-package-actuals-names.vhd",
        R"(
package first_template is
  generic (value : integer := 1);
  constant item : integer := value;
end package;
entity package_target is
  generic (
    package required is new work.first_template
      generic map (<>));
end entity;
architecture rtl of package_target is
begin
end architecture;
entity invalid_top is
end entity;
architecture rtl of invalid_top is
begin
  invisible_instance: entity work.package_target(rtl)
    generic map (absent)
    port map ();
  scoped_instance: entity work.package_target(rtl)
    generic map (generated.actual)
    port map ();
  unspecialized_actual: entity work.package_target(rtl)
    generic map (required => first_template)
    port map ();
end architecture;
)",
        fsim::frontend::Language::Vhdl2008);
    assert(unresolved_actuals.ok());
    const auto unresolved_result = compile_and_elaborate(
        unresolved_actuals.design, "vhdl:work.invalid_top(rtl)");
    assert(!unresolved_result.ok());
    for (const auto* name : {"'absent'", "'generated'", "'first_template'"}) {
        assert(std::ranges::any_of(
            unresolved_result.diagnostics,
            [name](const auto& diagnostic) {
                return diagnostic.code == "FSIM-VHDL-NAME-001"
                    && diagnostic.message.find(name) != std::string::npos;
            }));
    }

    // Two homonymous templates are ambiguous names, rejected by the name
    // analysis (IEEE 1076-2019 12.3, 12.4) before elaboration.
    const auto ambiguous = fsim::frontend::parse_text(
        "invalid-package-actuals.vhd",
        R"(
package duplicate_template is
  generic (value : integer := 1);
  constant item : integer := value;
end package;
package duplicate_template is
  generic (value : integer := 2);
  constant item : integer := value;
end package;
entity ambiguous_top is
end entity;
architecture rtl of ambiguous_top is
  package ambiguous is new work.duplicate_template
    generic map (<>);
begin
end architecture;
)",
        fsim::frontend::Language::Vhdl2008);
    assert(ambiguous.ok());
    const auto ambiguous_result = compile_and_elaborate(
        ambiguous.design, "vhdl:work.ambiguous_top(rtl)");
    assert(!ambiguous_result.ok());
    assert(has_diagnostic(
        ambiguous_result, "FSIM-VHDL-NAME-002"));

    auto cross_language_parent = fsim::frontend::parse_text(
        "cross-language-package.sv",
        R"(
module cross_language_package;
  foreign_package_target #(.required(1)) child();
endmodule
)",
        fsim::frontend::Language::SystemVerilog2017);
    auto cross_language_child = fsim::frontend::parse_text(
        "cross-language-package.vhd",
        R"(
package template is
  generic (value : integer := 1);
  constant item : integer := value;
end package;
entity foreign_package_target is
  generic (
    package required is new work.template generic map (<>));
end entity;
architecture rtl of foreign_package_target is
begin
end architecture;
)",
        fsim::frontend::Language::Vhdl2008);
    assert(
        cross_language_parent.ok()
        && cross_language_child.ok());
    for (auto& unit : cross_language_child.design.units) {
        cross_language_parent.design.units.push_back(
            std::move(unit));
    }
    const std::vector<fsim::elaboration::Binding>
        cross_language_binding { { "cross_language_package.child",
            "vhdl:work.foreign_package_target(rtl)",
            std::nullopt } };
    const auto cross_language_result = compile_and_elaborate(
        cross_language_parent.design,
        "sv:work.cross_language_package",
        cross_language_binding);
    assert(!cross_language_result.ok());
    assert(has_diagnostic(
        cross_language_result, "FSIM-ELAB-VHPKG-002"));
}

void test_vhdl_predefined_environment_profiles()
{
    const auto parsed = fsim::frontend::parse_text(
        "vhdl87-predefined-environment.vhd",
        R"(
entity environment_child is
  port (source : in bit_vector(136 downto 0);
        result : out bit_vector(136 downto 0));
end environment_child;
architecture rtl of environment_child is
begin
  result <= source;
end rtl;

entity environment_root is end environment_root;
architecture rtl of environment_root is
  component environment_child
    port (source : in bit_vector(136 downto 0);
          result : out bit_vector(136 downto 0));
  end component;
  signal source : bit_vector(136 downto 0);
  signal result : bit_vector(136 downto 0);
  signal delay_value : time;
  signal universal_value : integer;
begin
  child : environment_child port map (source, result);
  universal_value <= 68 + 69;
end rtl;
)",
        fsim::frontend::Language::Vhdl2008,
        fsim::frontend::VhdlStandard::Vhdl1987);
    if (!parsed.ok()) {
        for (const auto& diagnostic : parsed.diagnostics) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(parsed.ok());
    const auto verify_predefined_context = [](
        const fsim::semantic::CompiledDesign& compiled,
        const std::string_view identity,
        const bool has_1993_declarations) {
        bool found_work_unit { };
        for (const auto& unit : compiled.vhdl_units()) {
            // parse_text leaves this default-work source unit's library empty;
            // its attached predefined environment records the work library.
            const auto effective_library = unit.library.empty()
                ? std::string_view { "work" }
                : std::string_view { unit.library };
            assert(effective_library == "work");
            found_work_unit = true;
            const auto& environment = unit.predefined_environment;
            assert(environment.identity == identity);
            assert(environment.working_library == "work");
            assert(environment.implicit_libraries.size() == 2U);
            assert(environment.implicit_libraries[0] == "std");
            assert(environment.implicit_libraries[1] == "work");
            assert(environment.implicit_packages.size() == 1U);
            assert(environment.implicit_packages[0] == "std.standard.all");
            assert(std::ranges::find(
                       environment.declarations, "integer")
                != environment.declarations.end());
            assert(std::ranges::find(
                       environment.declarations, "natural")
                != environment.declarations.end());
            assert(std::ranges::find(
                       environment.declarations, "bit_vector")
                != environment.declarations.end());
            assert(!unit.compatibility_profile.empty());
            const auto file_open_kind = std::ranges::find(
                environment.declarations, "file_open_kind");
            assert((file_open_kind != environment.declarations.end())
                == has_1993_declarations);
        }
        assert(found_work_unit);
    };
    const auto compiled_1987 = compile_test_design(parsed.design);
    assert(compiled_1987.valid());
    verify_predefined_context(
        compiled_1987, "ieee-1076-standard:1987:fsim-v3", false);
    const auto elaborated = compile_and_elaborate(
        parsed.design, "vhdl:work.environment_root(rtl)");
    if (!elaborated.ok()) {
        for (const auto& diagnostic : elaborated.diagnostics) {
            std::cerr << diagnostic.code << ": "
                      << diagnostic.message << '\n';
        }
    }
    assert(elaborated.ok());
    const auto result = elaborated.design->find_signal(
        "environment_root.child.result");
    assert(result);
    assert(elaborated.design->signals().at(*result).width == 137U);

    const auto vhdl_1993 = fsim::frontend::parse_text(
        "vhdl93-predefined-environment.vhd",
        R"(
entity vhdl93_predefined is end vhdl93_predefined;
architecture rtl of vhdl93_predefined is
  signal source : bit_vector(136 downto 0);
  signal result : bit_vector(136 downto 0);
  signal direction : boolean;
begin
  result <= source xnor (source sll 1);
  direction <= source'ascending;
end rtl;
)",
        fsim::frontend::Language::Vhdl2008,
        fsim::frontend::VhdlStandard::Vhdl1993);
    assert(vhdl_1993.ok());
    const auto compiled_1993 = compile_test_design(vhdl_1993.design);
    assert(compiled_1993.valid());
    verify_predefined_context(
        compiled_1993, "ieee-1076-standard:1993:fsim-v3", true);
    const auto elaborated_1993 = compile_and_elaborate(
        vhdl_1993.design, "vhdl:work.vhdl93_predefined(rtl)");
    assert(elaborated_1993.ok());
}

} // namespace fsim::tests::elaboration
