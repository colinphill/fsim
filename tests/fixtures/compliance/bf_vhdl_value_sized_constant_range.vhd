-- fsim: top=bf_vhdl_value_sized_constant_range(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 5.3.2.2, 9.3.2: an unconstrained constant takes the index
-- range of its value; a string or bit-string literal value in the
-- unconstrained type's context starts at the index subtype's left bound in
-- its direction (NATURAL, POSITIVE: ascending). Its attributes, and
-- objects declared with its range, are the same at elaboration and at run
-- time.
entity bf_vhdl_value_sized_constant_range is
end entity;

architecture sim of bf_vhdl_value_sized_constant_range is
  constant B : bit_vector := "1010";
  constant X : bit_vector := x"A5";
  constant S : string := "abc";
  constant L : integer := B'left;
  constant R : integer := B'right;
  signal sb : bit_vector(B'range);
  signal sx : bit_vector(X'range);
  signal ss : string(S'range);
  signal s1 : bit_vector(B'left to B'right);
begin
  process
    variable vb : bit_vector(B'range);
    variable ok : boolean := true;
  begin
    ok := ok and L = 0 and R = 3 and B'left = 0 and B'right = 3;
    ok := ok and sb'length = 4 and sx'length = 8 and ss'length = 3 and s1'length = 4;
    ok := ok and vb'length = 4 and sx'left = 0 and ss'left = 1 and ss'right = 3;
    if ok then
      report "PASS";
    else
      report "FAIL L=" & integer'image(L) & " R=" & integer'image(R)
        & " sb=" & integer'image(sb'length) & " sx=" & integer'image(sx'length);
    end if;
    wait;
  end process;
end architecture;
