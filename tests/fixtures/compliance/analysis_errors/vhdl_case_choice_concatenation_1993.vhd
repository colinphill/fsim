-- fsim-expect: FSIM-ELAB-VHDLCASE-001 std=1993
-- SPDX-License-Identifier: Apache-2.0
-- IEEE 1076-1993 8.8, 7.4.1: a case choice is locally static, and an
-- operator of a locally static expression is an implicitly defined operator
-- whose operands and result are scalar; "0" & "1" concatenates arrays
-- (VHDL-2008 9.4.2 drops the scalar requirement).
entity vhdl_case_choice_concatenation_1993 is
end entity;

architecture a of vhdl_case_choice_concatenation_1993 is
  signal sel : bit_vector(1 downto 0);
begin
  process
  begin
    case sel is
      when "0" & "1" => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;
-- Vivado xsim 2025.2.1 (11-25): xvhdl has no VHDL-1993 mode; under its default standard it accepts
-- the design (analysis, elaboration and run rc=0), so the 1993 rule cannot be checked there.
