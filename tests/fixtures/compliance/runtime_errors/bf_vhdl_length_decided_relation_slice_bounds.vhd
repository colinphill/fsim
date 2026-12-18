-- fsim-expect-run: top=bf_vhdl_length_decided_relation_slice_bounds std=2008
-- fsim-expect-text: VHDL slice bounds lie outside the index range of its prefix
-- SPDX-License-Identifier: Apache-2.0
--
-- A relation whose result its operands' lengths decide (a slice against a
-- null array, 9.2.3) still evaluates its operands, and a slice whose range
-- (here another object's, by 'RANGE) lies outside its prefix's index range
-- is an error (IEEE 1076-2008 8.5).
entity bf_vhdl_length_decided_relation_slice_bounds is
end entity;

architecture sim of bf_vhdl_length_decided_relation_slice_bounds is
  type ia is array (natural range <>) of integer;
  constant ci : ia := (0, 1, 2, 3);
begin
  process
    variable vi : ia(3 to 6) := (3, 4, 5, 6);
    variable x35 : string(3 to 5) := "xyz";
    variable x24 : string(2 to 4) := "XYZ";
  begin
    report "in range: " & boolean'image(vi(x35'range) = ci(3 to 2));
    wait for 1 ns;
    report "outside: " & boolean'image(vi(x24'range) = ci(3 to 2));
    report "missed error" severity failure;
    wait;
  end process;
end architecture;
