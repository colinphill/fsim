-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 9.3.4, 6.5.7.1, 12.5: F has the formal X without a default;
-- its name written without actuals is no function call, so the relation
-- has no interpretation.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-724).

entity vhdl_name_no_value_function_relation is
end entity;

architecture test of vhdl_name_no_value_function_relation is
  function f(x : integer) return integer is
  begin
    return x;
  end function;
  procedure p is
  begin
  end procedure;
begin
  process
    variable b : boolean;
    variable i : integer;
  begin
    b := f = 0;
    wait;
  end process;
end architecture;
