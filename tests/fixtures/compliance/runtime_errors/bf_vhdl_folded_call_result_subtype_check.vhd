-- fsim-expect-run: top=bf_vhdl_folded_call_result_subtype_check std=2008
-- fsim-expect-text: outside of the INTEGER subtype range 0 to 2147483647
-- SPDX-License-Identifier: Apache-2.0
--
-- A function's value must belong to its result subtype (IEEE 1076-2008
-- 10.13), also when the call's actuals are constants and its value could
-- be computed during elaboration: `fneg(cm1)` returning NATURAL is an
-- error, not -1.
entity bf_vhdl_folded_call_result_subtype_check is
end entity;

architecture sim of bf_vhdl_folded_call_result_subtype_check is
  constant cm1 : integer := -1;

  function fneg(x : integer) return natural is
  begin
    return x;
  end function;
begin
  process
  begin
    report "fneg(cm1) = " & integer'image(fneg(cm1));
    report "FAIL: no subtype error" severity failure;
    wait;
  end process;
end architecture;
