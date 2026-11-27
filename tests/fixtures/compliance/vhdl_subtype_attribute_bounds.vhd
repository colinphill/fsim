-- fsim: top=vhdl_subtype_attribute_bounds(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 16.2.2: O'SUBTYPE is the fully constrained subtype of the
-- object O, a prefix of the attributes of a type or subtype ('HIGH, 'LEFT,
-- 'LENGTH). Expected values from the LRM; not verified on a
-- commercial simulator.
entity vhdl_subtype_attribute_bounds is
end entity;

architecture sim of vhdl_subtype_attribute_bounds is
begin
  process
    variable v : integer range 0 to 7 := 5;
    variable b : bit_vector(3 downto 0);
    variable x : integer;
  begin
    x := v'subtype'high;
    assert x = 7 severity failure;
    assert v'subtype'left = 0 and v'subtype'low = 0 severity failure;
    assert b'subtype'length = 4 and b'subtype'left = 3 severity failure;
    assert integer'image(v'subtype'high) = "7" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
