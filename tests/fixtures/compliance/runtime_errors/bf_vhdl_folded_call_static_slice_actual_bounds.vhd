-- fsim-expect-run: top=bf_vhdl_folded_call_static_slice_actual_bounds std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
--
-- A call whose value its actual's length decides is still a call: its
-- actual, a slice with static bounds, is evaluated, and a slice whose
-- bounds lie outside its prefix's index range is an error (IEEE 1076-2008
-- 8.5), not a value folded from the slice's length.
entity bf_vhdl_folded_call_static_slice_actual_bounds is
end entity;

architecture sim of bf_vhdl_folded_call_static_slice_actual_bounds is
  subtype s3 is string(1 to 3);

  function l3(s : s3) return natural is
  begin
    return s'length;
  end function;
begin
  process
    variable v5 : string(1 to 5) := "abcde";
  begin
    report "in range: " & integer'image(l3(v5(2 to 4)));
    wait for 1 ns;
    report "outside: " & integer'image(l3(v5(4 to 6)));
    report "missed error" severity failure;
    wait;
  end process;
end architecture;
