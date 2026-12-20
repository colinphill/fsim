-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_initial std=2008
-- fsim-expect-text: references variable 'total' declared outside it
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.3: the initial value of a local declaration is part of the function.
entity bf_vhdl_pure_function_initial is
end entity;

architecture sim of bf_vhdl_pure_function_initial is
begin
  process
    variable total : integer := 5;
    function f(x : integer) return integer is
      variable t : integer := total;
    begin
      return x + t;
    end function;
  begin
    report integer'image(f(1));
    wait;
  end process;
end architecture;
