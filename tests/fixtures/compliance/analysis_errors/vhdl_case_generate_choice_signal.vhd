-- fsim-expect: FSIM-ELAB-GEN-016 std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 11.8, 9.4.3: the choices of a case generate statement are
-- globally static; a signal is no globally static primary.
entity vhdl_case_generate_choice_signal is
end entity;

architecture a of vhdl_case_generate_choice_signal is
  signal s : integer := 1;
  constant c : integer := 1;
begin
  g : case c generate
    when s => begin end;
    when others => begin end;
  end generate;
end architecture;
