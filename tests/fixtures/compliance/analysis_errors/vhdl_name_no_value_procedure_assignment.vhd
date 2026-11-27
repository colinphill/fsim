-- fsim-expect: FSIM-VHDL-TYPE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.2.1, 9.1, 10.6.2.1, 12.5: P is a procedure; its name
-- denotes no value, so it is no expression of the target's type.
-- Vivado xsim 2025.2.1 rejects it too (xvhdl VRFC 10-1471).

entity vhdl_name_no_value_procedure_assignment is
end entity;

architecture test of vhdl_name_no_value_procedure_assignment is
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
    i := p;
    wait;
  end process;
end architecture;
