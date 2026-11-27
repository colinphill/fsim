-- fsim: top=vhdl_generate_condition_pure_function(sim) std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 9.7, 7.4.2 (2019 11.8, 9.4.3 i): the condition of an if
-- generate statement is globally static; a call of a pure function without
-- actual parameters (its name alone, 7.3.3) is globally static. Expected
-- values from the LRM; not verified on a commercial simulator.
entity vhdl_generate_condition_pure_function is
end entity;

architecture sim of vhdl_generate_condition_pure_function is
  function get_true return boolean is
  begin
    return true;
  end function;

  signal hit : bit := '0';
begin
  g : if get_true generate
    hit <= '1';
  end generate;

  process is
  begin
    wait for 1 ns;
    assert hit = '1' severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
