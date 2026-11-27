-- fsim: top=vhdl_case_choice_concatenation_2008(sim) std=2008
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-2008 10.9, 9.4.2: an implicitly defined operator applied to
-- locally static primaries is locally static whatever its operand types, so
-- a constant initialized with "0" & "1" is a case choice (IEEE 1076-1993
-- 7.4.1 requires scalar operands). Expected values from the LRM; not verified on a commercial
-- simulator.
entity vhdl_case_choice_concatenation_2008 is
end entity;

architecture sim of vhdl_case_choice_concatenation_2008 is
  signal sel : bit_vector(1 downto 0) := "01";
  constant c01 : bit_vector(1 downto 0) := "0" & "1";
begin
  process
    variable hit : boolean := false;
  begin
    wait for 1 ns;
    case sel is
      when c01 => hit := true;
      when others => null;
    end case;
    assert hit severity failure;
    report "PASS";
    wait;
  end process;
end architecture;
