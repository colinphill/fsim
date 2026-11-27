-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 11.6, 10.5.4, 10.9: a selected signal assignment is
-- equivalent to a case statement, whose choices are locally static; the
-- choice V + 1 reads the signal V.
entity vhdl_selected_assignment_choice_signal is
end entity;

architecture a of vhdl_selected_assignment_choice_signal is
  signal s : integer := 3;
  signal v : integer := 2;
  signal o : integer;
begin
  with s select o <= 1 when v + 1, 0 when others;
end architecture;
