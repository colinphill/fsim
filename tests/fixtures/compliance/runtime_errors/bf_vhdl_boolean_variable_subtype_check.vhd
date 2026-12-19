-- fsim-expect-run: top=bf_vhdl_boolean_variable_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the
-- SPDX-License-Identifier: Apache-2.0
-- A BOOLEAN subtype's range holds for an assignment (IEEE 1076-2008
-- 10.6.2.1): TRUE is outside `boolean range false to false`.
entity bf_vhdl_boolean_variable_subtype_check is
end entity;

architecture sim of bf_vhdl_boolean_variable_subtype_check is
begin
  process
    variable x : boolean range false to false;
    variable w : boolean := false;
  begin
    x := w;
    w := true;
    x := w;
    report "stored " & boolean'image(x);
    report "PASS";
    wait;
  end process;
end architecture;
