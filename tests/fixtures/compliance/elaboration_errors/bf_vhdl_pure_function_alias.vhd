-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_alias std=2008
-- fsim-expect-text: references variable 'total' declared outside it
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.3: an alias of a variable declared outside the function is a reference to that variable.
entity bf_vhdl_pure_function_alias is
end entity;

architecture sim of bf_vhdl_pure_function_alias is
begin
  process
    variable total : integer := 5;
    alias other : integer is total;
    function f(x : integer) return integer is
    begin
      return x + other;
    end function;
  begin
    report integer'image(f(1));
    wait;
  end process;
end architecture;
