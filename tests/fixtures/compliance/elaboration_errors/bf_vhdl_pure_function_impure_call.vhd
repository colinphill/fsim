-- fsim-expect: FSIM-ELAB-VHLEGAL-011 top=bf_vhdl_pure_function_impure_call std=2008
-- fsim-expect-text: pure VHDL function 'constant_like' calls impure function 'counted'
-- SPDX-License-Identifier: Apache-2.0
-- A pure function is not the parent of an impure function (IEEE 1076-2008 4.3).
entity bf_vhdl_pure_function_impure_call is
end entity;

architecture test of bf_vhdl_pure_function_impure_call is
begin
  process
    variable calls : integer := 0;
    impure function counted return integer is
    begin
      calls := calls + 1;
      return calls;
    end function;
    function constant_like return integer is
      constant first : integer := counted;
    begin
      return first;
    end function;
  begin
    report integer'image(constant_like);
    wait;
  end process;
end architecture;
