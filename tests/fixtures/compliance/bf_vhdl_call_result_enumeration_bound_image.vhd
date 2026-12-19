-- fsim: top=bf_vhdl_call_result_enumeration_bound_image(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- 'LEFT, 'RIGHT, 'LOW and 'HIGH of a function call's result are values of
-- the result's index type (IEEE 1076-2008 16.2.3), also when only the
-- returned value gives its bounds (4.2.1): their images are those of BIT,
-- BOOLEAN or CHARACTER values (16.2.2), a non-graphic CHARACTER by its name.
entity bf_vhdl_call_result_enumeration_bound_image is
end entity;

architecture sim of bf_vhdl_call_result_enumeration_bound_image is
  type bit_arr is array (bit range <>) of integer;
  type bool_arr is array (boolean range <>) of integer;
  type char_arr is array (character range <>) of integer;
  function mk_bit(lo, hi : bit) return bit_arr is
    variable w : bit_arr(lo to hi) := (others => 7);
  begin
    return w;
  end function;
  function mk_bool(lo, hi : boolean) return bool_arr is
    variable w : bool_arr(lo to hi) := (others => 7);
  begin
    return w;
  end function;
  function mk_char(lo, hi : character) return char_arr is
    variable w : char_arr(lo to hi) := (others => 7);
  begin
    return w;
  end function;
begin
  process
    variable bl : bit := '0';
    variable bh : bit := '1';
    variable fl : boolean := false;
    variable cl : character := character'val(128);
    variable ch : character := 'b';
  begin
    assert bit'image(mk_bit(bl, bh)'left) & bit'image(mk_bit(bl, bh)'right) = "'0''1'"
      report "bit: " & bit'image(mk_bit(bl, bh)'left) & bit'image(mk_bit(bl, bh)'right)
      severity failure;
    assert bit'image(mk_bit(bl, bh)'high) = "'1'" report "bit high" severity failure;
    assert boolean'image(mk_bool(fl, true)'low) = "false" report "boolean low" severity failure;
    assert character'image(mk_char(cl, cl)'left) = "c128"
      report "char left: " & character'image(mk_char(cl, cl)'left) severity failure;
    assert character'image(mk_char('a', ch)'right) = "'b'"
      report "char right: " & character'image(mk_char('a', ch)'right) severity failure;
    assert mk_bit(bl, bh)'left = bl and mk_char('a', ch)'right = ch
      report "bound values" severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
