-- fsim-expect: FSIM-ELAB-VHLEGAL-010 top=bf_vhdl_pure_function_nested_procedure std=2008
-- fsim-expect-text: references variable 'total' declared outside it
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 4.3: a pure function is the parent of a procedure it declares and calls.
entity bf_vhdl_pure_function_nested_procedure is
end entity;

architecture sim of bf_vhdl_pure_function_nested_procedure is
begin
  process
    variable total : integer := 5;
    function f(x : integer) return integer is
      procedure set is
      begin
        total := 3;
      end procedure;
    begin
      set;
      return x;
    end function;
  begin
    report integer'image(f(1));
    wait;
  end process;
end architecture;
