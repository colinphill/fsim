-- fsim-expect-run: top=vhdl_literal_actual_subtype_check_20261127 std=2008
-- fsim-expect-text: value outside of the INTEGER subtype range
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.1, 5.2.1, 10.6.2.1: the bounds of the subtype b are
-- evaluated when its declaration is elaborated, from the formal hi; the
-- execution of a variable assignment checks that the value belongs to the
-- subtype of the variable, whatever form the call's actuals have. The call
-- g(3, 2) fits 0 to 3; the call g(3, 4), with literal actuals, does not: an
-- error when its assignment is executed, after the report "inside" (a call
-- with literal actuals used to be folded without the check and returned 4).
-- Vivado xsim 2025.2.1 folds this call at elaboration and reports "value 4
-- is out of target constraint range 0 to 3" there.
entity vhdl_literal_actual_subtype_check_20261127 is
end entity;

architecture test of vhdl_literal_actual_subtype_check_20261127 is
  function g(hi : integer; val : integer) return integer is
    subtype b is integer range 0 to hi;
    variable v : b := 0;
  begin
    v := val;
    return v;
  end function;
begin
  process
    variable r : integer;
  begin
    r := g(3, 2);
    assert r = 2 report "wrong value " & integer'image(r) severity failure;
    report "inside";
    r := g(3, 4);
    report "after: " & integer'image(r);
    wait;
  end process;
end architecture;
