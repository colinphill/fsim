-- fsim: top=m43_matching_case_elaboration(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2019 10.9, 9.2.3, 16.7: a matching case statement selects the
-- alternative whose choice gives "?=" = '1' with the selector: a '-'
-- choice element matches any element, 'H' matches '1', 'L' matches '0',
-- and a metavalue matches nothing but '-'. A function with such a case
-- statement selects if-generate branches (elaboration evaluates it,
-- 14.4.2) and gives the same values in a process. Values from the LRM,
-- confirmed on Vivado xsim 2025.2.1 except one divergence: xsim selects
-- the generate branches as here, but its process reads check_case("0H1")
-- and check_case("LL1") as FALSE ('H' ?= '1' and 'L' ?= '0' are '1' in
-- the STD_ULOGIC "?=" table, 16.7), so it fails the process check.
library ieee;
use ieee.std_logic_1164.all;

entity m43_matching_case_elaboration is
end entity;

architecture sim of m43_matching_case_elaboration is
  function check_case(x : std_logic_vector) return boolean is
  begin
    case? x is
      when "1--" => return true;
      when "01-" => return true;
      when "001" => return true;
      when others => return false;
    end case?;
  end function;
  signal t1, t2, t3, t4, t5 : boolean := false;
begin
  g1 : if check_case("110") generate
    t1 <= true;
  end generate;
  g2 : if check_case("0H1") generate
    t2 <= true;
  end generate;
  g3 : if not check_case("000") generate
    t3 <= true;
  end generate;
  g4 : if not check_case("X01") generate
    t4 <= true;
  end generate;
  g5 : if check_case("LL1") generate
    t5 <= true;
  end generate;
  process
  begin
    wait for 1 ns;
    assert t1 report "FAIL: generate 110" severity failure;
    assert t2 report "FAIL: generate 0H1" severity failure;
    assert t3 report "FAIL: generate 000" severity failure;
    assert t4 report "FAIL: generate X01" severity failure;
    assert t5 report "FAIL: generate LL1" severity failure;
    assert check_case("110") and check_case("100") and check_case("101")
      and check_case("0H1") and check_case("LL1")
      and not check_case("000") and not check_case("X01")
      report "FAIL: process" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
