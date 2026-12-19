-- fsim-expect-run: top=bf_vhdl_character_variable_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the
-- SPDX-License-Identifier: Apache-2.0
-- A CHARACTER subtype's range holds for a subprogram's variable too (IEEE
-- 1076-2008 10.6.2.1): 'x' is outside 'a' to 'f'.
entity bf_vhdl_character_variable_subtype_check is
end entity;

architecture sim of bf_vhdl_character_variable_subtype_check is
  function keep(w : character) return character is
    variable x : character range 'a' to 'f';
  begin
    x := w;
    return x;
  end function;
begin
  process
  begin
    report "kept " & keep('b');
    report "kept " & keep('x');
    report "PASS";
    wait;
  end process;
end architecture;
