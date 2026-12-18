-- fsim: top=bf_vhdl_folded_call_deferred_actual_check(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
--
-- A call whose value does not depend on its actual's value still checks
-- the actual against the formal's subtype (IEEE 1076-2008 4.2.2.2, 14.6),
-- but only when the call is evaluated: the right operand of AND / OR of
-- BOOLEAN values is evaluated only when the left one does not decide the
-- result (9.2.2). Here k = -1 lies outside NATURAL, and every call of fc
-- with k is one the operators do not evaluate.
entity bf_vhdl_folded_call_deferred_actual_check is
end entity;

architecture sim of bf_vhdl_folded_call_deferred_actual_check is
  function fc(x : natural) return integer is
  begin
    return 3;
  end function;

  function fr(x : integer range 2 to 9) return integer is
  begin
    return 7;
  end function;
begin
  process
    variable n : integer := 5;
    variable k : integer := -1;
    variable b : boolean := false;
    variable t : boolean := true;
    variable acc : integer := 0;
  begin
    for i in 0 to 9 loop
      n := i;
      acc := acc + fc(n) + fc(n + 1);
    end loop;
    assert acc = 60 report "fc sum " & integer'image(acc) severity failure;
    for i in 2 to 9 loop
      n := i;
      acc := acc + fr(n);
    end loop;
    assert acc = 116 report "fr sum " & integer'image(acc) severity failure;
    if b and fc(k) = 3 then
      acc := 0;
    end if;
    if t or fc(k) = 3 then
      acc := acc + 1;
    end if;
    if (b and fc(k) > 0) or (t or fr(k) = 7) then
      acc := acc + 1;
    end if;
    assert acc = 118 report "acc " & integer'image(acc) severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
