-- fsim-expect-run: top=vhdl_slice_index_outside_slice_range std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5: the prefix of v(3 downto 0)(i) is the slice
-- v(3 downto 0), whose index range is 3 downto 0; the index value 5 lies in
-- the index range of v but not in the slice's, an error when the indexed
-- name is evaluated (at run time, after the report "before"; owner
-- decision 11-26). Vivado xsim 2025.2.1 reports the same index error ("index
-- value <5> is out of range [3:0]") at elaboration (VRFC 10-922), folding the
-- variable's value: a data-flow analysis beyond the LRM's static
-- expressions (9.4).
entity vhdl_slice_index_outside_slice_range is
end entity;

architecture test of vhdl_slice_index_outside_slice_range is
begin
  process
    variable i : integer := 5;
    variable v : bit_vector(7 downto 0) := x"20";
    variable b : bit;
  begin
    report "before";
    b := v(3 downto 0)(i);
    report "after: " & bit'image(b);
    wait;
  end process;
end architecture;
