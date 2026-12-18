-- fsim-expect-run: top=bf_vhdl_null_slice_direction_runtime_bounds_null std=2008
-- fsim-expect-text: VHDL slice direction differs
-- SPDX-License-Identifier: Apache-2.0
-- A slice whose range runs the other way from its prefix's index range is
-- an error when it is evaluated, a null slice too (IEEE 1076-2008 8.5: only
-- the bounds of a null slice are exempt from the check).
entity bf_vhdl_null_slice_direction_runtime_bounds_null is end;
architecture sim of bf_vhdl_null_slice_direction_runtime_bounds_null is
  function id(s : bit_vector) return bit_vector is begin return s; end;
  function ln(s : bit_vector) return integer is begin return s'length; end;
  function sl(s : string) return integer is begin return s'length; end;
  
begin
  process
    variable vd : bit_vector(8 downto 1) := "10110100";
    variable st : string(1 to 5) := "abcde";
    variable k : integer := 1; variable m : integer := 3; variable n : integer;
    variable x : bit_vector(5 to 4);
  begin
    wait for 1 ns;
    n := ln(vd(k to k - 1));
    report "no error " & integer'image(n);
    wait;
  end process;
end architecture;
