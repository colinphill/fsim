-- fsim-expect-run: top=bf_vhdl_null_slice_direction_null_prefix std=2008
-- fsim-expect-text: VHDL slice direction differs
-- SPDX-License-Identifier: Apache-2.0
-- A slice whose range runs the other way from its prefix's index range is
-- an error, a null one too (8.5), also when the prefix's own range has one
-- element or none: its direction is its declared subtype's.
entity bf_vhdl_null_slice_direction_null_prefix is
end entity;
architecture sim of bf_vhdl_null_slice_direction_null_prefix is
  function len(s : string) return integer is
  begin
    return s'length;
  end function;
begin
  process
    variable w : string(1 to 0);
  begin
    report "length " & integer'image(len(w(0 downto 1)));
    wait;
  end process;
end architecture;
