-- fsim-expect-run: top=vhdl_real_dynamic_subtype_assignment std=2008
-- fsim-expect-text: value outside of the REAL subtype range of v
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 14.4.2.1, 5.2.1, 10.6.2.1: the bounds of the subtype b are
-- evaluated when its declaration is elaborated, from the formal hi; the
-- execution of a variable assignment checks that the value belongs to the
-- subtype of the variable. The call with val = 2.5 fits 0.0 to 3.0; the call
-- with val = 4.5 does not, an error when that assignment is executed (after
-- the report "inside"). Vivado xsim 2025.2.1 reports this error only when it
-- folds the call's actuals at elaboration (literal actuals: "value 4.5 is
-- out of target constraint range 0.0 to 3.0"); with these variable actuals it
-- runs on and prints "after", against 10.6.2.1.
entity vhdl_real_dynamic_subtype_assignment is
end entity;

architecture test of vhdl_real_dynamic_subtype_assignment is
  function f(hi : real; val : real) return real is
    subtype b is real range 0.0 to hi;
    variable v : b := 0.0;
  begin
    v := val;
    return v;
  end function;
begin
  process
    variable hi : real := 3.0;
    variable val : real := 2.5;
    variable r : real;
  begin
    r := f(hi, val);
    assert r = 2.5 report "wrong value " & real'image(r) severity failure;
    report "inside";
    val := val + 2.0;
    r := f(hi, val);
    report "after: " & real'image(r);
    wait;
  end process;
end architecture;
