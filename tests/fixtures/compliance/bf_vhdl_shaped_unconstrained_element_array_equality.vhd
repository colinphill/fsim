-- fsim: top=bf_vhdl_shaped_unconstrained_element_array_equality(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- Two arrays of an array type with unconstrained elements are equal when
-- they have the same number of elements and the matching elements are
-- equal (IEEE 1076-2008 9.2.3): a formal whose subtype leaves the elements
-- unconstrained compares equal to a local of the same values whose element
-- subtype is constrained, and unequal when one element differs.
library ieee;
use ieee.std_logic_1164.all;

entity bf_vhdl_shaped_unconstrained_element_array_equality is
end entity;

architecture sim of bf_vhdl_shaped_unconstrained_element_array_equality is
  type osv is array (natural range <>) of std_logic_vector;
  function filled_equal(x : osv; b : std_ulogic) return boolean is
    variable r : osv(x'range)(7 downto 0) := (others => (others => b));
  begin
    return x = r;
  end function;
  function copies_equal(x, y : osv) return boolean is
  begin
    return x = y and not (x /= y);
  end function;
begin
  process
    variable vo, vp : osv(1 to 2)(7 downto 0);
  begin
    vo := (others => (others => '1'));
    vp := vo;
    assert filled_equal(vo, '1') report "filled copy unequal" severity failure;
    assert not filled_equal(vo, '0') report "different values equal" severity failure;
    assert copies_equal(vo, vp) report "copies unequal" severity failure;
    vp(2)(3) := '0';
    assert not filled_equal(vp, '1') report "one changed bit still equal" severity failure;
    assert not copies_equal(vo, vp) report "changed copy equal" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
