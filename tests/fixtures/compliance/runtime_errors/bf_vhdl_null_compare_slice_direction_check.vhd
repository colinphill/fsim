-- fsim-expect-run: top=bf_vhdl_null_compare_slice_direction_check std=2008
-- fsim-expect-text: bf_vhdl_null_compare_slice_direction_check.vhd:17:43: fatal[FSIM-RUN-CHECK]: VHDL slice direction differs from the direction of the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
-- A slice that is not null has both bounds in its prefix's index range and
-- its prefix's direction (IEEE 1076-2008 8.5), compared with a null array
-- too: evaluating `b8(x'range) = bn` with x 4 downto 2 is an error.
entity bf_vhdl_null_compare_slice_direction_check is
end entity;

architecture sim of bf_vhdl_null_compare_slice_direction_check is
  constant b8 : bit_vector(1 to 8) := "10110100";
  constant bn : bit_vector(3 to 2) := (others => '0');
  constant s8 : string(1 to 8) := "abcdefgh";

  procedure compare(x : bit_vector; y : string) is
  begin
    report "unexpected: " & boolean'image(b8(x'range) = bn);
  end procedure;
begin
  process
    variable vx : bit_vector(4 downto 2);
    variable vy : string(4 downto 2);
  begin
    compare(vx, vy);
    wait;
  end process;
end architecture;
