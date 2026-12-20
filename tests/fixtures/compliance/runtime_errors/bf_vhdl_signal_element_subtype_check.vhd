-- fsim-expect-run: top=bf_vhdl_signal_element_subtype_check std=2008
-- fsim-expect-text: VHDL value outside of the INTEGER subtype range 0 to 2 (value 3)
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.5.2.1, 10.6.2.1, 9.3.3: a signal array element
-- belongs to the element's subtype.
entity bf_vhdl_signal_element_subtype_check is
end entity;

architecture sim of bf_vhdl_signal_element_subtype_check is
  type elements is array (0 to 3) of integer range 0 to 2;
  signal s : elements;
  signal clock : bit := '0';
begin
  process
    variable k : integer := 2;
  begin
    wait for 1 ns;
    k := k + 1;
    s(1) <= k;
    wait for 1 ns;
    report "a value outside of the element's subtype was accepted";
    wait;
  end process;
end architecture;
