-- fsim-expect-run: top=vhdl_integer_dynamic_subtype_assignment std=2008
-- fsim-expect-text: value outside of the INTEGER subtype range of v
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.1, 5.2.1, 10.6.2.1: the bounds of the subtype b are
-- evaluated when its declaration is elaborated, from the formal hi; the
-- execution of a variable assignment checks that the value belongs to the
-- subtype of the variable. The call with val = 2 fits 0 to 3; the call
-- with val = 4 does not, an error when that assignment is executed (after
-- the report "inside"). Vivado xsim 2025.2.1 reports this error only when it
-- folds the call's actuals at elaboration (literal actuals: "value 4 is
-- out of target constraint range 0 to 3"); with these variable actuals it
-- runs on and prints "after", against 10.6.2.1.
entity vhdl_integer_dynamic_subtype_assignment is
end entity;

architecture test of vhdl_integer_dynamic_subtype_assignment is
  function g(hi : integer; val : integer) return integer is
    subtype b is integer range 0 to hi;
    variable v : b := 0;
  begin
    v := val;
    return v;
  end function;
begin
  process
    variable hi : integer := 3;
    variable val : integer := 2;
    variable r : integer;
  begin
    r := g(hi, val);
    assert r = 2 report "wrong value " & integer'image(r) severity failure;
    report "inside";
    val := val + 2;
    r := g(hi, val);
    report "after: " & integer'image(r);
    wait;
  end process;
end architecture;
