-- fsim: top=bf_vhdl_shaped_enumeration_bound_to_string(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- A bound of an array indexed by a declared enumeration type is a value of
-- that type (IEEE 1076-2008 16.2.3), also when only run time gives the
-- array's range: TO_STRING of it is the literal's image (5.7), as for a
-- variable of the type.
entity bf_vhdl_shaped_enumeration_bound_to_string is
end entity;

architecture sim of bf_vhdl_shaped_enumeration_bound_to_string is
  type st is (s0, s1, s2, s3, s4, s5, s6, s7, s8);
  type arr is array (st range <>) of integer;
  function local_bounds(lo, hi : st) return string is
    variable w : arr(lo to hi);
    variable d : arr(hi downto lo);
  begin
    return to_string(w'left) & to_string(d'left) & to_string(w'high) & to_string(d'low);
  end function;
  function mk(lo, hi : st) return arr is
    variable w : arr(lo to hi) := (others => 0);
  begin
    return w;
  end function;
begin
  process
    variable lo : st := s3;
  begin
    assert local_bounds(s3, s8) = "s3s8s8s3"
      report "local bounds: " & local_bounds(s3, s8) severity failure;
    assert to_string(mk(lo, s6)'right) = "s6"
      report "call bound: " & to_string(mk(lo, s6)'right) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
