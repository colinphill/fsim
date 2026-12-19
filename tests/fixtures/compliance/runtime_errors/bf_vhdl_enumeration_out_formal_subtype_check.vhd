-- fsim-expect-run: top=bf_vhdl_enumeration_out_formal_subtype_check std=2008
-- fsim-expect-text: fatal[FSIM-RUN-CHECK]: VHDL value outside of the
-- SPDX-License-Identifier: Apache-2.0
-- A value assigned to an out formal belongs to the formal's subtype (IEEE
-- 1076-2008 10.6.2.1, 4.2.2.2): `blue` is outside `col range red to
-- green`.
entity bf_vhdl_enumeration_out_formal_subtype_check is
end entity;

architecture sim of bf_vhdl_enumeration_out_formal_subtype_check is
  type col is (red, green, blue, black, white);
  subtype sc is col range red to green;
  procedure put(o : out sc; w : col) is
  begin
    o := w;
  end procedure;
begin
  process
    variable x : col;
  begin
    put(x, green);
    put(x, blue);
    report "stored " & col'image(x);
    report "PASS";
    wait;
  end process;
end architecture;
