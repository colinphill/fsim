-- fsim-expect-run: top=bf_vhdl_array_aggregate_character_check std=2008
-- fsim-expect-text: VHDL value outside of the
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.3: an aggregate's element of a
-- CHARACTER subtype
-- belongs to the element's subtype.
entity bf_vhdl_array_aggregate_character_check is
end entity;

architecture sim of bf_vhdl_array_aggregate_character_check is
  type elements is array (0 to 3) of character range 'a' to 'c';
  signal clock : bit := '0';
begin
  process
    variable k : integer := 2;
    variable a : elements;
  begin
    wait for 1 ns;
    k := k + 1;
    a := (1 => character'val(97 + k), others => 'a');
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;
