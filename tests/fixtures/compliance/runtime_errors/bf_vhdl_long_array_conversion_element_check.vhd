-- fsim-expect-run: top=bf_vhdl_long_array_conversion_element_check std=2008
-- fsim-expect-text: VHDL value outside of the INTEGER subtype range 0 to 2 (value 3)
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.6: an element of an array conversion's result, here of 64 elements, belongs to the target's
-- element subtype.
entity bf_vhdl_long_array_conversion_element_check is
end entity;

architecture sim of bf_vhdl_long_array_conversion_element_check is
  type plain is array (0 to 63) of integer;
  type limited is array (0 to 63) of integer range 0 to 2;
begin
  process
    variable k : integer := 2;
    variable p : plain := (others => 1);
    variable a : limited;
  begin
    wait for 1 ns;
    a := limited(p);
    k := k + 1;
    p(1) := k;
    a := limited(p);
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;
