-- fsim-expect-run: top=bf_vhdl_enumeration_variable_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the
-- SPDX-License-Identifier: Apache-2.0
-- A value assigned to a variable belongs to its subtype (IEEE 1076-2008
-- 10.6.2.1): `blue` is outside `col range red to green`, an error, not a
-- stored value.
entity bf_vhdl_enumeration_variable_subtype_check is
end entity;

architecture sim of bf_vhdl_enumeration_variable_subtype_check is
  type col is (red, green, blue, black, white);
  subtype sc is col range red to green;
begin
  process
    variable x : sc;
    variable w : col := green;
  begin
    x := w;
    w := blue;
    x := w;
    report "stored " & col'image(x);
    report "PASS";
    wait;
  end process;
end architecture;
