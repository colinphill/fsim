-- fsim: top=bf_vhdl_alias_view_formal_element_static(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- An element of an alias that views a formal with its own index range is a
-- static name (IEEE 1076-2008 6.6.2 c), 8.1, 9.4.3 k): `n(0)` of `alias n :
-- std_logic_vector(7 downto 0) is v` may be aliased, and denotes the element
-- of V at the same position from the left (6.6.2, 8.4). The formal's
-- direction is known only at the call, so the element's index in V reads
-- V'ASCENDING (audit r44 F1: reported FSIM-ELAB-VHALIAS-005).
-- nvc 1.16 and Vivado xsim 2025.2.1 accept it and print the PASS report.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_alias_view_formal_element_static is
end entity;

architecture sim of bf_vhdl_alias_view_formal_element_static is
  function last(v : std_logic_vector) return std_logic is
    alias n : std_logic_vector(7 downto 0) is v;
    alias x : std_logic is n(0);
  begin
    return x;
  end function;
  function first(v : std_logic_vector) return std_logic is
    alias n : std_logic_vector(0 to 7) is v;
    alias x : std_logic is n(0);
  begin
    return x;
  end function;
begin
  process
    variable d : std_logic_vector(15 downto 8) := "10000001";
    variable a : std_logic_vector(1 to 8) := "01111110";
  begin
    d(8) := '0';
    assert last(d) = '0' report "descending actual: last element" severity failure;
    assert first(d) = '1' report "descending actual: first element" severity failure;
    a(8) := '1';
    assert last(a) = '1' report "ascending actual: last element" severity failure;
    assert first(a) = '0' report "ascending actual: first element" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
