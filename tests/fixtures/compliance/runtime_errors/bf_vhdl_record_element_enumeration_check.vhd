-- fsim-expect-run: top=bf_vhdl_record_element_enumeration_check std=2008
-- fsim-expect-text: VHDL value outside of the
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.3: a record element of an
-- enumeration subtype
-- belongs to the element's subtype.
entity bf_vhdl_record_element_enumeration_check is
end entity;

architecture sim of bf_vhdl_record_element_enumeration_check is
  type color is (red, orange, yellow, green, blue);
  subtype warm is color range red to yellow;
  type pair is record
    f : warm;
    n : integer;
  end record;
  signal clock : bit := '0';
begin
  process
    variable k : integer := 2;
    variable r : pair;
  begin
    wait for 1 ns;
    k := k + 1;
    r.f := color'val(k);
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;
