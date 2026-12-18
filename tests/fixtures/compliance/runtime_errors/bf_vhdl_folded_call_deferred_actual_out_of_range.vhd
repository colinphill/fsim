-- fsim-expect-run: top=bf_vhdl_folded_call_deferred_actual_out_of_range std=2008
-- fsim-expect-text: outside of the INTEGER subtype range 2 to 9
-- SPDX-License-Identifier: Apache-2.0
--
-- A call whose value does not depend on its actual's value is still an
-- error when the actual does not belong to the formal's subtype (IEEE
-- 1076-2008 4.2.2.2, 14.6): `fr(n)` with fr(x : integer range 2 to 9)
-- returning 7 is not 7 when n is 10, also inside a larger expression.
-- (nvc reports it; xsim 2025.2.1 skips the check and prints READ 126.)
entity bf_vhdl_folded_call_deferred_actual_out_of_range is
end entity;

architecture sim of bf_vhdl_folded_call_deferred_actual_out_of_range is
  function fr(x : integer range 2 to 9) return integer is
  begin
    return 7;
  end function;
begin
  process
    variable n : integer := 2;
    variable acc : integer := 0;
  begin
    for i in 2 to 10 loop
      n := i;
      acc := acc + 2 * fr(n);
      report "READ " & integer'image(acc);
    end loop;
    wait;
  end process;
end architecture;
