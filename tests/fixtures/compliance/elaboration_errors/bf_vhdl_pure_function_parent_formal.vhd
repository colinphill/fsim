-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_parent_formal std=2008
-- fsim-expect-text: references variable 'sum' declared outside it
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.3: a pure function references no variable formal of the procedure that declares it.
entity bf_vhdl_pure_function_parent_formal is
end entity;

architecture sim of bf_vhdl_pure_function_parent_formal is
  procedure add(variable sum : inout integer; n : in integer) is
    function next_sum return integer is
    begin
      return sum + n;
    end function;
  begin
    sum := next_sum;
  end procedure;
begin
  process
    variable s : integer := 1;
  begin
    add(s, 2);
    report integer'image(s);
    wait;
  end process;
end architecture;
