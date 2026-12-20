-- fsim-expect-run: top=bf_vhdl_alias_chain_slice_direction std=2008
-- fsim-expect-text: VHDL slice direction differs from the direction of the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- A slice has the direction of its prefix, also where the prefix is an alias of an alias whose
-- first subtype changes the direction (IEEE 1076-2008 8.5, 6.6.2).
entity bf_vhdl_alias_chain_slice_direction is
end entity;

architecture test of bf_vhdl_alias_chain_slice_direction is
  subtype ascending_index is integer range 0 to 7;
  signal descending : bit_vector(7 downto 0) := "10110001";
  alias ascending : bit_vector(ascending_index) is descending;
  alias again is ascending;
begin
  process
  begin
    report to_string(again(4 downto 2));
    wait;
  end process;
end architecture;
