-- fsim-expect-run: top=vhdl_slice_index_outside_dynamic_slice_range std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL index is outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 8.4, 8.5, 10.6.2.1: the target v(0 to j)(i) indexes the
-- slice v(0 to j), whose index range is 0 to 1 when the assignment runs
-- (j = 1); the index value 2 lies in the index range of v but not in the
-- slice's, an error when the target is evaluated (at run time, after the
-- report "before"). Vivado xsim 2025.2.1 reports the same error.
entity vhdl_slice_index_outside_dynamic_slice_range is
end entity;

architecture test of vhdl_slice_index_outside_dynamic_slice_range is
begin
  process
    variable i : integer := 2;
    variable j : integer := 1;
    variable v : bit_vector(0 to 3) := "0000";
  begin
    report "before";
    v(0 to j)(i) := '1';
    report "after: " & to_string(v);
    wait;
  end process;
end architecture;
