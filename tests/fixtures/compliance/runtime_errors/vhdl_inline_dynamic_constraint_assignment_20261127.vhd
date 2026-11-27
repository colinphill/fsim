-- fsim-expect-run: top=vhdl_inline_dynamic_constraint_assignment_20261127 std=2008
-- fsim-expect-text: value outside of the INTEGER subtype range of y
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 6.3, 14.4.2.1, 10.6.2.1: the range constraint of the subtype
-- indication of y (integer range 0 to h) is evaluated when the declaration
-- of y is elaborated, from the variable h; the execution of a variable
-- assignment checks that the value belongs to that subtype. y := 2 fits
-- 0 to 3; y := x (4) does not: an error when that assignment is executed,
-- after the report "inside" (the constraint used to be left unchecked and
-- y took 4). Vivado xsim 2025.2.1 folds the variables' initial values and
-- reports "value 4 is out of target constraint range 0 to 3" at elaboration.
entity vhdl_inline_dynamic_constraint_assignment_20261127 is
end entity;

architecture test of vhdl_inline_dynamic_constraint_assignment_20261127 is
begin
  process
    variable h : integer := 3;
    variable x : integer := 4;
    variable y : integer range 0 to h := 0;
  begin
    y := 2;
    assert y = 2 report "wrong value " & integer'image(y) severity failure;
    report "inside";
    y := x;
    report "after: " & integer'image(y);
    wait;
  end process;
end architecture;
