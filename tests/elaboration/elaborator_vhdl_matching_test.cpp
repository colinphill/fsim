// SPDX-License-Identifier: Apache-2.0
#include "elaborator_test_support.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/runtime/simir.hpp"
#include <algorithm>
#include <cassert>

namespace fsim::tests::elaboration {

void test_vhdl_matching_statements() {
  using fsim::runtime::simir::Binary;
  using fsim::runtime::simir::BinaryOperator;

  const auto positive = fsim::frontend::parse_text(
      "vhdl_matching.vhd",
      R"(
library ieee;
use ieee.std_logic_1164.all;
entity vhdl_matching is
  port (selector : in std_logic_vector(3 downto 0);
        observed : out integer);
end entity;
architecture rtl of vhdl_matching is
begin
  process(selector)
    variable value : integer := 0;
  begin
    case? selector is
      when "1001" => value := 1;
      when others => value := 0;
    end case?;
    with selector select?
      value := value + 1 when "10--", value when others;
    observed <= value + 1 when selector ?= "1---" else value;
  end process;
end architecture;
)",
      fsim::frontend::Language::Vhdl2008);
  assert(positive.ok());
  const auto elaborated = compile_and_elaborate(
      positive.design, "vhdl:work.vhdl_matching(rtl)");
  assert(elaborated.ok());
  assert(elaborated.design);
  const auto& operations =
      elaborated.design->processes().front().operations;
  assert(std::ranges::count_if(
             operations,
             [](const auto& operation) {
               const auto* binary =
                   fsim::runtime::simir::operation_get_if<Binary>(
                       &operation);
               return binary != nullptr
                   && binary->operation
                       == BinaryOperator::vhdl_match_equal;
             })
         == 3);

  const auto overlap = fsim::frontend::parse_text(
      "vhdl_matching_overlap.vhd",
      R"(
library ieee;
use ieee.std_logic_1164.all;
entity vhdl_matching_overlap is
  port (selector : in std_logic_vector(1 downto 0));
end entity;
architecture rtl of vhdl_matching_overlap is
begin
  process(selector) begin
    case? selector is
      when "1-" => null;
      when "-1" => null;
      when others => null;
    end case?;
  end process;
end architecture;
)",
      fsim::frontend::Language::Vhdl2008);
  assert(overlap.ok());
  const auto rejected_overlap = compile_and_elaborate(
      overlap.design, "vhdl:work.vhdl_matching_overlap(rtl)");
  assert(!rejected_overlap.ok());
  assert(has_diagnostic(
      rejected_overlap, "FSIM-ELAB-VHDLMATCH-003"));

  const auto integer_selector = fsim::frontend::parse_text(
      "vhdl_matching_integer_case.vhd",
      R"(
entity vhdl_matching_integer_case is end entity;
architecture rtl of vhdl_matching_integer_case is begin
  process begin
    case? 1 is when 1 => null; when others => null; end case?;
  end process;
end architecture;
)",
      fsim::frontend::Language::Vhdl2008);
  assert(integer_selector.ok());
  const auto rejected_integer = compile_and_elaborate(
      integer_selector.design,
      "vhdl:work.vhdl_matching_integer_case(rtl)");
  assert(!rejected_integer.ok());
  assert(has_diagnostic(
      rejected_integer, "FSIM-ELAB-VHDLMATCH-001"));

  // Analysis (IEEE 1076-2019 9.2.3, 12.5) rejects "?=" on two
  // universal_integer operands before elaboration sees it.
  const auto integer_match = fsim::frontend::parse_text(
      "vhdl_matching_integer.vhd",
      R"(
entity vhdl_matching_integer is end entity;
architecture rtl of vhdl_matching_integer is begin
  process begin
    if 1 ?= 1 then null; end if;
  end process;
end architecture;
)",
      fsim::frontend::Language::Vhdl2008);
  assert(integer_match.ok());
  const auto rejected_match = compile_and_elaborate(
      integer_match.design,
      "vhdl:work.vhdl_matching_integer(rtl)");
  assert(!rejected_match.ok());
  assert(has_diagnostic(rejected_match, "FSIM-VHDL-TYPE-001"));
}

}  // namespace fsim::tests::elaboration
