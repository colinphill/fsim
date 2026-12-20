-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_outer_variable std=2008
-- fsim-expect-text: references variable 'total' declared outside it
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.3: a pure function references no variable of the process that declares it.
entity bf_vhdl_pure_function_outer_variable is
end entity;

architecture sim of bf_vhdl_pure_function_outer_variable is
begin
  process
    variable total : bit_vector(3 downto 0);
    function first return bit is
      variable own : bit;
    begin
      own := total(0);
      return own;
    end function;
  begin
    report bit'image(first);
    wait;
  end process;
end architecture;
